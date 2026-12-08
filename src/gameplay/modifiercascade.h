// Pure-C++ set-based content hashing for modifier_cascade_gate (no game access).
// Compares a CModifierNode's entries (value, type) and parent records (multiplier, name hash,
// category) as unordered sets so a rebuild listing the same entries in a different order still
// produces the same hash.
#pragma once
#include <cstddef>
#include <cstdint>

namespace modifiercascade {

inline uint64_t Mix64(uint64_t x) {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ull;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

struct Entry {
    uint64_t value;
    uint32_t type;
};

struct Parent {
    uint64_t multiplier;
    uint64_t nameHash;
    uint32_t category;
};

// Order-independent hash of a modifier's entries and parent records.
inline uint64_t HashContent(const Entry* entries, int entryCount, const Parent* parents, int parentCount) {
    uint64_t h = Mix64(static_cast<uint64_t>(entryCount) * 0x9E3779B97F4A7C15ull);
    for (int i = 0; i < entryCount; ++i)
        h += Mix64(entries[i].value * 0x9E3779B97F4A7C15ull + entries[i].type);
    h += Mix64(static_cast<uint64_t>(parentCount) * 0xC2B2AE3D27D4EB4Full);
    for (int i = 0; i < parentCount; ++i) {
        uint64_t r = Mix64(parents[i].multiplier + 0x1234567ull);
        r = Mix64(r ^ parents[i].nameHash);
        r = Mix64(r ^ parents[i].category);
        h += r;
    }
    return h;
}

} // namespace modifiercascade
