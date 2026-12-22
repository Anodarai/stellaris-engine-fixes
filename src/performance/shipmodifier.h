// [speed] fast_ship_modifiers: the two searches of CShipSize::GetModifierValue, done in one pass
// with SIMD. No game access, so test/shipmodifier_test.cpp checks it against the plain loop.
//
// The game's function looks a ship modifier's type array (`int`s) up for a modifier type, then for
// the hull-size variant of it (GetModifierType), each from the start; both usually find nothing in
// about 40 entries (re/late_game_461.md section 3). Here one pass compares each block of entries
// with both types and keeps the first index of each, which is what the game's loops return.
#pragma once

#include <immintrin.h>
#include <intrin.h>
#include <cstdint>

namespace shipmod {

struct Found {
    int first = -1;  // the first index holding `a`, or -1
    int second = -1; // the first index holding `b`, or -1
};

inline Found FindScalar(const int32_t* types, int n, int32_t a, int32_t b) {
    Found f;
    for (int i = 0; i < n; ++i) {
        if (f.first < 0 && types[i] == a)
            f.first = i;
        if (f.second < 0 && types[i] == b)
            f.second = i;
    }
    return f;
}

inline int LowestBit(unsigned mask) {
    unsigned long i;
    _BitScanForward(&i, mask);
    return static_cast<int>(i);
}

// Numeric fixes also query individual keys. For Pair=false the second index stays -1.
template <bool Pair> inline void FinishScalar(const int32_t* types, int i, int n, int32_t a, int32_t b, Found& f) {
    for (; i < n && (f.first < 0 || (Pair && f.second < 0)); ++i) {
        if (f.first < 0 && types[i] == a)
            f.first = i;
        if constexpr (Pair) {
            if (f.second < 0 && types[i] == b)
                f.second = i;
        }
    }
}

template <bool Pair = true> inline Found FindSse2(const int32_t* types, int n, int32_t a, int32_t b) {
    Found f;
    const __m128i ka = _mm_set1_epi32(a), kb = _mm_set1_epi32(b);
    int i = 0;
    for (; i <= n - 4; i += 4) {
        __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(types + i));
        unsigned ma = static_cast<unsigned>(_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(v, ka))));
        if (ma && f.first < 0)
            f.first = i + LowestBit(ma);
        if constexpr (Pair) {
            unsigned mb = static_cast<unsigned>(_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(v, kb))));
            if (mb && f.second < 0)
                f.second = i + LowestBit(mb);
        }
        if (f.first >= 0 && (!Pair || f.second >= 0))
            return f;
    }
    FinishScalar<Pair>(types, i, n, a, b, f);
    return f;
}

// Only called when the processor has AVX2 (checked once at install).
template <bool Pair = true> inline Found FindAvx2(const int32_t* types, int n, int32_t a, int32_t b) {
    Found f;
    const __m256i ka = _mm256_set1_epi32(a), kb = _mm256_set1_epi32(b);
    int i = 0;
    for (; i <= n - 8; i += 8) {
        __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(types + i));
        unsigned ma = static_cast<unsigned>(_mm256_movemask_ps(_mm256_castsi256_ps(_mm256_cmpeq_epi32(v, ka))));
        if (ma && f.first < 0)
            f.first = i + LowestBit(ma);
        if constexpr (Pair) {
            unsigned mb = static_cast<unsigned>(_mm256_movemask_ps(_mm256_castsi256_ps(_mm256_cmpeq_epi32(v, kb))));
            if (mb && f.second < 0)
                f.second = i + LowestBit(mb);
        }
        if (f.first >= 0 && (!Pair || f.second >= 0))
            return f;
    }
    FinishScalar<Pair>(types, i, n, a, b, f);
    return f;
}

// An entry's value as the game adds it: types whose flag is set are kept within [0, 100000].
inline int64_t Clamped(int64_t value, bool clamp) {
    if (!clamp)
        return value;
    if (value < 0)
        return 0;
    return value > 100000 ? 100000 : value;
}

} // namespace shipmod
