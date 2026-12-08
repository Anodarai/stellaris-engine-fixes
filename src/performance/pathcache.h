// Answers file/folder existence and regular-file attributes from directory listings, without
// asking the file system.
//
// The game's virtual file system looks a file up in each mounted folder in turn, so a load makes
// over a million opens and stats that fail, nearly all because the folder doesn't exist in that
// mod (re/load_time.md). A query walks the path's folders from a known root and checks each name
// in its parent's listing, which is read once via FindFirstFileExW.
//
// Missing files/folders return MissingFile/MissingPath (ERROR_FILE_NOT_FOUND / ERROR_PATH_NOT_FOUND).
// Existing regular files return Present with the WIN32_FILE_ATTRIBUTE_DATA from the listing, so
// GetFileAttributesExW can be answered directly too; directories and reparse points return Unknown
// because NTFS lags folder timestamps in parent listings and links must be resolved by Windows.
// Non-ASCII names are answered on hits and passed to Windows on misses (for NTFS case folding).
// Paths in any unusual form (".", "..", 8.3 names, streams, wildcards, trailing dot/space) return
// Unknown.
#pragma once
#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace pathcache {

enum class Answer {
    Unknown,     // ask the file system
    Present,     // regular file found in listing; WIN32_FILE_ATTRIBUTE_DATA filled
    MissingFile, // the folder exists, the name isn't in it: ERROR_FILE_NOT_FOUND
    MissingPath, // a folder on the way doesn't exist: ERROR_PATH_NOT_FOUND
};

class Cache {
  public:
    // Paths below a root are answered. The root itself is listed, and may be written to through
    // Invalidate / DropIfUnderRoot; its contents must not change behind the cache's back.
    void AddRoot(const wchar_t* path) {
        wchar_t norm[kMaxPath];
        size_t n = Normalize(path, norm);
        if (n == 0 || n + 1 >= kMaxPath)
            return;
        if (norm[n - 1] != L'\\')
            norm[n++] = L'\\';
        roots_.emplace_back(norm, n);
    }
    // Also a root: the part of a path up to and including this folder sequence, wherever it occurs
    // ("\\workshop\\content\\281990\\"). In the normalized form: lower case, backslashes.
    void AddRootMarker(const wchar_t* marker) { markers_.emplace_back(marker); }

