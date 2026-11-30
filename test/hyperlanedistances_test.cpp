// Unit tests for hyperlanedistances.h: the table kept up to date while a galaxy grows must equal the
// table computed from scratch (Dijkstra, shortest distance then fewest jumps) after every step, and
// every change that is not growth must ask for a full rebuild.
#include <cstdio>
#include <random>

#include "../src/galaxy/hyperlanedistances.h"

using namespace lanedist;

static int g_failures = 0;

static void Expect(const char* name, bool ok) {
    if (!ok) {
        ++g_failures;
        printf("FAIL %s\n", name);
    }
}

static void AddSystem(Graph& g, uint32_t index, uint32_t id) {
    if (g.Size() <= index) {
        g.ids.resize(index + 1, 0);
        g.lanes.resize(index + 1);
    }
    g.ids[index] = id;
}

static void Connect(Graph& g, uint32_t a, uint32_t b, int64_t length) {
    g.lanes[a].push_back({b, length});
    g.lanes[b].push_back({a, length});
}

static bool SameTables(const Table& a, const Table& b) {
    const Difference d = Diff(a, b);
    return a.n == b.n && !d.any;
}

static void Examples() {
    // A line 0 - 1 - 2, then 3 joins 2, then a shortcut 0 - 2.
    Graph g;
    for (uint32_t i = 0; i < 3; ++i)
        AddSystem(g, i, 0x1000000 + i);
    Connect(g, 0, 1, 10);
    Connect(g, 1, 2, 10);
    g.Finish();
    Table t = Reference(g);
    Expect("line distance", t.Distance(0, 2) == 20 && t.Jumps(0, 2) == 2);

    Graph h = g;
    AddSystem(h, 3, 0x2000003);
    Connect(h, 2, 3, 5);
    h.Finish();
    std::vector<Edge> added;
    const char* why = nullptr;
    Expect("a new system with a lane is growth", Compare(g, h, &added, &why) == Change::Grew && added.size() == 1);
    Update(t, h, added);
    Expect("leaf distances", t.Distance(0, 3) == 25 && t.Jumps(0, 3) == 3 && t.Distance(1, 3) == 15);
    Expect("leaf equals reference", SameTables(t, Reference(h)));

    Graph k = h;
    Connect(k, 0, 2, 20); // the same distance as 0-1-2, one jump fewer
    k.Finish();
    Expect("a shortcut is growth", Compare(h, k, &added, &why) == Change::Grew && added.size() == 1);
    Update(t, k, added);
    Expect("equal distance keeps the fewer jumps", t.Distance(0, 2) == 20 && t.Jumps(0, 2) == 1);
    Expect("shortcut equals reference", SameTables(t, Reference(k)));

    Expect("nothing changed", Compare(k, k, &added, &why) == Change::Same && added.empty());

    // A system without lanes: growth, and its pairs stay unknown.
    Graph m = k;
    AddSystem(m, 6, 0x1000006);
    m.Finish();
    Expect("a system without lanes is growth", Compare(k, m, &added, &why) == Change::Grew && added.empty());
    Update(t, m, added);
    Expect("its pairs are unknown", t.n == 7 && t.Distance(0, 6) == kUnknown && t.Jumps(0, 6) == kNoJumps);
    Expect("lane-less equals reference", SameTables(t, Reference(m)));

    // Changes a full rebuild must handle.
    Graph removed = m;
    removed.lanes[0].clear();
    removed.lanes[1].erase(removed.lanes[1].begin());
    removed.lanes[2].erase(
        std::remove_if(removed.lanes[2].begin(), removed.lanes[2].end(), [](const Lane& l) { return l.to == 0; }),
        removed.lanes[2].end());
    removed.Finish();
    Expect("removed lane", Compare(m, removed, &added, &why) == Change::Other);

    Graph longer = m;
    for (auto& l : longer.lanes[2])
        if (l.to == 3)
            l.length = 6;
    for (auto& l : longer.lanes[3])
        l.length = 6;
    longer.Finish();
    Expect("changed length", Compare(m, longer, &added, &why) == Change::Other);

    Graph replaced = m;
    replaced.ids[3] = 0x3000003;
    replaced.Finish();
    Expect("replaced system", Compare(m, replaced, &added, &why) == Change::Other);

    Graph gone = m;
    gone.ids[6] = 0;
    gone.Finish();
    Expect("removed system", Compare(m, gone, &added, &why) == Change::Other);

    Graph shrunk = k;
    shrunk.ids.pop_back();
    shrunk.lanes.pop_back();
    for (auto& l : shrunk.lanes)
        l.erase(std::remove_if(l.begin(), l.end(), [](const Lane& x) { return x.to == 3; }), l.end());
    shrunk.Finish();
    Expect("fewer systems", Compare(k, shrunk, &added, &why) == Change::Other);

    Graph oneWay = m;
    oneWay.lanes[1].push_back({6, 4});
    oneWay.Finish();
    Expect("one-way lane", !oneWay.symmetric && Compare(m, oneWay, &added, &why) == Change::Other);

    Graph incomplete = m;
    incomplete.complete = false;
    Expect("incomplete graph", Compare(m, incomplete, &added, &why) == Change::Other);
}

