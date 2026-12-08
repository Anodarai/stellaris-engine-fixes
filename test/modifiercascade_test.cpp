// Unit tests for modifiercascade.h (order-independent set hashing of modifier entries and parents).
#include <cstdio>

#include "../src/gameplay/modifiercascade.h"

namespace {

int g_fail = 0;
void Check(bool ok, const char* what) {
    if (!ok) {
        printf("FAIL: %s\n", what);
        ++g_fail;
    }
}

} // namespace

int main() {
    using modifiercascade::Entry;
    using modifiercascade::HashContent;
    using modifiercascade::Parent;

    Entry e1[] = {{1000, 1}, {2000, 2}, {3000, 3}};
    Entry e2[] = {{3000, 3}, {1000, 1}, {2000, 2}};
    Entry eDiffVal[] = {{1001, 1}, {2000, 2}, {3000, 3}};
    Entry eDiffType[] = {{1000, 4}, {2000, 2}, {3000, 3}};

    Parent p1[] = {{100000, 0x111, 5}, {200000, 0x222, 6}};
    Parent p2[] = {{200000, 0x222, 6}, {100000, 0x111, 5}};
    Parent pDiffName[] = {{100000, 0x112, 5}, {200000, 0x222, 6}};

    uint64_t h1 = HashContent(e1, 3, p1, 2);
    uint64_t h2 = HashContent(e2, 3, p2, 2);
    Check(h1 == h2, "permuted entries and parents produce identical hash");
    Check(HashContent(eDiffVal, 3, p1, 2) != h1, "changed entry value changes hash");
    Check(HashContent(eDiffType, 3, p1, 2) != h1, "changed entry type changes hash");
    Check(HashContent(e1, 2, p1, 2) != h1, "changed entry count changes hash");
    Check(HashContent(e1, 3, pDiffName, 2) != h1, "changed parent name hash changes hash");
    Check(HashContent(e1, 3, p1, 1) != h1, "changed parent count changes hash");

    printf(g_fail ? "%d FAILURES\n" : "all modifiercascade tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
