#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
#include "../src/performance/combatwork.h"

using namespace combatwork;

static void TestRows() {
    Row ships[10]{}, targets[10]{};
    Rows rows{ships, targets, 10};
    for (int i = 0; i < 10; ++i) {
        memset(ships[i].bytes + 56, 0xff, 4);
        ships[i].bytes[8] = ships[i].bytes[46] = ships[i].bytes[60] = uint8_t(i);
        targets[i].bytes[56] = 0x5f;
        targets[i].bytes[57] = 2;
        targets[i].bytes[62] = uint8_t(i);
    }
    assert(rows.Skip(607) == 9 && rows.Skip(571) == 0);
    targets[3].bytes[60] = 1;
    assert(rows.Skip(607) == 0);
    targets[3].bytes[60] = 0;
    ships[7].bytes[59] = 0;
    assert(rows.Skip(607) == 6);
    // Distinct contents for every field in the source row. Padding and vtables differ.
    for (int i = 0; i < 64; ++i) {
        ships[6].bytes[i] = uint8_t(i + 1);
        targets[6].bytes[i] = uint8_t(i + 2);
    }
    assert(rows.Finish<true>(6) == 0);
    assert(rows.Finish<false>(6) == -1 && rows.Finish<true>(6) == -1);
    for (int i = 0; i < 6; ++i) {
        assert(ships[i].bytes[8] == i && ships[i].bytes[46] == i && ships[i].bytes[60] == i);
        assert(targets[i].bytes[62] == i);
        for (int j = 0; j < 62; ++j) {
            assert(targets[i].bytes[j] == j + 2);
            if (j < 8 || (j >= 16 && j < 46) || (j >= 48 && j < 60))
                assert(ships[i].bytes[j] == j + 1);
        }
    }
    assert(ships[7].bytes[0] == 0 && targets[7].bytes[0] == 0);
    targets[5].bytes[61] ^= 1;
    assert(rows.Finish<true>(6) == 5);
    ships[1].bytes[59] ^= 1;
    assert(rows.Finish<true>(6) == 1);
}

static void TestControllers() {
    int objects[12]{};
    Controllers cache;
    for (int i = 1; i < 12; ++i)
        cache.Add(objects, objects + i, uint16_t(i * 256));
    for (int i = 1; i <= 8; ++i) {
        assert(cache.Find(objects, objects + i)->flags == i * 256);
        assert(!cache.Find(objects + i, objects));
    }
    assert(!cache.Find(objects, objects + 9));
    Controllers fresh;
    assert(!fresh.Find(objects, objects + 1));
}

static void TestBypasses() {
    std::mt19937 gen(37);
    for (int size : {0, 7, 31, 32, 63, 64, 512, 967, 4096}) {
        std::vector<uint32_t> ids;
        for (int i = 0; i < size; ++i)
            ids.push_back(gen() % 6000);
        if (size >= 32) {
            ids[0] = 0;
            ids[1] = 4095;
            ids[2] = 0x01000001;
            ids[3] = 0xffffffff;
        }
        std::sort(ids.begin(), ids.end());
        Bypasses index;
        bool value = false;
        int checked = 0;
        for (int pass = 0; pass < 2; ++pass)
            for (uint32_t id = 0; id < 4096; ++id)
                if (index.Lookup(ids.data(), size, id, value)) {
                    assert(value == std::binary_search(ids.begin(), ids.end(), id));
                    ++checked;
                }
        assert(size < 32 ? checked == 0 : checked >= 4096);
        for (uint32_t id : {4096u, 0x1000001u, UINT32_MAX})
            assert(!index.Lookup(ids.data(), size, id, value));
    }
    uint32_t first[64]{}, second[64]{};
    first[63] = 0x01000001;
    Bypasses index;
    bool got = true;
    for (int i = 0; i < 50; ++i)
        index.Lookup(first, 64, 1, got);
    assert(index.valid && !got); // do not alias a reused slot
    assert(!index.Lookup(second, 64, 0, got));
    second[0] = 1;
    for (int i = 0; i < 50; ++i)
        assert(!index.Lookup(second, 64, 0, got)); // unsorted
    assert(!index.Lookup(first, 64, 0, got));
    assert(!index.Lookup(first, 63, 0, got));
    assert(!index.Lookup(nullptr, 64, 0, got));
}

int main() {
    TestRows();
    TestControllers();
    TestBypasses();
    puts("combatwork_test: passed");
}
