// fast_design_values: the design key, the memo and the verify fingerprint, on synthetic designs laid
// out as 4.6's ship designs and design values.
#include <cstdio>
#include <cstring>
#include <vector>
#include "../src/performance/designvalues.h"

using namespace designvals;

static int g_failures = 0;
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                         \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

template <class T>
static void Put(uint8_t* p, uint32_t off, T v) {
    memcpy(p + off, &v, sizeof(T));
}

// A section with its component entries (32 bytes each, template pointer at +0x10).
struct FakeSection {
    alignas(16) uint8_t obj[0x60] = {};
    std::vector<uint8_t> comps;
    void Set(uintptr_t tmpl, const std::vector<uintptr_t>& templates, const Layout& l) {
        comps.assign(templates.size() * l.componentSize + 1, 0);
        for (size_t i = 0; i < templates.size(); ++i)
            Put(comps.data(), static_cast<uint32_t>(i * l.componentSize + l.componentTemplate), templates[i]);
        Put(obj, l.sectionTemplate, tmpl);
        Put(obj, l.components, comps.data());
        Put(obj, l.componentCount, static_cast<int32_t>(templates.size()));
    }
};

// A design with growth stage records (0x110 bytes each).
struct FakeDesign {
    std::vector<uint8_t> stages;
    std::vector<FakeSection> sections; // shared by every stage here
    std::vector<uintptr_t> sectionList, extras;
    alignas(16) uint8_t obj[0x140] = {};

    void Build(int stageCount, uintptr_t hull, const Layout& l) {
        sectionList.clear();
        for (auto& s : sections)
            sectionList.push_back(reinterpret_cast<uintptr_t>(s.obj));
        stages.assign(static_cast<size_t>(stageCount) * l.stageSize, 0);
        for (int i = 0; i < stageCount; ++i) {
            uint8_t* rec = stages.data() + static_cast<size_t>(i) * l.stageSize;
            Put(rec, l.hull, hull + i);
            Put(rec, l.sections, sectionList.data());
            Put(rec, l.sectionCount, static_cast<int32_t>(sectionList.size()));
            Put(rec, l.extras, extras.data());
            Put(rec, l.extraCount, static_cast<int32_t>(extras.size()));
        }
        Put(obj, l.stages, stages.data());
        Put(obj, l.stageCount, stageCount);
    }
};

static std::vector<uintptr_t> KeyOf(FakeDesign& a, FakeDesign& b, int stage, const Layout& l) {
    std::vector<uintptr_t> key(1024);
    const int n = BuildKey(key.data(), static_cast<int>(key.size()), a.obj, b.obj, stage, l);
    if (n < 0)
        return {};
    key.resize(n);
    return key;
}

static void TestKey() {
    const Layout l;
    FakeDesign d;
    d.sections.resize(2);
    d.sections[0].Set(0x1000, {0x2000, 0x2001, 0x2002}, l);
    d.sections[1].Set(0x1001, {0x2003}, l);
    d.extras = {0x3000, 0x3001};
    d.Build(3, 0x4000, l);

    const auto base = KeyOf(d, d, 1, l);
    CHECK(!base.empty());
    CHECK(base == KeyOf(d, d, 1, l)); // same inputs, same key

    // The stage picks the record; out of range means the first one.
    CHECK(KeyOf(d, d, 0, l) != base);
    CHECK(KeyOf(d, d, -1, l) != KeyOf(d, d, 0, l)); // stage value itself is in the key
    {
        auto k = KeyOf(d, d, 7, l), first = KeyOf(d, d, 0, l);
        CHECK(!k.empty() && k.size() == first.size());
        CHECK(std::vector<uintptr_t>(k.begin() + 3, k.end()) == std::vector<uintptr_t>(first.begin() + 3, first.end()));
    }

    // Every input the game reads changes the key.
    d.sections[0].Set(0x1000, {0x2000, 0x2009, 0x2002}, l); // a component swapped
    CHECK(KeyOf(d, d, 1, l) != base);
    d.sections[0].Set(0x1000, {0x2000, 0x2001, 0x2002}, l);
    CHECK(KeyOf(d, d, 1, l) == base);
    d.sections[1].Set(0x1005, {0x2003}, l); // a section template
    CHECK(KeyOf(d, d, 1, l) != base);
    d.sections[1].Set(0x1001, {0x2003, 0x2004}, l); // a component added
    CHECK(KeyOf(d, d, 1, l) != base);
    d.sections[1].Set(0x1001, {0x2003}, l);
    CHECK(KeyOf(d, d, 1, l) == base);
    d.extras[1] = 0x3005; // an extra component
    d.Build(3, 0x4000, l);
    CHECK(KeyOf(d, d, 1, l) != base);
    d.extras[1] = 0x3001;
    d.Build(3, 0x4100, l); // the hull
    CHECK(KeyOf(d, d, 1, l) != base);
    d.Build(3, 0x4000, l);
    // Rebuilt in new buffers: the record address is part of the key, so equal contents elsewhere
    // still count as different (a conservative miss, never a wrong hit).
    const auto rebuilt = KeyOf(d, d, 1, l);
    CHECK(!rebuilt.empty());

    // The second getter's design is keyed too.
    FakeDesign other;
    other.sections.resize(1);
    other.sections[0].Set(0x1000, {0x2000}, l);
    other.Build(1, 0x5000, l);
    CHECK(KeyOf(d, other, 1, l) != KeyOf(d, d, 1, l));

    // Absurd counts are not keyed; a full buffer is not keyed.
    Put(d.sections[0].obj, l.componentCount, int32_t{-1});
    CHECK(KeyOf(d, d, 1, l).empty());
    d.sections[0].Set(0x1000, {0x2000, 0x2001, 0x2002}, l);
    uintptr_t tiny[8];
    CHECK(BuildKey(tiny, 8, d.obj, d.obj, 1, l) == -1);
}

