// Unit tests for gui_caches.h (Fresh, FindWay, UpkeepOnceState).
#include <cstdio>

#include "../src/performance/gui_caches.h"

namespace {

int g_fail = 0;
void Check(bool ok, const char* what) {
    if (!ok) {
        printf("FAIL: %s\n", what);
        ++g_fail;
    }
}

struct TestEntry {
    int key = 0;
    uint64_t built = 0;
};

} // namespace

int main() {
    // 1. Fresh(): generation, max age, input settle window
    {
        guicache::InputActions act{1, 0};
        Check(!guicache::Fresh(1, 0, 1, 500, 1000, act), "built==0 is stale");
        Check(guicache::Fresh(1, 100, 1, 500, 1000, act), "valid within age");
        Check(!guicache::Fresh(1, 100, 2, 500, 1000, act), "different generation is stale");
        Check(!guicache::Fresh(1, 100, 1, 1100, 1000, act), "expired age is stale");

        // Input at t=500 -> settled at t=600. Entry built at 400 stays valid during [500, 600), stale at >=600.
        act.changedMs = 500;
        Check(guicache::Fresh(1, 400, 1, 550, 1000, act), "entry stays valid before settle");
        Check(!guicache::Fresh(1, 400, 1, 600, 1000, act), "entry invalidated after settle");
        Check(guicache::Fresh(1, 600, 1, 650, 1000, act), "entry built at/after settle is valid");
    }

    // 2. FindWay(): 4-way lookup and oldest eviction
    {
        TestEntry table[16]{};
        TestEntry* spare = nullptr;
        uint64_t h = 0x0000000200000000ull; // slot 2..5
        Check(guicache::FindWay(table, h, [](const TestEntry& e) { return e.key == 1; }, &spare) == nullptr,
              "empty miss");
        for (int i = 0; i < 4; ++i) {
            table[2 + i] = {i + 1, static_cast<uint64_t>(100 + i * 10)};
        }
        auto* hit = guicache::FindWay(table, h, [](const TestEntry& e) { return e.key == 3; }, &spare);
        Check(hit == &table[4], "4-way hit");
        auto* miss = guicache::FindWay(table, h, [](const TestEntry& e) { return e.key == 99; }, &spare);
        Check(miss == nullptr && spare == &table[2], "evicts oldest");
    }

    // 3. UpkeepOnceState: caches category delta, verifies matches and mismatches
    {
        guicache::UpkeepOnceState o;
        o.active = true;
        int catA = 1, catB = 2;
        int64_t sum = 100;
        Check(!o.OnGlobal(&catA, &sum), "first catA computes");
        sum += 50; // simulated global + resource
        Check(o.OnResourceDone(&catA, sum), "catA recorded");
        Check(o.computed == 1 && o.count == 1, "catA count");

        int64_t sum2 = 200;
        Check(o.OnGlobal(&catA, &sum2), "second catA reuses");
        Check(sum2 == 250 && o.skipResource && o.kept == 1, "catA delta applied");
        o.skipResource = false;

        int64_t sumB = 10;
        Check(!o.OnGlobal(&catB, &sumB), "first catB computes");
        sumB += 25;
        Check(o.OnResourceDone(&catB, sumB), "catB recorded");

        // Verify mode
        o.verify = true;
        int64_t sumV = 300;
        Check(!o.OnGlobal(&catA, &sumV), "verify runs engine");
        Check(o.OnResourceDone(&catA, 350), "verify matches");
        Check(!o.OnGlobal(&catA, &sumV), "verify mismatch test");
        Check(!o.OnResourceDone(&catA, 999) && o.mismatches == 1, "verify detects mismatch");
    }

    printf(g_fail ? "%d FAILURES\n" : "all gui_caches tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
