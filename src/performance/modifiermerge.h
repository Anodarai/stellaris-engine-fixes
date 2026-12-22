// The unscaled AddModifierEntry call inside AddModifierInternal. Its caller has already
// filtered the source by the destination category, include mask and exclude mask.
#pragma once
#include <cstdint>
#include <immintrin.h>
#include <intrin.h>

namespace modifiermerge {
struct Entry {
    int64_t value;
    int32_t type;
    int32_t pad;
};
static_assert(sizeof(Entry) == 16);

struct Array {
    int32_t* types;
    Entry* entries;
    int32_t count;
    int32_t typeCapacity, entryCapacity;
};

// First match, including on malformed lists with a repeated key. No loads past the last type.
// Return n for an append. SSE2 is always present on Windows x64.
inline int Find(const int32_t* types, int n, int32_t type) {
    const auto key = _mm_set1_epi32(type);
    int i = 0;
    for (; i <= n - 4; i += 4) {
        const auto v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(types + i));
        unsigned mask = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(v, key)));
        if (mask) {
            unsigned long bit;
            _BitScanForward(&bit, mask);
            return i + static_cast<int>(bit);
        }
    }
    while (i < n && types[i] != type)
        ++i;
    return i;
}

struct Change {
    int index;
    Entry entry;
    bool append;
};

// Leave growth, first use of a definition and unusual layouts to the original. The unscaled
// instruction is a wrapping ADD. Keep the existing entry's fourth word on a hit.
inline bool Plan(Array a, Entry source, const uint32_t* settings, Change& out) {
    if (a.count < 0 || a.count > a.typeCapacity || a.count > a.entryCapacity || !a.types || !a.entries)
        return false;
    const int i = Find(a.types, a.count, source.type);
    if (i < a.count) {
        if (a.entries[i].type != source.type)
            return false;
        out = {i, a.entries[i], false};
        out.entry.value =
            static_cast<int64_t>(static_cast<uint64_t>(out.entry.value) + static_cast<uint64_t>(source.value));
    } else {
        if (i == a.typeCapacity || i == a.entryCapacity || !(*settings & 0x20000000u))
            return false;
        out = {i, {source.value, source.type, 0}, true};
    }
    return true;
}

inline void Apply(Array a, int& typeCount, int& entryCount, const Change& c) {
    if (c.append) {
        a.types[c.index] = c.entry.type;
        a.entries[c.index] = c.entry;
        ++typeCount;
        ++entryCount;
    } else {
        a.entries[c.index].value = c.entry.value;
    }
}

inline bool Matches(Array after, int entryCount, int expectedCount, const Change& c) {
    if (after.count != expectedCount || entryCount != expectedCount || after.types[c.index] != c.entry.type)
        return false;
    const Entry& got = after.entries[c.index];
    return got.value == c.entry.value && got.type == c.entry.type && got.pad == c.entry.pad;
}
} // namespace modifiermerge