static void TestMemo() {
    Memo m;
    const uintptr_t key[] = {1, 2, 3, 4};
    const uintptr_t other[] = {1, 2, 3, 5};
    CHECK(!m.Matches(0x1000, 7, 100, key, 4));
    m.Store(0x1000, 7, 100, key, 4);
    CHECK(m.Matches(0x1000, 7, 100, key, 4));
    CHECK(!m.Matches(0x1000, 8, 100, key, 4));   // another ship at that address
    CHECK(!m.Matches(0x1000, 7, 101, key, 4));   // the values were stamped again by someone else
    CHECK(!m.Matches(0x1000, 7, 100, other, 4)); // another design
    CHECK(!m.Matches(0x1000, 7, 100, key, 3));   // shorter key
    m.SetStamp(0x1000, 120);
    CHECK(m.Matches(0x1000, 7, 120, key, 4));
    m.Forget(0x1000);
    CHECK(!m.Matches(0x1000, 7, 120, key, 4));
    for (uintptr_t i = 0; i < 100000; ++i)
        m.Store(0x10000 + i * 0x530, static_cast<uint32_t>(i), 1, key, 4);
    CHECK(m.Size() <= 64 * 8192);
    m.Clear();
    CHECK(m.Size() == 0);
}

static void TestFingerprint() {
    const Layout l;
    const ValueLayout v;
    alignas(16) static uint8_t values[0x510];
    alignas(16) static uint8_t mod[0x100];
    std::vector<uint8_t> contribs(0x48 * 2, 0), entries(16 * 3, 0), weapons(8 * 2, 0);
    memset(values, 0, sizeof(values));
    // One stat with two contributions, one with a long (heap) name.
    uint8_t* stat = values + 4 * v.statSize;
    Put<int64_t>(stat, 0, 12345);
    Put(stat + v.contributions, v.arrayData, contribs.data());
    Put<int32_t>(stat + v.contributions, v.arraySize, 2);
    static char longName[] = "a section name longer than sixteen";
    Put<int64_t>(contribs.data(), 0, 500);
    memcpy(contribs.data() + 0x20, "short", 5);
    Put<uint64_t>(contribs.data(), 0x30, 5);
    Put<uint64_t>(contribs.data(), 0x38, 0xF);
    Put<int64_t>(contribs.data() + 0x48, 0, 700);
    Put<const char*>(contribs.data() + 0x48, 0x20, longName);
    Put<uint64_t>(contribs.data() + 0x48, 0x30, sizeof(longName) - 1);
    Put<uint64_t>(contribs.data() + 0x48, 0x38, 0x40);
    Put<int64_t>(values, v.averages + 8, 99);
    Put(values + v.modifier, v.modEntries, entries.data());
    Put<int32_t>(values + v.modifier, v.modEntryCount, 3);
    Put(values + v.arrays, v.arrayData, weapons.data());
    Put<int32_t>(values + v.arrays, v.arraySize, 2);
    Put<uint64_t>(values, v.behavior, 0xBEEF);
    values[v.flags + 2] = 1;
    alignas(16) uint8_t design[0x140] = {};
    Put<uint64_t>(design, l.best, 0xC0FFEE);

    std::vector<uint64_t> a, b;
    Fingerprint(a, values, design, l, v);
    Fingerprint(b, values, design, l, v);
    CHECK(a == b);

    // A moved buffer with the same contents is the same.
    std::vector<uint8_t> moved = contribs;
    Put(stat + v.contributions, v.arrayData, moved.data());
    Fingerprint(b, values, design, l, v);
    CHECK(a == b);

    // Any value a reader sees differs.
    auto differs = [&](auto change, auto undo) {
        change();
        Fingerprint(b, values, design, l, v);
        undo();
        return a != b;
    };
    CHECK(differs([&] { longName[3] = 'X'; }, [&] { longName[3] = 'e'; }));
    CHECK(differs([&] { moved[0x48] = 1; }, [&] { moved[0x48] = 700 & 0xFF; }));
    CHECK(differs([&] { Put<int64_t>(stat, 0, 1); }, [&] { Put<int64_t>(stat, 0, 12345); }));
    CHECK(differs([&] { entries[40] = 9; }, [&] { entries[40] = 0; }));
    CHECK(differs([&] { weapons[9] = 3; }, [&] { weapons[9] = 0; }));
    CHECK(differs([&] { values[v.flags + 4] = 1; }, [&] { values[v.flags + 4] = 0; }));
    CHECK(differs([&] { Put<uint64_t>(values, v.behavior, 1); }, [&] { Put<uint64_t>(values, v.behavior, 0xBEEF); }));
    CHECK(differs([&] { Put<uint64_t>(design, l.best, 1); }, [&] { Put<uint64_t>(design, l.best, 0xC0FFEE); }));
    CHECK(differs([&] { Put<int64_t>(values, v.averages + 8, 98); }, [&] { Put<int64_t>(values, v.averages + 8, 99); }));
    Fingerprint(b, values, design, l, v);
    CHECK(a == b);
    (void)mod;
}

int main() {
    TestKey();
    TestMemo();
    TestFingerprint();
    if (g_failures) {
        printf("designvalues_test: %d failures\n", g_failures);
        return 1;
    }
    printf("designvalues_test: all passed\n");
    return 0;
}