    Answer Query(const wchar_t* path, WIN32_FILE_ATTRIBUTE_DATA* outData = nullptr) {
        wchar_t norm[kMaxPath];
        size_t n = Normalize(path, norm);
        if (n == 0 || norm[n - 1] == L'\\')
            return Answer::Unknown;
        size_t at = RootEnd(norm, n); // just past the root's last backslash
        if (at == 0 || at >= n)
            return Answer::Unknown;
        for (;;) {
            size_t end = at;
            bool plain = true;
            while (end < n && norm[end] != L'\\') {
                if (norm[end] >= 0x80)
                    plain = false;
                ++end;
            }
            WIN32_FILE_ATTRIBUTE_DATA attr{};
            int state = Contains(norm, at, std::wstring_view(norm + at, end - at), &attr);
            if (state < 0)
                return Answer::Unknown; // the parent can't be listed
            if (state == 0) {
                if (!plain)
                    return Answer::Unknown; // non-ASCII miss: let Windows handle case folding
                return end == n ? Answer::MissingFile : Answer::MissingPath;
            }
            if (end == n) {
                // Directories (NTFS lags parent-listing timestamps) and reparse points go to Windows.
                if (attr.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
                    return Answer::Unknown;
                if (outData)
                    *outData = attr;
                return Answer::Present;
            }
            // Intermediate component is a regular file, not a directory: let Windows return its error.
            if ((attr.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0)
                return Answer::Unknown;
            at = end + 1;
        }
    }

    // Something was or may be created or removed at this path: forget its parent's listing.
    void Invalidate(const wchar_t* path) {
        wchar_t norm[kMaxPath];
        size_t n = Normalize(path, norm);
        while (n > 0 && norm[n - 1] == L'\\')
            --n;
        while (n > 0 && norm[n - 1] != L'\\')
            --n;
        if (n == 0)
            return;
        uint64_t key = Hash(norm, n);
        AcquireSRWLockExclusive(&lock_);
        auto it = dirs_.find(key);
        if (it != dirs_.end()) {
            it->second.dropped = true;
            it->second.entries.clear();
            ++generation_;
        }
        ReleaseSRWLockExclusive(&lock_);
    }

    // A directory was created, removed, or renamed: if the path may be under any cached root,
    // drop all cached listings so no renamed/removed subtree remains stale.
    void DropIfUnderRoot(const wchar_t* path) {
        if (!path)
            return;
        wchar_t norm[kMaxPath];
        size_t n = NormalizeLoose(path, norm);
        if (n == 0 || RootEnd(norm, n) == 0)
            return;
        AcquireSRWLockExclusive(&lock_);
        if (!dirs_.empty()) {
            dirs_.clear();
            ++generation_;
        }
        ReleaseSRWLockExclusive(&lock_);
    }

    uint64_t Listings() const { return listings_; }

  private:
    static constexpr size_t kMaxPath = 768;

    struct Entry {
        std::wstring name;
        WIN32_FILE_ATTRIBUTE_DATA attr;
    };

    struct Dir {
        std::wstring path; // normalized, with its last backslash
        bool listed = false;
        bool dropped = false; // invalidated: list again
        std::unordered_map<uint64_t, Entry> entries;
    };

    static uint64_t Hash(const wchar_t* s, size_t n) {
        uint64_t h = 0xcbf29ce484222325ull;
        for (size_t i = 0; i < n; ++i)
            h = (h ^ s[i]) * 0x100000001b3ull;
        return h;
    }

    // Lower-cases ASCII letters and fixes separators. 0 for anything but a plain "x:\a\b" path,
    // in which Windows' own parsing could give a different file from the walk's: "." and "..",
    // names ending in a dot or a space, 8.3 names, streams, and wildcards. Non-ASCII characters
    // are kept as-is (answered on hits, delegated to Windows on misses).
    static size_t Normalize(const wchar_t* path, wchar_t* out) {
        size_t n = 0;
        if (!((path[0] >= L'a' && path[0] <= L'z') || (path[0] >= L'A' && path[0] <= L'Z')))
            return 0;
        if (path[1] != L':' || (path[2] != L'\\' && path[2] != L'/'))
            return 0;
        out[n++] = path[0] | 0x20;
        out[n++] = L':';
        out[n++] = L'\\';
        size_t start = n;
        for (const wchar_t* p = path + 3; *p; ++p) {
            wchar_t c = *p;
            if (c < 0x20)
                return 0;
            if (c == L'/')
                c = L'\\';
            if (c == L'\\') {
                if (n == start)
                    continue; // a doubled separator
                if (out[n - 1] == L'.' || out[n - 1] == L' ')
                    return 0;
                out[n++] = c;
                start = n;
                if (n + 1 >= kMaxPath)
                    return 0;
                continue;
            }
            if (c == L':' || c == L'*' || c == L'?' || c == L'"' || c == L'<' || c == L'>' || c == L'|' || c == L'~')
                return 0;
            if (c >= L'A' && c <= L'Z')
                c |= 0x20;
            out[n++] = c;
            if (n + 1 >= kMaxPath)
                return 0;
        }
        if (n > start && (out[n - 1] == L'.' || out[n - 1] == L' '))
            return 0;
        out[n] = 0;
        return n;
    }

    // Loose normalization for DropIfUnderRoot: lower-cases ASCII and normalizes slashes.
    static size_t NormalizeLoose(const wchar_t* path, wchar_t* out) {
        size_t n = 0;
        for (const wchar_t* p = path; *p && n + 1 < kMaxPath; ++p) {
            wchar_t c = *p;
            if (c == L'/')
                c = L'\\';
            else if (c >= L'A' && c <= L'Z')
                c |= 0x20;
            out[n++] = c;
        }
        out[n] = 0;
        return n;
    }

    size_t RootEnd(const wchar_t* norm, size_t n) const {
        for (const std::wstring& r : roots_) {
            if (r.size() <= n && wmemcmp(norm, r.data(), r.size()) == 0)
                return r.size();
        }
        for (const std::wstring& m : markers_) {
            const wchar_t* hit = wcsstr(norm, m.c_str());
            if (hit)
                return static_cast<size_t>(hit - norm) + m.size();
        }
        return 0;
    }

    // Whether `name` is in the folder norm[0, dirLen), which ends in a backslash:
    // 1 yes (and fills *outAttr), 0 no, -1 the folder can't be listed or hash collision.
    static int LookupEntry(const Dir& d, uint64_t nameHash, std::wstring_view name, WIN32_FILE_ATTRIBUTE_DATA* outAttr) {
        if (!d.listed)
            return -1;
        auto entry = d.entries.find(nameHash);
        if (entry == d.entries.end())
            return 0;
        if (entry->second.name.size() != name.size() ||
            wmemcmp(entry->second.name.data(), name.data(), name.size()) != 0)
            return -1; // hash collision: ask Windows
        if (outAttr)
            *outAttr = entry->second.attr;
        return 1;
    }

    int Contains(const wchar_t* norm, size_t dirLen, std::wstring_view name, WIN32_FILE_ATTRIBUTE_DATA* outAttr) {
        uint64_t key = Hash(norm, dirLen);
        uint64_t nameHash = Hash(name.data(), name.size());
        AcquireSRWLockShared(&lock_);
        auto it = dirs_.find(key);
        if (it != dirs_.end() && !it->second.dropped && SamePath(it->second, norm, dirLen)) {
            int r = LookupEntry(it->second, nameHash, name, outAttr);
            ReleaseSRWLockShared(&lock_);
            return r;
        }
        bool collision = it != dirs_.end() && !SamePath(it->second, norm, dirLen);
        uint64_t generation = generation_;
        ReleaseSRWLockShared(&lock_);
        if (collision)
            return -1;

        Dir fresh;
        fresh.path.assign(norm, dirLen);
        fresh.listed = List(fresh);
        int r = LookupEntry(fresh, nameHash, name, outAttr);

        AcquireSRWLockExclusive(&lock_);
        ++listings_;
        // A listing that raced an invalidation may be out of date: don't trust its answer or keep it.
        if (generation != generation_) {
            r = -1;
        } else {
            dirs_[key] = std::move(fresh);
        }
        ReleaseSRWLockExclusive(&lock_);
        return r;
    }

    static bool SamePath(const Dir& d, const wchar_t* norm, size_t len) {
        return d.path.size() == len && wmemcmp(d.path.data(), norm, len) == 0;
    }

    static bool List(Dir& dir) {
        std::wstring pattern = dir.path + L"*";
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr,
                                    FIND_FIRST_EX_LARGE_FETCH);
        if (h == INVALID_HANDLE_VALUE)
            return false;
        do {
            const wchar_t* s = fd.cFileName;
            if (s[0] == L'.' && (!s[1] || (s[1] == L'.' && !s[2])))
                continue;
            std::wstring key(s);
            for (wchar_t& c : key) {
                if (c >= L'A' && c <= L'Z')
                    c |= 0x20;
            }
            WIN32_FILE_ATTRIBUTE_DATA attr{};
            attr.dwFileAttributes = fd.dwFileAttributes;
            attr.ftCreationTime = fd.ftCreationTime;
            attr.ftLastAccessTime = fd.ftLastAccessTime;
            attr.ftLastWriteTime = fd.ftLastWriteTime;
            attr.nFileSizeHigh = fd.nFileSizeHigh;
            attr.nFileSizeLow = fd.nFileSizeLow;
            uint64_t keyHash = Hash(key.data(), key.size());
            dir.entries.emplace(keyHash, Entry{std::move(key), attr});
        } while (FindNextFileW(h, &fd));
        bool complete = GetLastError() == ERROR_NO_MORE_FILES;
        FindClose(h);
        return complete;
    }

    std::vector<std::wstring> roots_, markers_; // fixed before the first query
    SRWLOCK lock_ = SRWLOCK_INIT;
    std::unordered_map<uint64_t, Dir> dirs_;
    uint64_t generation_ = 0;
    uint64_t listings_ = 0;
};

} // namespace pathcache
