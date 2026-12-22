#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
#include "../src/performance/modifiermerge.h"

using namespace modifiermerge;

int main() {
    std::mt19937 rng(1037);
    int keys[260];
    Entry entries[260];
    const uint32_t used = 0x20000001, unused = 1;
    for (int n = 0; n <= 256; ++n) {
        for (int trial = 0; trial < 80; ++trial) {
            for (int j = 0; j <= n; ++j) {
                keys[j] = int(rng() % 110);
                entries[j] = {INT64_MAX - int(rng() % 8), keys[j], 123};
            }
            Entry src{trial % 2 ? INT64_MIN : 32, trial % 3 ? int(rng() % 110) : -1, 21};
            const int i = int(std::find(keys, keys + n, src.type) - keys);
            Array a{keys, entries, n, 260, 260};
            Change c;
            assert(Plan(a, src, &used, c));
            assert(c.index == i && c.append == (i == n));
            const uint64_t expected = uint64_t(src.value) + (i == n ? 0 : uint64_t(entries[i].value));
            assert(uint64_t(c.entry.value) == expected && c.entry.type == src.type);
            int types = n, values = n;
            Apply(a, types, values, c);
            a.count = types;
            assert(types == n + (i == n) && types == values && keys[i] == src.type);
            assert(entries[i].pad == (i == n ? 0 : 123));
            assert(Matches(a, values, types, c));
            entries[i].value ^= 1;
            assert(!Matches(a, values, types, c));
        }
    }
    Change c;
    keys[0] = 4;
    entries[0] = {INT64_MIN, 4, 9};
    Entry src{-1, 4, 0};
    assert(Plan({keys, entries, 1, 1, 1}, src, &unused, c) && c.entry.value == INT64_MAX);
    keys[0] = 7;
    assert(!Plan({keys, entries, 1, 1, 2}, src, &used, c));
    assert(!Plan({keys, entries, 1, 2, 1}, src, &used, c));
    assert(!Plan({keys, entries, 1, 2, 2}, src, &unused, c));
    assert(!Plan({nullptr, nullptr, 0, 0, 0}, src, &used, c));
    assert(!Plan({keys, entries, -1, 2, 2}, src, &used, c));
    keys[0] = 4;
    entries[0].type = 5;
    assert(!Plan({keys, entries, 1, 2, 2}, src, &used, c));
    puts("modifiermerge_test: passed");
}
