// [gameplay] multiplicative_modifiers: the arithmetic, with no game access, so
// test/modifiercurve_test.cpp checks it on its own.
//
// The game adds every source of a modifier into one total per key (CPdxModifier::AddModifierEntry,
// AddModifierValueOnly) and its readers use 1 + total. For the listed keys a source is combined
// instead as (1 + total) * (1 + value) - 1: each source applies to what the others left, so
// reductions shrink toward -100% without reaching it (-50% twice is -75%, three times -87.5%).
// A source added with a scale s (1.0 for most; a parent node's modifier, a per-pop multiplier, -1 to
// take a source back out) applies (1 + value)^s. Multiplying is associative and commutative, so the
// node tree (a planet's total holding its country's) gives the same result as one flat product.
//
// Everything is integer fixed point (1.0 = 100000), truncating toward zero as the game does, so every
// multiplayer peer computes the same numbers.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace modifiercurve {

constexpr int64_t kOne = 100000; // 1.0 in the game's fixed point
constexpr int64_t kMax = INT64_MAX;

// a * b / kOne for factors >= 0, truncated, saturating at kMax instead of wrapping.
inline int64_t Mul(int64_t a, int64_t b) {
    if (a <= 0 || b <= 0)
        return 0;
    const int64_t larger = a > b ? a : b, smaller = a < b ? a : b;
    if (larger <= 3037000499ll) // both factors' product fits in 63 bits
        return larger * smaller / kOne;
    const int64_t whole = larger / kOne, part = larger % kOne;
    if (whole > kMax / smaller)
        return kMax;
    const int64_t high = whole * smaller;
    const int64_t low = smaller <= 3037000499ll / kOne * kOne ? part * smaller / kOne
                                                               : part * (smaller / kOne) + part * (smaller % kOne) / kOne;
    return high > kMax - low ? kMax : high + low;
}

// 1 / f in fixed point (kOne * kOne / f), for f > 0.
inline int64_t Inverse(int64_t f) { return f <= 0 ? kMax : kOne * kOne / f; }

// f^s for a factor f >= 0 and a fixed-point exponent s: the whole part of s by repeated squaring, the
// fractional part as 1 + frac * (f - 1) (exact at 0 and 1, a slight underestimate between).
// Returns kOne (no change) when f is 0 and s < 0: a source that zeroed the total can't be taken back.
inline int64_t Pow(int64_t f, int64_t s) {
    if (f < 0)
        f = 0;
    if (s == kOne)
        return f;
    if (s == 0)
        return kOne;
    if (f == 0)
        return s < 0 ? kOne : 0;
    int64_t whole = s / kOne; // toward zero; frac keeps the sign of s
    const int64_t frac = s % kOne;
    const bool invert = whole < 0;
    uint64_t n = invert ? static_cast<uint64_t>(-(whole + 1)) + 1 : static_cast<uint64_t>(whole);
    int64_t result = kOne, base = f;
    while (n) {
        if (n & 1)
            result = Mul(result, base);
        n >>= 1;
        if (n)
            base = Mul(base, base);
        if (result == 0 || result == kMax)
            break;
    }
    if (invert)
        result = result == 0 ? kMax : Inverse(result);
    if (frac) {
        // 1 + frac * (f - 1), computed without overflow for any f.
        const int64_t delta = f - kOne;
        const int64_t step = Mul(delta < 0 ? -delta : delta, frac < 0 ? -frac : frac);
        const bool up = (delta >= 0) == (frac > 0);
        int64_t factor = up ? (step > kMax - kOne ? kMax : kOne + step) : kOne - step;
        if (factor < 0)
            factor = 0;
        result = Mul(result, factor);
    }
    return result;
}

// The total after adding a source `value` with scale `scale` to `total`: (1 + total) * (1 + value)^scale - 1.
// A factor below zero (a total or value under -100%) counts as zero.
inline int64_t Combine(int64_t total, int64_t value, int64_t scale) {
    const int64_t had = total < -kOne ? 0 : (total > kMax - kOne ? kMax : total + kOne);
    const int64_t source = value < -kOne ? 0 : (value > kMax - kOne ? kMax : value + kOne);
    if (source == 0 && scale < 0)
        return total;
    const int64_t factor = Pow(source, scale);
    int64_t f = Mul(had, factor);
    // Only a source of -100% or below zeroes a total: products too small for the fixed point keep
    // its smallest step (-99.999%).
    if (f == 0 && had > 0 && source > 0)
        f = 1;
    return f - kOne;
}

// A '*' glob over ASCII, case-insensitive: "*_upkeep_mult" matches "ships_upkeep_mult".
inline bool Glob(const char* pattern, const char* text, size_t textLength) {
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    const char* star = nullptr;
    size_t ti = 0, starText = 0;
    const char* p = pattern;
    while (ti < textLength) {
        if (*p == '*') {
            star = p++;
            starText = ti;
        } else if (*p && lower(*p) == lower(text[ti])) {
            ++p;
            ++ti;
        } else if (star) {
            p = star + 1;
            ti = ++starText;
        } else {
            return false;
        }
    }
    while (*p == '*')
        ++p;
    return *p == 0;
}

// The ini's key list: patterns separated by commas, spaces or semicolons.
inline std::vector<std::string> ParseKeys(const std::string& text) {
    std::vector<std::string> keys;
    std::string current;
    for (char c : text) {
        if (c == ',' || c == ' ' || c == '\t' || c == ';') {
            if (!current.empty())
                keys.push_back(current);
            current.clear();
        } else {
            current += c;
        }
    }
    if (!current.empty())
        keys.push_back(current);
    return keys;
}

inline bool Listed(const std::vector<std::string>& keys, const char* name, size_t length) {
    for (const std::string& k : keys) {
        if (Glob(k.c_str(), name, length))
            return true;
    }
    return false;
}

// Whether a key is eligible for multiplicative combination: its definition must have ShowAsPercent
// (CPdxModifierDefinition::_Settings bit 0) and its name must not end in "_add" (case-insensitive).
// Flat additive keys (defense armies, jobs, districts, etc.) explode as (1 + value)^scale if multiplied.
inline bool Eligible(const char* name, size_t length, uint32_t settings) {
    if ((settings & 1u) == 0)
        return false;
    if (length >= 4) {
        auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        if (name[length - 4] == '_' && lower(name[length - 3]) == 'a' && lower(name[length - 2]) == 'd' &&
            lower(name[length - 1]) == 'd')
            return false;
    }
    return true;
}

// A number for the multiplayer checksum: the same list gives the same number (FNV-1a, 1..2^31-1).
inline long KeysHash(const std::vector<std::string>& keys) {
    uint32_t h = 2166136261u;
    for (const std::string& k : keys) {
        for (char c : k) {
            h ^= static_cast<uint8_t>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
            h *= 16777619u;
        }
        h ^= 0xFF;
        h *= 16777619u;
    }
    const long v = static_cast<long>(h & 0x7FFFFFFF);
    return v ? v : 1;
}

} // namespace modifiercurve
