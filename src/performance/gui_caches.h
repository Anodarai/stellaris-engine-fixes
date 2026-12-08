// Pure-C++ cache helpers for design upkeep and per-frame GUI caches (no game access):
//   - InputActions / SampleInput: detects key or mouse button changes on the GUI thread
//   - Fresh(): checks game-day generation, max age, and input settle window
//   - FindWay(): 4-way set-associative lookup with LRU/oldest eviction
//   - UpkeepOnceState: per-evaluation category multiplier cache for design_upkeep_once
#pragma once
#include <windows.h>

#pragma comment(lib, "user32.lib")

#include <cstddef>
#include <cstdint>

namespace guicache {

inline constexpr uint64_t kSettleMs = 100;
inline constexpr uint64_t kDesignAgeMs = 1000;
inline constexpr uint64_t kUpgradeAgeMs = 1000;
inline constexpr uint64_t kPowerAgeMs = 1000;
inline constexpr uint64_t kPathAgeMs = 500;

struct InputActions {
    uint64_t epoch = 1;
    uint64_t changedMs = 0;
};

// Samples the thread's keyboard/mouse button state at most once per millisecond.
inline InputActions SampleInput(uint64_t nowMs) {
    struct State {
        uint64_t epoch = 1;
        uint64_t changed = 0;
        uint64_t sampled = 0;
        uint64_t keys = 0;
    };
    static thread_local State s;
    if (nowMs != s.sampled) {
        s.sampled = nowMs;
        BYTE keys[256];
        if (GetKeyboardState(keys)) {
            uint64_t down = 1469598103934665603ull;
            for (BYTE k : keys)
                down = (down ^ static_cast<uint64_t>(k & 0x80)) * 1099511628211ull;
            static constexpr int kButtons[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON};
            bool pressed = false;
            for (int btn : kButtons)
                pressed |= (GetAsyncKeyState(btn) & 1) != 0;
            if (s.keys == 0) {
                s.keys = down;
            } else if (down != s.keys || pressed) {
                s.keys = down;
                ++s.epoch;
                s.changed = nowMs;
            }
        }
    }
    return {s.epoch, s.changed};
}

// True when a cached entry from `entryGen` built at `builtMs` is still valid at `nowMs`
// for `generation`, `maxAgeMs`, and `actions`.
inline bool Fresh(uint64_t entryGen, uint64_t builtMs, uint64_t generation, uint64_t nowMs, uint64_t maxAgeMs,
                  const InputActions& actions) {
    if (builtMs == 0 || entryGen != generation || nowMs - builtMs >= maxAgeMs)
        return false;
    const uint64_t settled = actions.changedMs ? actions.changedMs + kSettleMs : 0;
    return nowMs < settled || builtMs >= settled;
}

inline uint64_t Mix(uint64_t hash, uint64_t part) {
    return (hash ^ part) * 0x9E3779B97F4A7C15ull;
}

// 4-way set-associative lookup; returns matching slot or nullptr (setting *spare to oldest/empty).
template <typename Entry, size_t N, typename SameFn>
inline Entry* FindWay(Entry (&table)[N], uint64_t hash, const SameFn& same, Entry** spare) {
    constexpr size_t kWays = 4;
    Entry* oldest = nullptr;
    for (size_t k = 0; k < kWays; ++k) {
        Entry& e = table[((hash >> 32) + k) % N];
        if (e.built && same(e))
            return &e;
        if (!oldest || e.built < oldest->built)
            oldest = &e;
    }
    if (spare)
        *spare = oldest;
    return nullptr;
}

// Per-thread state for design_upkeep_once: caches the sum added by (GlobalMult + PerResourceMult)
// for each economic category within one CShipGrowthStageEconomicUnit::CalcUpkeepResource call.
struct UpkeepOnceState {
    static constexpr int kSlots = 8;
    bool active = false;
    bool verify = false;
    bool skipResource = false;
    bool checkVerify = false;
    int count = 0;
    const void* pendingCategory = nullptr;
    int64_t baseSum = 0;
    int64_t expectedSum = 0;
    uint32_t kept = 0, computed = 0, mismatches = 0;
    struct Item {
        const void* category;
        int64_t delta;
    } items[kSlots]{};

    // Returns true if the caller should skip BOTH the global and per-resource calls.
    bool OnGlobal(const void* category, int64_t* sum) {
        skipResource = false;
        checkVerify = false;
        pendingCategory = nullptr;
        for (int i = 0; i < count; ++i) {
            if (items[i].category != category)
                continue;
            if (!verify) {
                *sum += items[i].delta;
                skipResource = true;
                ++kept;
                return true;
            }
            expectedSum = *sum + items[i].delta;
            checkVerify = true;
            return false;
        }
        pendingCategory = category;
        baseSum = *sum;
        return false;
    }

    // Called after the per-resource multiplier call finishes (when not skipped).
    // Returns false only on a verify mismatch.
    bool OnResourceDone(const void* category, int64_t finalSum) {
        bool ok = true;
        if (checkVerify) {
            checkVerify = false;
            if (finalSum == expectedSum) {
                ++kept;
            } else {
                ++mismatches;
                ok = false;
            }
        } else if (pendingCategory == category) {
            if (count < kSlots)
                items[count++] = {category, finalSum - baseSum};
            ++computed;
        }
        pendingCategory = nullptr;
        return ok;
    }
};

} // namespace guicache
