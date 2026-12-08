// Unit tests for factionapproval.h: the faction approval arithmetic, by hand, including the game's
// large-value path, truncation toward zero, wrapping, the clamp and the multiplier's floor.
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../src/performance/factionapproval.h"

namespace fa = factionapproval;

static int g_failures = 0;

static void Expect(const char* what, int64_t got, int64_t want) {
    if (got != want) {
        ++g_failures;
        printf("FAIL %s: got %lld, want %lld\n", what, static_cast<long long>(got), static_cast<long long>(want));
    }
}

int main() {
    // The plain product, truncated toward zero.
    Expect("1.5 * 2", fa::Multiply(150000, 200000), 300000);
    Expect("-0.00007 * 0.01", fa::Multiply(-7, 1000), 0);
    Expect("-0.0015 * 0.01 rounds toward zero", fa::Multiply(-150, 1000), -1);
    Expect("largest small factor", fa::Multiply(0xB504F333, 0xB504F333),
           static_cast<int64_t>(0xB504F333) * 0xB504F333 / 100000);
    Expect("smallest small factor", fa::Multiply(-0xB504F333ll, 1000), -0xB504F333ll * 1000 / 100000);

    // The split product: the larger factor divided by 1.0 first.
    Expect("0xB504F334 * 0.01", fa::Multiply(0xB504F334, 1000), 0xB504F334 / 100);
    Expect("4e9 * 0.01", fa::Multiply(4000000000ll, 1000), 40000000);
    Expect("-4000000123 * 0.01", fa::Multiply(-4000000123ll, 1000), -40000001); // the larger factor is 1000
    Expect("1e10 * 1e10", fa::Multiply(10000000000ll, 10000000000ll), 1000000000000000ll);
    Expect("123456789012 * 1.5", fa::Multiply(123456789012ll, 150000), 185185183518ll);
    // Past 64 bits it wraps, as the game's registers do: 2 * INT64_MAX is -2.
    Expect("INT64_MAX * 2 wraps", fa::Multiply(INT64_MAX, 200000), -2);

    // A modifier's value: the first entry of the type, clamped for flagged types.
    const int32_t types[] = {5, 0x10d, 0x10e, 0x10d};
    uint8_t values[4 * 16];
    memset(values, 0xCC, sizeof values);
    const int64_t v[] = {1, 70000, -250000, 9};
    for (int i = 0; i < 4; ++i)
        memcpy(values + i * 16, &v[i], 8);
    Expect("first of type", fa::ModifierValue(types, 4, values, 0x10d, false), 70000);
    Expect("negative kept", fa::ModifierValue(types, 4, values, 0x10e, false), -250000);
    Expect("negative clamped", fa::ModifierValue(types, 4, values, 0x10e, true), 0);
    Expect("missing", fa::ModifierValue(types, 4, values, 0x10f, true), 0);
    Expect("past the count", fa::ModifierValue(types, 1, values, 0x10d, false), 0);
    Expect("empty", fa::ModifierValue(nullptr, 0, nullptr, 0x10d, false), 0);
    const int64_t over = 250000;
    memcpy(values + 16, &over, 8);
    Expect("above 1.0 clamped", fa::ModifierValue(types, 4, values, 0x10d, true), 100000);
    Expect("above 1.0 kept", fa::ModifierValue(types, 4, values, 0x10d, false), 250000);

    // The multiplier: 1 + sum, at least the floor and at least 0.
    Expect("plain", fa::Multiplier(50000, 0), 150000);
    Expect("below zero", fa::Multiplier(-200000, 0), 0);
    Expect("negative floor is 0", fa::Multiplier(-200000, -50000), 0);
    Expect("floor", fa::Multiplier(-90000, 30000), 30000);
    Expect("above floor", fa::Multiplier(0, 30000), 100000);
    Expect("sum wraps", fa::Multiplier(INT64_MAX, 0), 0); // INT64_MAX + 1.0 wraps below the floor

    // The whole effect: approval 10 (1,000,000) is 0.1, times 1.5.
    Expect("effect", fa::Effect(1000000, 150000), 15000);
    Expect("negative effect", fa::Effect(-1000000, 120000), -12000);
    Expect("large approval", fa::Effect(400000000000ll, 100000), 4000000000ll);

    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("factionapproval_test: all passed\n");
    return 0;
}
