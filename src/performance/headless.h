// [headless] settings that know nothing about the game: the affinity text and the task scheduler's
// size for a set of logical processors (headless_runtime.inl, re/headless.md). Tested by
// test/headless_test.cpp.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace headless {

// Parses an affinity setting: a hex mask ("0xFF") or a list of processor numbers and ranges
// ("0-7", "0-3,8,10-11"), processors 0..63. Empty text gives mask 0 (no change). False and `error`
// for anything else, including an empty set.
inline bool ParseAffinity(const std::string& text, uint64_t& mask, std::string& error) {
    mask = 0;
    size_t i = 0, n = text.size();
    auto skipSpace = [&] {
        while (i < n && (text[i] == ' ' || text[i] == '\t'))
            ++i;
    };
    skipSpace();
    if (i == n)
        return true;
    if (n - i > 2 && text[i] == '0' && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
        i += 2;
        int digits = 0;
        for (; i < n && digits <= 16; ++i, ++digits) {
            char c = text[i];
            int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (v < 0)
                break;
            mask = (mask << 4) | static_cast<uint64_t>(v);
        }
        skipSpace();
        if (digits == 0 || digits > 16 || i != n) {
            error = "affinity: expected a hex mask of at most 16 digits";
            mask = 0;
            return false;
        }
    } else {
        auto number = [&](int& out) {
            if (i >= n || text[i] < '0' || text[i] > '9')
                return false;
            out = 0;
            while (i < n && text[i] >= '0' && text[i] <= '9') {
                out = out * 10 + (text[i] - '0');
                if (out > 63)
                    return false;
                ++i;
            }
            return true;
        };
        while (true) {
            skipSpace();
            int first = 0, last = 0;
            if (!number(first)) {
                error = "affinity: expected processor numbers 0..63, like 0-7 or 0-3,8";
                mask = 0;
                return false;
            }
            last = first;
            skipSpace();
            if (i < n && text[i] == '-') {
                ++i;
                skipSpace();
                if (!number(last) || last < first) {
                    error = "affinity: a range must be low-high with processors 0..63";
                    mask = 0;
                    return false;
                }
                skipSpace();
            }
            for (int p = first; p <= last; ++p)
                mask |= uint64_t(1) << p;
            if (i == n)
                break;
            if (text[i] != ',') {
                error = "affinity: separate processors and ranges with commas";
                mask = 0;
                return false;
            }
            ++i;
        }
    }
    if (!mask) {
        error = "affinity: the set of processors is empty";
        return false;
    }
    return true;
}

inline int CountBits(uint64_t v) {
    int n = 0;
    for (; v; v &= v - 1)
        ++n;
    return n;
}

// What the game's GetNumUsableThreads would answer on a machine made of only the processors in
// `mask`: max(logical / 2, physical cores), 4 when that is 0. `cores` holds one mask of logical
// processors per physical core; a core counts when any of its processors is in `mask`.
inline int UsableThreads(uint64_t mask, const std::vector<uint64_t>& cores) {
    const int logical = CountBits(mask);
    int physical = 0;
    for (uint64_t core : cores)
        physical += (core & mask) != 0;
    int usable = (std::max)(logical / 2, physical);
    return usable ? usable : 4;
}

// The worker threads InitTaskSystem(-1) starts for that answer: max(4, usable) - 1 (logged as
// "Spawning %d worker threads").
inline int WorkerThreads(int usable) {
    return (usable > 4 ? usable : 4) - 1;
}

} // namespace headless
