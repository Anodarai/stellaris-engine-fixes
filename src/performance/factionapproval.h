// [speed] fast_faction_approval: the arithmetic of CPopFactionDemandType::CalcApprovalEffect
// (4.6.x), with no game access, so test/factionapproval_test.cpp checks it on its own.
//
// The game's function takes the demand's approval for the fulfilled or the unfulfilled case, scales
// it, copies the country's and the faction's modifiers into a new array and asks the modifier
// multiplier function for that approval type; 83% of its time is the copies (re/script_profile_461.md
// section 1). The same answer comes from reading the two modifiers where they are. Every step here
// is the game's own, wrapping on overflow as its 64-bit registers do.
#pragma once

#include <cstdint>

namespace factionapproval {

constexpr int64_t kOne = 100000; // 1.0 in the game's fixed point

// The game's test for the plain product: both factors within +-0xB504F333, whose square fits in 63 bits.
inline bool Small(int64_t x) { return static_cast<uint64_t>(x) + 0xB504F333ull <= 0x16A09E666ull; }

// Fixed-point a*b: the plain product when both are small, otherwise split the larger factor by
// kOne so the product doesn't overflow. Divisions truncate toward zero, as the game's do.
inline int64_t Multiply(int64_t a, int64_t b) {
    if (Small(a) && Small(b))
        return a * b / kOne;
    const int64_t larger = a > b ? a : b, smaller = a < b ? a : b;
    const int64_t low = static_cast<int64_t>(static_cast<uint64_t>(larger % kOne) * static_cast<uint64_t>(smaller));
    return static_cast<int64_t>(static_cast<uint64_t>(low / kOne) +
                                static_cast<uint64_t>(larger / kOne) * static_cast<uint64_t>(smaller));
}

// A modifier's value for `type`: the first entry of that type, or 0; types whose flag is set are kept
// within [0, kOne]. `values` holds 16-byte entries whose first 8 bytes are the value.
inline int64_t ModifierValue(const int32_t* types, int count, const uint8_t* values, int32_t type, bool clamp) {
    for (int i = 0; i < count; ++i) {
        if (types[i] != type)
            continue;
        const int64_t v = *reinterpret_cast<const int64_t*>(values + static_cast<int64_t>(i) * 16);
        if (!clamp)
            return v;
        if (v < 0)
            return 0;
        return v > kOne ? kOne : v;
    }
    return 0;
}

// The multiplier from the modifiers' sum: 1 + sum, but at least the type's floor, and at least 0.
inline int64_t Multiplier(int64_t sum, int64_t floor) {
    const int64_t lowest = floor > 0 ? floor : 0;
    const int64_t m = static_cast<int64_t>(static_cast<uint64_t>(sum) + static_cast<uint64_t>(kOne));
    return m < lowest ? lowest : m;
}

// The approval effect: the demand's approval times 0.01 (the game's x*1000/kOne), times the multiplier.
inline int64_t Effect(int64_t approval, int64_t multiplier) { return Multiply(Multiply(approval, 1000), multiplier); }

} // namespace factionapproval
