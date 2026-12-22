// [speed] fast_design_values (4.6.0+, on by default): a ship's design values (CBaseDesignImplementation::
// RecalcSpecialValues, Steam 4.6.2 +DF1C90) are recomputed every time CShip::RecalcAllCachedValues
// runs with its "full" flag: on each fleet merge, for every ship of both fleets, and on other fleet
// changes. The result depends only on the design's structure, so a ship whose design reads the same
// as at its last recalculation would get the same values again. See re/design_values.md.
//
// What RecalcSpecialValues reads [V, 4.6.1 and 4.6.2 decompiles]:
//   - the implementation's two design getters (vtable +0x18, +0x10) and its growth stage (+0x52C);
//   - from each getter's growth stage record (0x110 bytes, array +0x20, count +0x2C; index out of range
//     means the first): the hull size (+8), the sections (pointers +0x18, count +0x24), and for each
//     section its template (+0x40) and its components (0x20 bytes each, +0x50, count +0x5C, template
//     at +0x10), and the extra components (pointers +0x30, count +0x3C);
//   - static data: the hull size, section and component templates, ship behaviors, localisation.
// It writes the implementation's values (+0x10, 0x510 bytes), its frame stamp (+8, the application's
// frame counter) and, through the component helper, a "best" component pointer in the first getter's
// design (+0x120) that only ever moves to a smaller one: the same components set it to the same value.
//
// The key below is every pointer and count in that list, in reading order. Templates do not change
// once the game has loaded, so an equal key means equal inputs. No game access here (no calls), so
// test/designvalues_test.cpp runs it on synthetic memory.
#pragma once

#include <windows.h>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace designvals {

struct Layout {
    uint32_t implOffset = 0x518;                   // the ship's implementation (read from the call site)
    uint32_t stamp = 0x8, values = 0x10, stage = 0x52C;
    uint32_t stages = 0x20, stageCount = 0x2C, stageSize = 0x110;
    uint32_t hull = 0x8, sections = 0x18, sectionCount = 0x24, extras = 0x30, extraCount = 0x3C;
    uint32_t sectionTemplate = 0x40, components = 0x50, componentCount = 0x5C, componentSize = 0x20;
    uint32_t componentTemplate = 0x10;
    uint32_t best = 0x120;                         // the first getter's design: the helper's "best" pointer
};

template <class T>
inline T At(const uint8_t* p, uint32_t off) {
    T v;
    memcpy(&v, p + off, sizeof(T));
    return v;
}

constexpr int kMaxCount = 512; // more sections or components than this: not a design we key

// The growth stage record RecalcSpecialValues uses: index in range, else the first.
inline const uint8_t* StageRecord(const uint8_t* design, int stage, const Layout& l) {
    const auto* base = At<const uint8_t*>(design, l.stages);
    if (stage >= 0 && stage < At<int32_t>(design, l.stageCount))
        return base + static_cast<size_t>(stage) * l.stageSize;
    return base;
}

// Appends what RecalcSpecialValues reads from one stage record. False when a count is out of range
// or `key` is full (n stays where it was then; the caller does not key the call).
inline bool AppendRecord(uintptr_t* key, int cap, int& n, const uint8_t* rec, const Layout& l) {
    int at = n;
    auto put = [&](uintptr_t v) {
        if (at >= cap)
            return false;
        key[at++] = v;
        return true;
    };
    const int sections = At<int32_t>(rec, l.sectionCount), extras = At<int32_t>(rec, l.extraCount);
    if (sections < 0 || sections > kMaxCount || extras < 0 || extras > kMaxCount)
        return false;
    if (!put(reinterpret_cast<uintptr_t>(rec)) || !put(At<uintptr_t>(rec, l.hull)) || !put(sections))
        return false;
    const auto* list = At<const uint8_t* const*>(rec, l.sections);
    for (int i = 0; i < sections; ++i) {
        const uint8_t* section = list[i];
        const int count = At<int32_t>(section, l.componentCount);
        if (count < 0 || count > kMaxCount)
            return false;
        if (!put(reinterpret_cast<uintptr_t>(section)) || !put(At<uintptr_t>(section, l.sectionTemplate)) ||
            !put(count))
            return false;
        const auto* comps = At<const uint8_t*>(section, l.components);
        for (int c = 0; c < count; ++c)
            if (!put(At<uintptr_t>(comps + static_cast<size_t>(c) * l.componentSize, l.componentTemplate)))
                return false;
    }
    if (!put(extras))
        return false;
    const auto* extra = At<const uintptr_t*>(rec, l.extras);
    for (int i = 0; i < extras; ++i)
        if (!put(extra[i]))
            return false;
    n = at;
    return true;
}

