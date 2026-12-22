// fast_modifier_clone: the saved source state, the unchanged test and the snapshot comparison, on
// synthetic modifiers laid out as 4.6's CPdxModifier.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>
#include "../src/performance/modifierclone.h"

using namespace modclone;

static int g_failures = 0;
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                         \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

// A modifier with its arrays in vectors; Bytes() lays it out as the game does.
struct Fake {
    uint64_t name = 0x1234;
    uint32_t level = 1, mask = 0xFFFFFFFF;
    uint8_t flag = 1;
    std::vector<int32_t> types;
    std::vector<uint8_t> entries;  // 16 bytes each
    std::vector<uint8_t> records;  // 32 bytes each
    alignas(16) uint8_t obj[0x100] = {};

    void AddEntry(int64_t value, int32_t type, int32_t word) {
        uint8_t e[16];
        memcpy(e, &value, 8);
        memcpy(e + 8, &type, 4);
        memcpy(e + 12, &word, 4);
        entries.insert(entries.end(), e, e + 16);
        types.push_back(type);
    }
    void AddRecord(uint64_t mod, int64_t mult, uint64_t nm, uint32_t cat, uint8_t fl, uint8_t padding) {
        uint8_t r[32];
        memset(r, padding, sizeof(r));
        memcpy(r, &mod, 8);
        memcpy(r + 8, &mult, 8);
        memcpy(r + 16, &nm, 8);
        memcpy(r + 24, &cat, 4);
        r[28] = fl;
        records.insert(records.end(), r, r + 32);
    }
    uint8_t* Bytes() {
        const Layout l;
        auto put = [&](uint32_t off, const void* v, size_t n) { memcpy(obj + off, v, n); };
        put(l.name, &name, 8);
        put(l.level, &level, 4);
        put(l.mask, &mask, 4);
        put(l.flag, &flag, 1);
        int32_t* t = types.data();
        int32_t tc = int32_t(types.size()), ec = int32_t(entries.size() / 16), rc = int32_t(records.size() / 32);
        uint8_t* e = entries.data();
        uint8_t* r = records.data();
        put(l.types, &t, 8);
        put(l.typeCount, &tc, 4);
        put(l.entries, &e, 8);
        put(l.entryCount, &ec, 4);
        put(l.records, &r, 8);
        put(l.recordCount, &rc, 4);
        return obj;
    }
};

static Fake Random(std::mt19937& rng, int n, int m) {
    Fake f;
    f.name = rng();
    f.level = rng() % 3;
    f.mask = rng();
    f.flag = uint8_t(rng() & 1);
    for (int i = 0; i < n; ++i)
        f.AddEntry(int64_t(rng()) << (rng() % 30), int32_t(rng() % 5000), int32_t(rng() % 3));
    for (int i = 0; i < m; ++i)
        f.AddRecord(0x10000 + rng() % 1000 * 0x100, int64_t(rng() % 200000), 0x20000 + rng() % 50 * 0x40,
                    rng() % 16, uint8_t(rng() & 1), uint8_t(rng()));
    return f;
}

int main() {
    const Layout l;
    std::mt19937 rng(4620);
    State s;
    for (int trial = 0; trial < 2000; ++trial) {
        const int n = trial % 7 == 0 ? 0 : int(rng() % 300), m = trial % 5 == 0 ? 0 : int(rng() % 12);
        Fake f = Random(rng, n, m);
        uint8_t* src = f.Bytes();
        CHECK(Save(s, src, l));
        CHECK(Unchanged(s, src, l));

        // A copy with the same content (other buffers, other record padding) compares equal.
        Fake g = f;
        for (size_t i = 0; i < g.records.size(); i += 32)
            memset(&g.records[i + 29], int(rng()), 3);
        CHECK(Compare(src, g.Bytes(), l) == kEqual);
        CHECK(Unchanged(s, g.Bytes(), l));
        CHECK(SameShape(ShapeOf(src, l), ShapeOf(g.Bytes(), l)));

        // Each change the copy would see makes the source changed and the copies differ.
        auto changed = [&](Fake h, Diff expect) {
            uint8_t* b = h.Bytes();
            CHECK(!Unchanged(s, b, l) || expect == kTypes || expect == kTypeCount);
            CHECK(Compare(src, b, l) == expect);
        };
        { Fake h = f; h.name ^= 8; changed(h, kHeader); }
        { Fake h = f; h.level += 1; changed(h, kHeader); }
        { Fake h = f; h.mask ^= 1; changed(h, kHeader); }
        { Fake h = f; h.flag ^= 1; changed(h, kHeader); }
        if (n) {
            { Fake h = f; h.entries[16 * (rng() % n) + rng() % 8] ^= 1; changed(h, kEntries); }      // value
            { Fake h = f; h.entries[16 * (rng() % n) + 8 + rng() % 4] ^= 2; changed(h, kEntries); }  // type
            { Fake h = f; h.entries[16 * (rng() % n) + 12 + rng() % 4] ^= 4; changed(h, kEntries); } // 4th word
            // The copy's types come from the entries; a source whose own types list differs copies alike.
            { Fake h = f; h.types[rng() % n] ^= 1; uint8_t* b = h.Bytes(); CHECK(Unchanged(s, b, l)); CHECK(Compare(src, b, l) == kTypes); }
            { Fake h = f; h.entries.resize(h.entries.size() - 16); h.types.pop_back(); changed(h, kTypeCount); CHECK(!Unchanged(s, h.Bytes(), l)); }
        }
        { Fake h = f; h.AddEntry(5, 7, 0); changed(h, kTypeCount); CHECK(!Unchanged(s, h.Bytes(), l)); }
        if (m) {
            const size_t r = 32 * (rng() % m);
            { Fake h = f; h.records[r + rng() % 8] ^= 1; changed(h, kRecords); }      // modifier
            { Fake h = f; h.records[r + 8 + rng() % 8] ^= 1; changed(h, kRecords); }  // multiplier
            { Fake h = f; h.records[r + 16 + rng() % 8] ^= 1; changed(h, kRecords); } // name
            { Fake h = f; h.records[r + 24 + rng() % 4] ^= 1; changed(h, kRecords); } // category
            { Fake h = f; h.records[r + 28] ^= 1; changed(h, kRecords); }             // flag
            { Fake h = f; h.records.resize(h.records.size() - 32); changed(h, kRecordCount); }
        }
        { Fake h = f; h.AddRecord(1, 2, 3, 4, 0, 0); changed(h, kRecordCount); }
    }

    // Odd counts are never saved, and the saved buffers grow and are reused.
    Fake bad;
    uint8_t* b = bad.Bytes();
    int32_t neg = -1;
    memcpy(b + l.entryCount, &neg, 4);
    CHECK(!Save(s, b, l));

    // Slots spread neighbouring allocations.
    std::vector<int> hits(kSlots);
    for (uintptr_t a = 0x10000000; a < 0x10000000 + 0x100 * 4096; a += 0x100)
        ++hits[SlotOf(reinterpret_cast<void*>(a))];
    int empty = 0;
    for (int h : hits)
        empty += h == 0;
    CHECK(empty == 0);

    if (g_failures) {
        printf("modifierclone_test: %d failures\n", g_failures);
        return 1;
    }
    puts("modifierclone_test: passed");
    return 0;
}
