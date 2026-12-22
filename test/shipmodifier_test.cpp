// Unit tests for shipmodifier.h: the SIMD searches return the same indices as the plain loops.
#include <windows.h>

#include <cstdio>
#include <random>
#include <vector>

#include "../src/performance/shipmodifier.h"

static int g_failures = 0;

static void Check(const std::vector<int32_t>& types, int32_t a, int32_t b, bool avx2) {
    const int n = static_cast<int>(types.size());
    const int32_t* p = types.empty() ? nullptr : types.data();
    shipmod::Found want = shipmod::FindScalar(p, n, a, b);
    shipmod::Found sse = shipmod::FindSse2(p, n, a, b);
    auto single = shipmod::FindSse2<false>(p, n, a, b);
    if (sse.first != want.first || sse.second != want.second || single.first != want.first || single.second != -1) {
        if (++g_failures <= 10)
            printf("FAIL sse2 n=%d a=%d b=%d: got %d,%d want %d,%d\n", n, a, b, sse.first, sse.second, want.first,
                   want.second);
    }
    if (avx2) {
        shipmod::Found av = shipmod::FindAvx2(p, n, a, b);
        single = shipmod::FindAvx2<false>(p, n, a, b);
        if (av.first != want.first || av.second != want.second || single.first != want.first || single.second != -1) {
            if (++g_failures <= 10)
                printf("FAIL avx2 n=%d a=%d b=%d: got %d,%d want %d,%d\n", n, a, b, av.first, av.second, want.first,
                       want.second);
        }
    }
}

int main() {
    const bool avx2 = IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) != 0;
    // The plain loop itself, by hand.
    std::vector<int32_t> t = {5, 7, 5, 9, 7};
    shipmod::Found f = shipmod::FindScalar(t.data(), 5, 7, 9);
    if (f.first != 1 || f.second != 3) {
        ++g_failures;
        printf("FAIL scalar: %d,%d\n", f.first, f.second);
    }
    f = shipmod::FindScalar(t.data(), 5, 1, 2);
    if (f.first != -1 || f.second != -1) {
        ++g_failures;
        printf("FAIL scalar miss: %d,%d\n", f.first, f.second);
    }
    // Every length 0..80 and position of each key, with duplicates: first index wins.
    for (int n = 0; n <= 80; ++n) {
        for (int pa = -1; pa < n; ++pa) {
            for (int pb = -1; pb < n; pb += (n > 20 ? 3 : 1)) {
                std::vector<int32_t> v(n);
                for (int i = 0; i < n; ++i)
                    v[i] = 1000 + i;
                if (pa >= 0)
                    v[pa] = 1;
                if (pb >= 0)
                    v[pb] = 2;
                if (pa >= 0 && pa + 1 < n)
                    v[n - 1] = 1; // a later duplicate
                Check(v, 1, 2, avx2);
                Check(v, 2, 1, avx2);
            }
        }
    }
    // Random lists with repeated types, as the game's are not guaranteed unique.
    std::mt19937 rng(12345);
    for (int round = 0; round < 200000; ++round) {
        int n = static_cast<int>(rng() % 330);
        std::vector<int32_t> v(n);
        for (auto& x : v)
            x = static_cast<int32_t>(rng() % 64);
        Check(v, static_cast<int32_t>(rng() % 80), static_cast<int32_t>(rng() % 80), avx2);
    }
    // Same type for both keys (the game never asks for it, but the result must still agree).
    Check({3, 4, 3}, 3, 3, avx2);
    // Clamping.
    struct {
        int64_t v;
        bool clamp;
        int64_t want;
    } clamps[] = {{-5, true, 0}, {-5, false, -5}, {100001, true, 100000}, {100000, true, 100000},
                  {123456789, false, 123456789}, {0, true, 0}, {42, true, 42}};
    for (auto& c : clamps) {
        if (shipmod::Clamped(c.v, c.clamp) != c.want) {
            ++g_failures;
            printf("FAIL clamp %lld %d\n", static_cast<long long>(c.v), c.clamp);
        }
    }
    printf("%s (avx2 %s)\n", g_failures ? "FAILED" : "all passed", avx2 ? "tested" : "not available");
    return g_failures ? 1 : 0;
}
