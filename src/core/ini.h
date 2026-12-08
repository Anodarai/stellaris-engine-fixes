// Cached INI reader for stellaris-engine-fixes.ini.
//
// Reads the file once into memory at startup so feature installers don't re-open and re-parse it
// dozens of times under DllMain's loader lock. Matches Windows GetPrivateProfile* semantics:
//   - Section and key names are ASCII case-insensitive.
//   - Leading and trailing spaces/tabs are trimmed; ';' and '#' lines are comments.
//   - Duplicate keys keep their first value on single-key lookup (and all entries are preserved in
//     order for section enumeration). Of two sections with one name only the first is read.
//   - A UTF-16LE file (with its BOM, as Notepad's "Unicode" saves it) is read as well as UTF-8/ANSI.
//   - GetString strips a matching pair of surrounding double or single quotes.
//   - GetInt parses optional sign, optional 0x hex prefix, or decimal digits (0 if non-numeric).
#pragma once

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ini {

struct Entry {
    std::string key;      // lowercased ASCII key
    std::string rawValue; // trimmed value before quote stripping
};

struct Section {
    std::string name; // lowercased ASCII section name
    std::vector<Entry> entries;
};

inline std::string LowerAscii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

inline std::string_view Trim(std::string_view s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r'))
        ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r'))
        --b;
    return s.substr(a, b - a);
}

inline std::string StripQuotes(std::string_view s) {
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\'')))
        return std::string(s.substr(1, s.size() - 2));
    return std::string(s);
}

// Matches GetPrivateProfileIntA: optional whitespace, optional +/-, 0x hex or base-10 digits; 0 if none.
inline int ParseInt(std::string_view raw) {
    std::string s = StripQuotes(Trim(raw));
    const char* p = s.c_str();
    while (*p == ' ' || *p == '\t')
        ++p;
    bool neg = false;
    if (*p == '-') {
        neg = true;
        ++p;
    } else if (*p == '+') {
        ++p;
    }
    int base = 10;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        base = 16;
        p += 2;
    }
    char* end = nullptr;
    unsigned long v = std::strtoul(p, &end, base);
    if (end == p)
        return 0;
    long signedVal = neg ? -static_cast<long>(v) : static_cast<long>(v);
    return static_cast<int>(signedVal);
}

// A UTF-16LE file's bytes (BOM FF FE) as UTF-8 without the BOM; anything else unchanged.
inline std::string FromUtf16(const std::string& bytes) {
    if (bytes.size() < 2 || static_cast<unsigned char>(bytes[0]) != 0xFF ||
        static_cast<unsigned char>(bytes[1]) != 0xFE)
        return bytes;
    std::wstring wide((bytes.size() - 2) / 2, L'\0');
    if (!wide.empty())
        memcpy(wide.data(), bytes.data() + 2, wide.size() * sizeof(wchar_t));
    if (wide.empty())
        return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr,
                                      nullptr);
    std::string out(n > 0 ? n : 0, '\0');
    if (n > 0)
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), n, nullptr, nullptr);
    return out;
}

class File {
  public:
    void Clear() {
        sections_.clear();
        loaded_ = false;
        exists_ = false;
    }

    void Parse(std::string_view content) {
        sections_.clear();
        loaded_ = true;
        exists_ = true;
        if (content.size() >= 3 && static_cast<unsigned char>(content[0]) == 0xEF &&
            static_cast<unsigned char>(content[1]) == 0xBB && static_cast<unsigned char>(content[2]) == 0xBF) {
            content.remove_prefix(3);
        }
        Section* current = nullptr;
        size_t pos = 0;
        while (pos <= content.size()) {
            size_t nl = content.find('\n', pos);
            std::string_view line =
                nl == std::string_view::npos ? content.substr(pos) : content.substr(pos, nl - pos);
            line = Trim(line);
            if (!line.empty() && line[0] != ';' && line[0] != '#') {
                if (line[0] == '[') {
                    size_t close = line.find(']', 1);
                    if (close != std::string_view::npos) {
                        // As Windows: only the first section of a name is read; a repeat is skipped.
                        std::string name = LowerAscii(Trim(line.substr(1, close - 1)));
                        current = FindSection(name) ? nullptr : AddSection(std::move(name));
                    }
                } else if (current) {
                    size_t eq = line.find('=');
                    if (eq != std::string_view::npos) {
                        std::string_view key = Trim(line.substr(0, eq));
                        if (!key.empty()) {
                            current->entries.push_back(
                                {LowerAscii(key), std::string(Trim(line.substr(eq + 1)))});
                        }
                    }
                }
            }
            if (nl == std::string_view::npos)
                break;
            pos = nl + 1;
        }
    }

    bool LoadFromFile(const wchar_t* path) {
        sections_.clear();
        loaded_ = true;
        exists_ = false;
        if (!path || !*path)
            return false;
        HANDLE file =
            CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > 16 * 1024 * 1024) {
            CloseHandle(file);
            return false;
        }
        std::string content(static_cast<size_t>(size.QuadPart), '\0');
        size_t total = 0;
        while (total < content.size()) {
            DWORD got = 0;
            DWORD chunk = static_cast<DWORD>((std::min)(content.size() - total, size_t(1 << 20)));
            if (!ReadFile(file, content.data() + total, chunk, &got, nullptr) || got == 0)
                break;
            total += got;
        }
        CloseHandle(file);
        content.resize(total);
        Parse(FromUtf16(content));
        return true;
    }

    bool Loaded() const { return loaded_; }
    bool Exists() const { return exists_; }

    const Section* FindSection(std::string_view section) const {
        std::string target = LowerAscii(Trim(section));
        for (const Section& s : sections_) {
            if (s.name == target)
                return &s;
        }
        return nullptr;
    }

    const Entry* FindEntry(std::string_view section, std::string_view key) const {
        const Section* s = FindSection(section);
        if (!s)
            return nullptr;
        std::string target = LowerAscii(Trim(key));
        for (const Entry& e : s->entries) {
            if (e.key == target)
                return &e;
        }
        return nullptr;
    }

    int GetInt(std::string_view section, std::string_view key, int fallback) const {
        const Entry* e = FindEntry(section, key);
        return e ? ParseInt(e->rawValue) : fallback;
    }

    std::string GetString(std::string_view section, std::string_view key, const char* fallback) const {
        const Entry* e = FindEntry(section, key);
        return e ? StripQuotes(e->rawValue) : std::string(fallback ? fallback : "");
    }

  private:
    Section* AddSection(std::string name) {
        sections_.push_back({std::move(name), {}});
        return &sections_.back();
    }

    std::vector<Section> sections_;
    bool loaded_ = false;
    bool exists_ = false;
};

} // namespace ini
