// Data structures and pure-C++ helpers for startup lookup hashes and single-pass script
// expansion (no game access):
//   - TokenIndex: thread-safe token -> first array index over a grow-only struct array
//   - NameIndex: thread-safe string key -> (slot, index) over pointer arrays with pointer-sum check
//   - ReplaceAllOnePass: single-pass substring replacement
#pragma once
#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace startup_opt {

// Hash index token -> first position over an array that only grows at its end.
// Rebuilt when the array moved or shrank, extended when it grew.
struct TokenIndex {
    SRWLOCK lock = SRWLOCK_INIT;
    const uint8_t* data = nullptr;
    int indexed = 0;
    std::unordered_map<int32_t, int32_t> map;
    std::atomic<uint64_t> hits{0}, misses{0}, rebuilds{0}, mismatches{0}, scans{0};

    int Find(const uint8_t* arr, int count, int32_t token, ptrdiff_t stride, ptrdiff_t offset) {
        for (int round = 0; round < 3; ++round) {
            AcquireSRWLockShared(&lock);
            if (data == arr && indexed == count) {
                auto it = map.find(token);
                int r = it == map.end() ? -1 : it->second;
                ReleaseSRWLockShared(&lock);
                if (r < 0 || *reinterpret_cast<const int32_t*>(arr + static_cast<ptrdiff_t>(r) * stride + offset) == token) {
                    (r < 0 ? misses : hits).fetch_add(1, std::memory_order_relaxed);
                    return r;
                }
                AcquireSRWLockExclusive(&lock);
                data = nullptr;
                ReleaseSRWLockExclusive(&lock);
                continue;
            }
            ReleaseSRWLockShared(&lock);
            AcquireSRWLockExclusive(&lock);
            if (data != arr || indexed > count) {
                map.clear();
                map.reserve(static_cast<size_t>(count) * 2);
                data = arr;
                indexed = 0;
                rebuilds.fetch_add(1, std::memory_order_relaxed);
            }
            for (; indexed < count; ++indexed) {
                int32_t tok = *reinterpret_cast<const int32_t*>(arr + static_cast<ptrdiff_t>(indexed) * stride + offset);
                map.try_emplace(tok, indexed);
            }
            ReleaseSRWLockExclusive(&lock);
        }
        return Scan(arr, count, token, stride, offset);
    }

    int Scan(const uint8_t* arr, int count, int32_t token, ptrdiff_t stride, ptrdiff_t offset) {
        scans.fetch_add(1, std::memory_order_relaxed);
        for (int i = 0; i < count; ++i) {
            if (*reinterpret_cast<const int32_t*>(arr + static_cast<ptrdiff_t>(i) * stride + offset) == token)
                return i;
        }
        return -1;
    }
};

struct ArrayView {
    const void* const* data;
    int count; // < 0 marks an unused slot
};

// C++17-compatible hash index: FNV-1a(key) -> (slot << 32 | pos), verified by exact string
// comparison on hit and position-weighted pointer sum on miss.
template <typename KeyFn>
class NameIndex {
  public:
    explicit NameIndex(KeyFn keyFn) : keyFn_(keyFn) {}

    std::atomic<uint64_t> hits{0}, misses{0}, extended{0}, rebuilt{0}, givenUp{0}, mismatches{0};