// Random galaxies on a grid with lengths from a small set, so that ties are common; grown one
// random step at a time, each step checked against the reference.
static void Random() {
    std::mt19937 rng(12345);
    int steps = 0, checked = 0, others = 0;
    for (int galaxy = 0; galaxy < 60; ++galaxy) {
        Graph g;
        const uint32_t start = 2 + rng() % 25;
        uint32_t nextId = 1;
        for (uint32_t i = 0; i < start; ++i)
            AddSystem(g, i, (nextId++ << 24) | i);
        const int lanes = rng() % (start * 2);
        for (int i = 0; i < lanes; ++i) {
            const uint32_t a = rng() % start, b = rng() % start;
            if (a != b)
                Connect(g, a, b, 100000 * (1 + rng() % 4));
        }
        g.Finish();
        Table t = Reference(g);
        for (int step = 0; step < 25; ++step) {
            Graph h = g;
            const int kind = rng() % 4;
            if (kind == 0 || h.Size() < 2) { // a new system with one lane (spawn_system)
                const uint32_t index = h.Size() + rng() % 3;
                AddSystem(h, index, (nextId++ << 24) | index);
                const uint32_t to = rng() % index;
                if (h.ids[to])
                    Connect(h, index, to, 100000 * (1 + rng() % 4));
            } else if (kind == 1) { // a lane between existing systems (add_hyperlane)
                const uint32_t a = rng() % h.Size(), b = rng() % h.Size();
                if (a != b && h.ids[a] && h.ids[b])
                    Connect(h, a, b, 100000 * (1 + rng() % 4));
            } else if (kind == 2) { // a new system without lanes, then lanes to it later
                AddSystem(h, h.Size(), (nextId++ << 24) | h.Size());
            } else { // several lanes at once, with exact ties
                for (int i = 0; i < 3; ++i) {
                    const uint32_t a = rng() % h.Size(), b = rng() % h.Size();
                    if (a != b && h.ids[a] && h.ids[b])
                        Connect(h, a, b, 100000 * (1 + rng() % 2));
                }
            }
            h.Finish();
            std::vector<Edge> added;
            const char* why = nullptr;
            const Change c = Compare(g, h, &added, &why);
            ++steps;
            if (c == Change::Other) {
                ++others;
                t = Reference(h);
            } else {
                Update(t, h, added);
                const Table want = Reference(h);
                const Difference d = Diff(t, want);
                ++checked;
                if (t.n != want.n || d.any) {
                    printf("galaxy %d step %d: %llu distances, %llu jumps differ (first %u-%u: %lld/%u vs %lld/%u)\n",
                           galaxy, step, (unsigned long long)d.distances, (unsigned long long)d.jumps, d.firstA,
                           d.firstB, (long long)t.Distance(d.firstA, d.firstB), t.Jumps(d.firstA, d.firstB),
                           (long long)want.Distance(d.firstA, d.firstB), want.Jumps(d.firstA, d.firstB));
                    Expect("random growth equals reference", false);
                    return;
                }
            }
            g = h;
        }
    }
    Expect("random steps were growth", others == 0 && checked == steps);
    printf("%d random steps checked\n", checked);
}

int main() {
    Examples();
    Random();
    if (g_failures) {
        printf("%d failures\n", g_failures);
        return 1;
    }
    puts("hyperlanedistances tests passed");
    return 0;
}
