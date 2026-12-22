// Per-call work only. No game pointers are retained across targeting passes or path searches.
#pragma once
#include <cstdint>
#include <cstring>
#include <cstddef>

namespace combatwork {

// The targeting worker reads ship ID +38 and target type/flags +38/+3c. The caller
// initializes a prefix of null ships before appending real rows. Keep its numbering.
struct Row {
    uint8_t bytes[64];
    uint32_t Id() const {
        uint32_t v;
        memcpy(&v, bytes + 0x38, sizeof(v));
        return v;
    }
};
struct Rows {
    Row* ships;
    Row* targets;
    int count;

    // Leave the last identical placeholder for the native loop to compute. Keep
    // short runs native. Never include a real ship, even if it is later removed.
    int Skip(uint32_t initialType) const {
        if (!ships || !targets || count < 4 || count > 0x1000000)
            return 0;
        int n = 0;
        while (n < count && ships[n].Id() == UINT32_MAX && targets[n].Id() == initialType &&
               targets[n].bytes[60] == 0 && targets[n].bytes[61] == 0)
            ++n;
        return n >= 4 ? n - 1 : 0;
    }

    // Only the fields the worker assigns. Preserve each coordinate vtable and the
    // unused bytes in both records. The last two bytes of target data are padding.
    template <bool Verify> int Finish(int skip) const {
        const auto* ship = ships[skip].bytes;
        const auto* target = targets[skip].bytes;
        for (int i = 0; i < skip; ++i) {
            auto* s = ships[i].bytes;
            auto* t = targets[i].bytes;
            if constexpr (Verify) {
                if (memcmp(s, ship, 8) || memcmp(s + 16, ship + 16, 30) || memcmp(s + 48, ship + 48, 12) ||
                    memcmp(t, target, 62))
                    return i;
            } else {
                memcpy(s, ship, 8);
                memcpy(s + 16, ship + 16, 30);
                memcpy(s + 48, ship + 48, 12);
                memcpy(t, target, 62);
            }
        }
        return -1;
    }
};

// One attacking controller normally sees only a few other controllers. Cache the
// country pair, never the fleet-specific flags ORed in by the caller afterwards.
struct Controllers {
    struct Entry {
        const void* from;
        const void* to;
        uint16_t flags;
    };
    Entry items[8];
    int count = 0;

    const Entry* Find(const void* from, const void* to) const {
        for (int i = 0; i < count; ++i)
            if (items[i].from == from && items[i].to == to)
                return &items[i];
        return nullptr;
    }
    void Add(const void* from, const void* to, uint16_t flags) {
        if (count < 8)
            items[count++] = {from, to, flags};
    }
};

// One read-only A* invocation. Only index full IDs below 4096. Never mask off a
// generation byte. Larger IDs (including reused slots) go to ContainsSorted.
struct Bypasses {
    static constexpr uint32_t limit = 4096;
    uint64_t bits[limit / 64];
    const uint32_t* data = nullptr;
    int count = 0;
    unsigned requests = 0;
    bool valid = false;

    bool Lookup(const uint32_t* ids, int n, uint32_t id, bool& result) {
        if (!ids || n < 32 || n > 65536 || id >= limit)
            return false;
        if (ids != data || n != count) {
            data = ids;
            count = n;
            requests = 0;
            valid = false;
        }
        // Avoid paying O(n) for a nearby destination or a search with very few gates.
        const unsigned warmup = 4 + unsigned(n) / 16;
        if (requests < warmup) {
            ++requests;
            return false;
        }
        if (requests == warmup) {
            ++requests;
            memset(bits, 0, sizeof(bits));
            for (int i = 0; i < n; ++i) {
                const uint32_t key = ids[i];
                if (i && key < ids[i - 1])
                    return false;
                if (key < limit)
                    bits[key / 64] |= uint64_t(1) << (key % 64);
            }
            valid = true;
        }
        if (!valid)
            return false;
        result = (bits[id / 64] >> (id % 64) & 1) != 0;
        return true;
    }
};
} // namespace combatwork