// The whole key: both getters' designs, the stage, then each getter's record.
inline int BuildKey(uintptr_t* key, int cap, const uint8_t* designA, const uint8_t* designB, int stage,
                    const Layout& l) {
    if (cap < 3)
        return -1;
    int n = 0;
    key[n++] = reinterpret_cast<uintptr_t>(designA);
    key[n++] = reinterpret_cast<uintptr_t>(designB);
    key[n++] = static_cast<uintptr_t>(static_cast<uint32_t>(stage));
    if (!AppendRecord(key, cap, n, StageRecord(designA, stage, l), l) ||
        !AppendRecord(key, cap, n, StageRecord(designB, stage, l), l))
        return -1;
    return n;
}

// Each ship's key and the frame stamp its values were left with. Keyed by the implementation's
// address, with the ship's id beside it; striped locks, as a few fleet updates run on worker threads.
class Memo {
public:
    // The values at `impl` are what the key would compute: same ship, stamp untouched since we last
    // saw it, same key.
    bool Matches(uintptr_t impl, uint32_t ship, uint64_t stamp, const uintptr_t* key, int n) {
        Stripe& s = StripeOf(impl);
        AcquireSRWLockShared(&s.lock);
        bool same = false;
        auto it = s.map.find(impl);
        if (it != s.map.end()) {
            const Entry& e = it->second;
            same = e.ship == ship && e.stamp == stamp && e.key.size() == static_cast<size_t>(n) &&
                   memcmp(e.key.data(), key, sizeof(uintptr_t) * n) == 0;
        }
        ReleaseSRWLockShared(&s.lock);
        return same;
    }

    void Store(uintptr_t impl, uint32_t ship, uint64_t stamp, const uintptr_t* key, int n) {
        Stripe& s = StripeOf(impl);
        AcquireSRWLockExclusive(&s.lock);
        if (s.map.size() >= kStripeLimit && s.map.find(impl) == s.map.end())
            s.map.clear(); // entries of ships long gone; dropping them only costs recalculations
        Entry& e = s.map[impl];
        e.ship = ship;
        e.stamp = stamp;
        e.key.assign(key, key + n);
        ReleaseSRWLockExclusive(&s.lock);
    }

    void SetStamp(uintptr_t impl, uint64_t stamp) {
        Stripe& s = StripeOf(impl);
        AcquireSRWLockExclusive(&s.lock);
        auto it = s.map.find(impl);
        if (it != s.map.end())
            it->second.stamp = stamp;
        ReleaseSRWLockExclusive(&s.lock);
    }

    void Forget(uintptr_t impl) {
        Stripe& s = StripeOf(impl);
        AcquireSRWLockExclusive(&s.lock);
        s.map.erase(impl);
        ReleaseSRWLockExclusive(&s.lock);
    }

    void Clear() {
        for (Stripe& s : stripes_) {
            AcquireSRWLockExclusive(&s.lock);
            s.map.clear();
            ReleaseSRWLockExclusive(&s.lock);
        }
    }

    size_t Size() {
        size_t total = 0;
        for (Stripe& s : stripes_) {
            AcquireSRWLockShared(&s.lock);
            total += s.map.size();
            ReleaseSRWLockShared(&s.lock);
        }
        return total;
    }

private:
    static constexpr size_t kStripes = 64, kStripeLimit = 8192;
    struct Entry {
        uint32_t ship = 0;
        uint64_t stamp = 0;
        std::vector<uintptr_t> key;
    };
    struct Stripe {
        SRWLOCK lock = SRWLOCK_INIT;
        std::unordered_map<uintptr_t, Entry> map;
    };
    Stripe& StripeOf(uintptr_t impl) { return stripes_[(impl >> 4) * 0x9E3779B97F4A7C15ull >> 58]; }
    Stripe stripes_[kStripes];
};

// --- Verify mode: everything a reader of the values sees, as 64-bit words ----------------------
// Pointers to heap buffers are left out (a recalculation may move them); pointers to templates and
// the contents of every array are kept. Layout of NShipDesign::CCalculatedValues as in the 4.5.2
// GOG PDB (size 0x510, unchanged in 4.6): 26 SShipDesignStat (0x20: total, contributions array) at
// +0, twelve fixed-point averages at +0x340, CModifier at +0x3A0, class, sensor and hyperlane range
// at +0x458, best planet killer +0x468, six arrays (0x18: data +8, size +0x14) at +0x470, behavior
// +0x500, five flags +0x508.
struct ValueLayout {
    uint32_t stats = 0, statCount = 26, statSize = 0x20, contributions = 0x8, contributionSize = 0x48;
    uint32_t averages = 0x340, averageCount = 12;
    uint32_t modifier = 0x3A0, modTypes = 0x10, modTypeCount = 0x1C, modEntries = 0x38, modEntryCount = 0x44,
             modRecords = 0x90, modRecordCount = 0x9C, recordSize = 0x20;
    uint32_t scalars = 0x458, arrays = 0x470, behavior = 0x500, flags = 0x508, flagCount = 5;
    uint32_t arrayData = 0x8, arraySize = 0x14;
    uint32_t elementSizes[6] = {8, 8, 0x10, 0x10, 0x10, 8};
};

