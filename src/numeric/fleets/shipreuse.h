// Bounded, per-thread caches for pure SEF calculations. No game pointers in formula keys.
#pragma once
#include "../numericbig.h"
#include <cstring>
#include <type_traits>

namespace shipreuse {
using numeric::Integer;
inline numeric::FastPath power, component, hull, neutral;

template <class Key, class Result = int64_t> struct Table {
    static_assert(std::has_unique_object_representations_v<Key> && sizeof(Key) % 8 == 0);
    struct Slot {
        Key key;
        Result result;
        bool valid;
        bool Matches(const Key& input) const {
            return valid && std::memcmp(&key, &input, sizeof(Key)) == 0;
        }
    };
    Slot rows[512];

    Slot& Find(const Key& key) {
        uint64_t hash = 0x9e3779b97f4a7c15ull;
        for (size_t i = 0; i < sizeof(Key); i += 8) {
            uint64_t word;
            std::memcpy(&word, reinterpret_cast<const uint8_t*>(&key) + i, 8);
            hash = (hash ^ word) * 0x9e3779b97f4a7c15ull;
        }
        return rows[hash >> 55];
    }
};

template <class Key, class Calculate>
inline auto Formula(numeric::FastPath& path, const Key& input, Calculate calculate) {
    using R = decltype(calculate(input));
    if (!path.Active())
        return calculate(input);
    static thread_local Table<Key> cache{};
    auto& slot = cache.Find(input);
    if (slot.Matches(input)) {
        const R candidate(slot.result);
        if (!path.verify)
            return candidate;
        auto reference = calculate(input);
        path.Compared(candidate == reference);
        return reference;
    }
    auto answer = calculate(input);
    if constexpr (std::is_same_v<R, Integer>) {
        // A wide intermediate can cancel later. Never store a saturated substitute.
        int64_t raw = answer.Clamp();
        if (answer == Integer(raw))
            slot = {input, raw, true};
    } else {
        static_assert(std::is_same_v<R, int64_t>);
        slot = {input, answer, true};
    }
    return answer;
}

// Inputs have already been read, including the nonnegative multiplier clamp.
inline Integer Scale(const Integer& amount, const Integer& multiplier) {
    if (neutral.Active()) {
        const bool zero = amount.Zero() || multiplier.Zero();
        if (zero || multiplier == Integer(100000)) {
            Integer candidate = zero ? Integer() : amount;
            if (!neutral.verify)
                return candidate;
            auto reference = amount * multiplier / Integer(100000);
            neutral.Compared(candidate == reference);
            return reference;
        }
    }
    return amount * multiplier / Integer(100000);
}

// The AI reads world state during planning. This table exists only on the stack
// of one CAICore::Update. Never share results between AI jobs or command passes.
struct FleetKey {
    uintptr_t fleet, ships;
    uint32_t id;
    int32_t count;
};
struct Totals {
    int64_t current, maximum;
};
using HullTable = Table<FleetKey, Totals>;
inline thread_local HullTable* planning = nullptr;

template <class Calculate>
inline bool Hull(const FleetKey& key, int64_t& current, int64_t& maximum, Calculate calculate) {
    if (!planning || !hull.Active() || key.count <= 0 || !key.ships || key.id == UINT32_MAX)
        return calculate(current, maximum);
    auto& slot = planning->Find(key);
    if (slot.Matches(key)) {
        const auto candidate = slot.result;
        if (!hull.verify) {
            current = candidate.current;
            maximum = candidate.maximum;
            return true;
        }
        if (!calculate(current, maximum))
            return false;
        hull.Compared(current == candidate.current && maximum == candidate.maximum);
        return true;
    }
    if (!calculate(current, maximum))
        return false;
    slot = {key, {current, maximum}, true};
    return true;
}
} // namespace shipreuse
