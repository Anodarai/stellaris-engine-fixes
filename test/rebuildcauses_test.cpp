// [diagnostics] modifier_rebuild_causes: the per-thread root tables, the report window and ordering,
// and the text helpers (no game).
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include "../src/performance/rebuildcauses.h"

using namespace rebuildcauses;

static int g_failures = 0;
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                         \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

static void Keys() {
    for (uint32_t type : {0u, 1u, 31u, 63u, 0xFFFFu})
        for (uint32_t rva : {0u, 0x2CA189u, 0xFFFFFFFFu}) {
            const uint64_t k = RootKey(type, rva);
            CHECK(k != 0);
            CHECK(KeyType(k) == type);
            CHECK(KeyRva(k) == rva);
        }
    CHECK(RootKey(1, 2) != RootKey(2, 1));
}

static void Tables() {
    auto t = std::make_unique<Table<64>>();
    t->Add(RootKey(1, 0x100), 1, 10);
    t->Add(RootKey(1, 0x100), 1, 5);
    t->Add(RootKey(16, 0x200), 1, 0);
    t->Add(RootKey(1, 0x100), 0, 1); // the root's own node, marked after its children
    std::unordered_map<uint64_t, Total> m;
    Collect(*t, m);
    CHECK(m.size() == 2);
    CHECK(m[RootKey(1, 0x100)].count == 2 && m[RootKey(1, 0x100)].nodes == 16);
    CHECK(m[RootKey(16, 0x200)].count == 1 && m[RootKey(16, 0x200)].nodes == 0);

    // More keys than cells: the rest go to the lost counts, nothing is overwritten.
    auto small = std::make_unique<Table<8>>();
    for (uint32_t i = 0; i < 20; ++i)
        small->Add(RootKey(i, i), 1, 3);
    std::unordered_map<uint64_t, Total> s;
    Collect(*small, s);
    CHECK(s.size() == 8);
    CHECK(small->lostCount.load() == 12 && small->lostNodes.load() == 36);
    for (const auto& [k, x] : s)
        CHECK(x.count == 1 && x.nodes == 3);

    // Two tables (two threads) add up by key.
    auto u = std::make_unique<Table<64>>();
    u->Add(RootKey(1, 0x100), 3, 30);
    Collect(*u, m);
    CHECK(m[RootKey(1, 0x100)].count == 5 && m[RootKey(1, 0x100)].nodes == 46);
}

// One writer thread, one reader: the reader never sees a count above what was written, and the
// final read sees everything.
static void Concurrent() {
    auto t = std::make_unique<Table<1024>>();
    constexpr int kN = 200000;
    std::thread writer([&] {
        for (int i = 0; i < kN; ++i)
            t->Add(RootKey(static_cast<uint32_t>(i % 50), 0x1000), 1, 2);
    });
    for (int r = 0; r < 50; ++r) {
        std::unordered_map<uint64_t, Total> m;
        Collect(*t, m);
        uint64_t count = 0, nodes = 0;
        for (const auto& [k, x] : m) {
            count += x.count;
            nodes += x.nodes;
        }
        CHECK(count <= kN && nodes <= 2ull * kN);
    }
    writer.join();
    std::unordered_map<uint64_t, Total> m;
    Collect(*t, m);
    uint64_t count = 0;
    for (const auto& [k, x] : m)
        count += x.count;
    CHECK(m.size() == 50 && count == kN);
}

static void Windows() {
    std::unordered_map<std::string, Total> before, now;
    now["event a"] = {2, 100, 5.0};
    now["code +1"] = {1, 10, 1.0};
    auto w = Window(now, before);
    CHECK(w.size() == 2);
    now["event a"] = {3, 150, 8.0};
    w = Window(now, before);
    CHECK(w.size() == 1); // "code +1" had nothing new
    CHECK(w[0].first == "event a" && w[0].second.count == 1 && w[0].second.nodes == 50 && w[0].second.ms == 3.0);
    CHECK(before["event a"].count == 3);
}

static void Ordering() {
    std::vector<std::pair<std::string, Total>> rows = {
        {"b", {1, 50, 9.0}}, {"a", {5, 50, 1.0}}, {"c", {2, 10, 20.0}}, {"d", {9, 70, 0.5}}};
    auto byNodes = rows;
    Top(byNodes, By::Nodes, 3);
    CHECK(byNodes.size() == 3);
    CHECK(byNodes[0].first == "d" && byNodes[1].first == "a" && byNodes[2].first == "b"); // ties by key
    auto byMs = rows;
    Top(byMs, By::Ms, 10);
    CHECK(byMs.size() == 4 && byMs[0].first == "c" && byMs[3].first == "d");
    auto byCount = rows;
    Top(byCount, By::Count, 1);
    CHECK(byCount.size() == 1 && byCount[0].first == "d");
}

static void Text() {
    CHECK(Short(999) == "999");
    CHECK(Short(12345) == "12.3k");
    CHECK(Short(1234567) == "1.23M");
    CHECK(Short(45600000) == "45.6M");
    const uint32_t rvas[] = {0x2CA189, 0x7C1F20, 0x10};
    CHECK(Chain(rvas, 3) == "+2CA189<+7C1F20<+10");
    CHECK(Chain(rvas, 0).empty());
    char out[64];
    CHECK(CleanId("forceofwill.2006", 16, out, sizeof out) && std::string(out) == "forceofwill.2006");
    CHECK(!CleanId("bad id", 6, out, sizeof out));   // space
    CHECK(!CleanId("x\x01", 2, out, sizeof out));    // control byte
    CHECK(!CleanId("", 0, out, sizeof out));         // empty
    CHECK(!CleanId("abcdefgh", 8, out, 8));          // no room for the terminator
}

static void Names() {
    CHECK(std::string(TypeName(1, true)) == "Country");
    CHECK(std::string(TypeName(6, true)) == "GalacticObjectIdeology");
    CHECK(std::string(TypeName(31, true)) == "Army");
    CHECK(std::string(TypeName(32, true)) == "Ship");
    CHECK(std::string(TypeName(34, true)) == "WaystationNetworkCountry");
    CHECK(std::string(TypeName(35, true)) == "?");
    CHECK(std::string(TypeName(5, false)) == "GalacticObjectPsionicAura");
    CHECK(std::string(TypeName(6, false)) == "GalacticObjectPopJob");
    CHECK(std::string(TypeName(30, false)) == "Army");
    CHECK(std::string(TypeName(31, false)) == "Ship");
    CHECK(std::string(TypeName(34, false)) == "?");
}

int main() {
    Names();
    Keys();
    Tables();
    Concurrent();
    Windows();
    Ordering();
    Text();
    if (g_failures) {
        printf("rebuildcauses_test: %d failures\n", g_failures);
        return 1;
    }
    printf("rebuildcauses_test: passed\n");
    return 0;
}