inline void PushBytes(std::vector<uint64_t>& out, const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; i += 8) {
        uint64_t w = 0;
        memcpy(&w, p + i, n - i < 8 ? n - i : 8);
        out.push_back(w);
    }
}

// A game CString's text (kind +0, buffer or pointer +0x10, size +0x20, capacity +0x28).
inline void PushString(std::vector<uint64_t>& out, const uint8_t* s) {
    const uint64_t size = At<uint64_t>(s, 0x20), cap = At<uint64_t>(s, 0x28);
    const uint8_t* text = cap > 0xF ? At<const uint8_t*>(s, 0x10) : s + 0x10;
    out.push_back(size);
    if (size < (1u << 16))
        PushBytes(out, text, static_cast<size_t>(size));
}

inline void PushArray(std::vector<uint64_t>& out, const uint8_t* array, uint32_t element, const ValueLayout& v) {
    const int32_t n = At<int32_t>(array, v.arraySize);
    out.push_back(static_cast<uint64_t>(n));
    if (n > 0 && n < (1 << 16))
        PushBytes(out, At<const uint8_t*>(array, v.arrayData), static_cast<size_t>(n) * element);
}

inline void PushModifier(std::vector<uint64_t>& out, const uint8_t* mod, const ValueLayout& v) {
    const int32_t types = At<int32_t>(mod, v.modTypeCount), entries = At<int32_t>(mod, v.modEntryCount),
                  records = At<int32_t>(mod, v.modRecordCount);
    out.push_back(static_cast<uint64_t>(types));
    out.push_back(static_cast<uint64_t>(entries));
    out.push_back(static_cast<uint64_t>(records));
    if (types > 0 && types < (1 << 16))
        PushBytes(out, At<const uint8_t*>(mod, v.modTypes), static_cast<size_t>(types) * 4);
    if (entries > 0 && entries < (1 << 16))
        PushBytes(out, At<const uint8_t*>(mod, v.modEntries), static_cast<size_t>(entries) * 16);
    if (records > 0 && records < (1 << 12)) {
        // A record holds a fresh clone of its source and of its name: compare their contents.
        const uint8_t* rec = At<const uint8_t*>(mod, v.modRecords);
        for (int32_t i = 0; i < records; ++i, rec += v.recordSize) {
            out.push_back(At<uint64_t>(rec, 8));                                    // multiplier
            out.push_back(At<uint32_t>(rec, 0x18) | uint64_t{At<uint8_t>(rec, 0x1C)} << 32);
            if (const uint8_t* source = At<const uint8_t*>(rec, 0))
                PushModifier(out, source, v);
        }
    }
}

inline void Fingerprint(std::vector<uint64_t>& out, const uint8_t* values, const uint8_t* bestHolder,
                        const Layout& l, const ValueLayout& v) {
    out.clear();
    for (uint32_t i = 0; i < v.statCount; ++i) {
        const uint8_t* stat = values + v.stats + i * v.statSize;
        out.push_back(At<uint64_t>(stat, 0));
        const uint8_t* contribs = stat + v.contributions;
        const int32_t n = At<int32_t>(contribs, v.arraySize);
        out.push_back(static_cast<uint64_t>(n));
        if (n <= 0 || n >= (1 << 12))
            continue;
        const uint8_t* c = At<const uint8_t*>(contribs, v.arrayData);
        for (int32_t k = 0; k < n; ++k, c += v.contributionSize) {
            PushBytes(out, c, 0x10);         // amount, mode, source type
            out.push_back(At<uint32_t>(c, 0x40)); // source hash
            PushString(out, c + 0x10);       // source name
        }
    }
    PushBytes(out, values + v.averages, v.averageCount * 8);
    PushModifier(out, values + v.modifier, v);
    PushBytes(out, values + v.scalars, 0x18);
    for (uint32_t i = 0; i < 6; ++i)
        PushArray(out, values + v.arrays + i * 0x18, v.elementSizes[i], v);
    out.push_back(At<uint64_t>(values, v.behavior));
    PushBytes(out, values + v.flags, v.flagCount);
    out.push_back(bestHolder ? At<uint64_t>(bestHolder, l.best) : 0);
}

} // namespace designvals