    bool Find(const void* owner, const ArrayView* v, int n, std::string_view key, const void** out) {
        const uint64_t kh = HashSv(key);
        bool fresh = false;
        for (int round = 0; round < 3; ++round) {
            bool stale = false;
            AcquireSRWLockShared(&lock_);
            if (Same(owner, v, n)) {
                auto it = map_.find(kh);
                if (it != map_.end()) {
                    const void* found = nullptr;
                    for (uint64_t place : it->second) {
                        const void* obj = v[place >> 32].data[static_cast<uint32_t>(place)];
                        if (keyFn_(obj) == key) {
                            found = obj;
                            break;
                        }
                    }
                    if (found) {
                        ReleaseSRWLockShared(&lock_);
                        hits.fetch_add(1, std::memory_order_relaxed);
                        *out = found;
                        return true;
                    }
                    // Either hash collision on a missing key or a mutated object in place.
                    if (fresh || SumsMatch(v, n)) {
                        // Verify no bucket entry mutated under us.
                        bool allValid = true;
                        for (uint64_t place : it->second) {
                            const void* obj = v[place >> 32].data[static_cast<uint32_t>(place)];
                            if (HashSv(keyFn_(obj)) != kh) {
                                allValid = false;
                                break;
                            }
                        }
                        if (allValid) {
                            ReleaseSRWLockShared(&lock_);
                            misses.fetch_add(1, std::memory_order_relaxed);
                            *out = nullptr;
                            return true;
                        }
                    }
                    stale = true;
                } else if (fresh || SumsMatch(v, n)) {
                    ReleaseSRWLockShared(&lock_);
                    misses.fetch_add(1, std::memory_order_relaxed);
                    *out = nullptr;
                    return true;
                } else {
                    stale = true;
                }
            }
            ReleaseSRWLockShared(&lock_);
            AcquireSRWLockExclusive(&lock_);
            Update(owner, v, n, stale);
            ReleaseSRWLockExclusive(&lock_);
            fresh = true;
        }
        givenUp.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

  private:
    struct Sig {
        const void* const* data;
        int count;
        uint64_t sum;
    };

    static uint64_t HashSv(std::string_view s) {
        uint64_t h = 0xcbf29ce484222325ull;
        for (unsigned char c : s)
            h = (h ^ c) * 0x100000001b3ull;
        return h;
    }

    static uint64_t Sum(const void* const* p, int from, int to, uint64_t h) {
        for (int i = from; i < to; ++i)
            h += static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p[i])) *
                 (2ull * static_cast<uint32_t>(i) + 0x9E3779B97F4A7C15ull);
        return h;
    }

    bool Same(const void* owner, const ArrayView* v, int n) const {
        if (owner != owner_ || static_cast<size_t>(n) != sig_.size())
            return false;
        for (int i = 0; i < n; ++i) {
            if (sig_[i].data != v[i].data || sig_[i].count != v[i].count)
                return false;
        }
        return true;
    }

    bool SumsMatch(const ArrayView* v, int n) const {
        for (int i = 0; i < n; ++i) {
            if (v[i].count > 0 && Sum(v[i].data, 0, v[i].count, 0) != sig_[i].sum)
                return false;
        }
        return true;
    }

    void Add(const ArrayView& a, int slot, int from) {
        for (int i = from; i < a.count; ++i) {
            const uint64_t place = (static_cast<uint64_t>(static_cast<uint32_t>(slot)) << 32) |
                                   static_cast<uint32_t>(i);
            const std::string_view k = keyFn_(a.data[i]);
            auto& bucket = map_[HashSv(k)];
            bool replaced = false;
            for (uint64_t& existing : bucket) {
                const void* existingObj = sig_[existing >> 32].data
                                              ? sig_[existing >> 32].data[static_cast<uint32_t>(existing)]
                                              : nullptr;
                // Keep the earliest (slot, index) for identical keys.
                if (existingObj && keyFn_(existingObj) == k) {
                    if (place < existing)
                        existing = place;
                    replaced = true;
                    break;
                }
            }
            if (!replaced)
                bucket.push_back(place);
        }
    }

    void Update(const void* owner, const ArrayView* v, int n, bool full) {
        full = full || owner != owner_ || static_cast<size_t>(n) != sig_.size();
        for (int i = 0; i < n && !full; ++i) {
            const Sig& s = sig_[i];
            if (s.data == v[i].data && s.count == v[i].count)
                continue;
            full = (s.count < 0) != (v[i].count < 0) || v[i].count < s.count ||
                   (s.count > 0 && Sum(v[i].data, 0, s.count, 0) != s.sum);
        }
        if (full) {
            map_.clear();
            sig_.assign(static_cast<size_t>(n), Sig{nullptr, -1, 0});
            owner_ = owner;
            rebuilt.fetch_add(1, std::memory_order_relaxed);
        } else {
            extended.fetch_add(1, std::memory_order_relaxed);
        }
        // Update data pointers first so Add() can inspect existing objects in updated arrays.
        std::vector<int> prevCount(static_cast<size_t>(n), 0);
        for (int i = 0; i < n; ++i) {
            prevCount[i] = (full || sig_[i].count < 0) ? 0 : sig_[i].count;
            sig_[i].data = v[i].data;
        }
        for (int i = 0; i < n; ++i) {
            Sig& s = sig_[i];
            if (!full && s.count == v[i].count && prevCount[i] == v[i].count)
                continue;
            const int from = prevCount[i];
            if (v[i].count > 0)
                Add(v[i], i, from);
            s.sum = v[i].count > 0 ? Sum(v[i].data, from, v[i].count, from ? s.sum : 0) : 0;
            s.count = v[i].count;
        }
    }

    KeyFn keyFn_;
    SRWLOCK lock_ = SRWLOCK_INIT;
    const void* owner_ = nullptr;
    std::vector<Sig> sig_;
    std::unordered_map<uint64_t, std::vector<uint64_t>> map_;
};

// Single-pass left-to-right non-overlapping substring replacement.
// Returns the number of replacements made (0 means `out` is untouched).
inline uint64_t ReplaceAllOnePass(std::string_view all, std::string_view needle, std::string_view to,
                                  std::string& out) {
    if (needle.empty())
        return 0;
    size_t found = all.find(needle);
    if (found == std::string_view::npos)
        return 0;
    out.clear();
    out.reserve(all.size());
    size_t at = 0;
    uint64_t places = 0;
    do {
        out.append(all.data() + at, found - at);
        out.append(to.data(), to.size());
        at = found + needle.size();
        ++places;
        found = all.find(needle, at);
    } while (found != std::string_view::npos);
    out.append(all.data() + at, all.size() - at);
    return places;
}

} // namespace startup_opt
