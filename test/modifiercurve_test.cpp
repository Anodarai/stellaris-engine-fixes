// Unit tests for modifiercurve.h: combining modifier sources by multiplying, scales, the order not
// mattering, saturation, and the key list's globs.
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../src/gameplay/modifiercurve.h"

namespace mc = modifiercurve;

static int g_failures = 0;

static void Expect(const char* what, int64_t got, int64_t want) {
    if (got != want) {
        ++g_failures;
        printf("FAIL %s: got %lld, want %lld\n", what, static_cast<long long>(got), static_cast<long long>(want));
    }
}

static void ExpectTrue(const char* what, bool ok) {
    if (!ok) {
        ++g_failures;
        printf("FAIL %s\n", what);
    }
}

static bool Match(const char* pattern, const char* text) { return mc::Glob(pattern, text, strlen(text)); }

int main() {
    const int64_t one = mc::kOne;

    // The goal's numbers: -50% sources halve what is left.
    int64_t t = 0;
    t = mc::Combine(t, -50000, one);
    Expect("-50%", t, -50000);
    t = mc::Combine(t, -50000, one);
    Expect("-50% twice", t, -75000);
    t = mc::Combine(t, -50000, one);
    Expect("-50% three times", t, -87500);
    for (int i = 0; i < 20; ++i)
        t = mc::Combine(t, -50000, one);
    Expect("many reductions never reach -100%", t, -one + 1);
    Expect("a tiny scaled factor keeps one step", mc::Combine(0, -50000, 100 * one), -one + 1);

    // Small reductions: ten -10% make 0.9^10 - 1, truncated each step.
    t = 0;
    for (int i = 0; i < 10; ++i)
        t = mc::Combine(t, -10000, one);
    ExpectTrue("ten -10% about -65%", t > -65200 && t < -65000);

    // Increases compound; mixed signs multiply.
    Expect("+20% twice", mc::Combine(mc::Combine(0, 20000, one), 20000, one), 44000);
    Expect("+20% then -50%", mc::Combine(20000, -50000, one), -40000);
    Expect("-50% then +20%", mc::Combine(-50000, 20000, one), -40000);

    // A source of -100% or below zeroes the total; the total stays there.
    Expect("-100%", mc::Combine(-30000, -100000, one), -one);
    Expect("-150% counts as -100%", mc::Combine(0, -150000, one), -one);
    Expect("after -100%", mc::Combine(-one, -50000, one), -one);
    Expect("below -100% total counts as -100%", mc::Combine(-200000, 20000, one), -one);

    // Scales: (1 + value)^scale.
    Expect("scale 2", mc::Combine(0, -50000, 2 * one), -75000);
    Expect("scale 3", mc::Combine(0, -10000, 3 * one), -27100); // 0.9^3 = 0.729
    Expect("scale 0", mc::Combine(-20000, -50000, 0), -20000);
    Expect("scale -1 takes a source back out", mc::Combine(-75000, -50000, -one), -50000);
    Expect("scale -1 can't undo -100%", mc::Combine(-one, -one, -one), -one);
    Expect("scale 0.5 of -50%", mc::Combine(0, -50000, one / 2), -25000); // 1 + 0.5 * -0.5
    Expect("scale 1.5 of -50%", mc::Combine(0, -50000, 3 * one / 2), -62500); // 0.5 * 0.75
    Expect("scale -0.5 of -50%", mc::Combine(0, -50000, -one / 2), 25000); // 1 + -0.5 * -0.5
    Expect("scale 1000 of -1% stays above -100%", mc::Combine(0, -1000, 1000 * one) > -one, 1);
    Expect("pop-count scale of +1%", mc::Combine(0, 1000, 50 * one), 64445); // 1.01^50 = 1.64463, truncated per squaring

    // The order sources come in doesn't change the result beyond truncation.
    const int64_t values[] = {-30000, -15000, 25000, -60000, -5000};
    int64_t forward = 0, backward = 0;
    for (int i = 0; i < 5; ++i)
        forward = mc::Combine(forward, values[i], one);
    for (int i = 4; i >= 0; --i)
        backward = mc::Combine(backward, values[i], one);
    ExpectTrue("order independent (within truncation)", forward - backward <= 2 && backward - forward <= 2);
    // A tree gives the flat product: a parent's total added as one source.
    int64_t parent = mc::Combine(mc::Combine(0, -30000, one), -15000, one);
    int64_t child = mc::Combine(mc::Combine(0, 25000, one), parent, one);
    int64_t flat = mc::Combine(mc::Combine(mc::Combine(0, 25000, one), -30000, one), -15000, one);
    ExpectTrue("tree equals flat (within truncation)", child - flat <= 2 && flat - child <= 2);

    // Saturation instead of wrapping.
    Expect("huge increases saturate", mc::Combine(INT64_MAX / 2, INT64_MAX / 2, one), INT64_MAX - one);
    Expect("Mul large", mc::Mul(4000000000ll, 250000), 10000000000ll);
    Expect("Mul huge saturates", mc::Mul(INT64_MAX, 200000), INT64_MAX);
    Expect("Mul of zero", mc::Mul(0, 12345), 0);
    Expect("Pow huge saturates", mc::Pow(10 * one, 100 * one), INT64_MAX);
    Expect("Pow tiny reaches zero", mc::Pow(one / 10, 100 * one), 0);
    Expect("Pow of zero, negative scale", mc::Pow(0, -2 * one), one);

    // Globs and the key list.
    ExpectTrue("suffix", Match("*_upkeep_mult", "ships_upkeep_mult"));
    ExpectTrue("not the suffix", !Match("*_upkeep_mult", "ships_upkeep_add"));
    ExpectTrue("infix", Match("*empire_size*_mult", "empire_size_pops_mult"));
    ExpectTrue("infix at start", Match("*empire_size*_mult", "species_empire_size_mult"));
    ExpectTrue("exact", Match("ships_upkeep_mult", "ships_upkeep_mult"));
    ExpectTrue("exact, longer text", !Match("ships_upkeep_mult", "ships_upkeep_mult2"));
    ExpectTrue("case", Match("Ships_Upkeep_Mult", "ships_upkeep_mult"));
    ExpectTrue("star alone", Match("*", "anything"));
    ExpectTrue("backtracking", Match("*a*b", "xaxbxab"));
    const auto keys = mc::ParseKeys(" *empire_size*_mult,*_upkeep_mult ; armies_upkeep_mult\t");
    Expect("three keys", static_cast<int64_t>(keys.size()), 3);
    const char* name = "planet_jobs_upkeep_mult";
    ExpectTrue("listed", mc::Listed(keys, name, strlen(name)));
    name = "planet_jobs_upkeep_add";
    ExpectTrue("not listed", !mc::Listed(keys, name, strlen(name)));
    ExpectTrue("hash stable", mc::KeysHash(keys) == mc::KeysHash(mc::ParseKeys("*EMPIRE_SIZE*_mult *_upkeep_mult armies_upkeep_mult")));
    ExpectTrue("hash differs", mc::KeysHash(keys) != mc::KeysHash(mc::ParseKeys("*_upkeep_mult")));

    // Eligibility guard: only percentage (ShowAsPercent) non-_add keys may multiply.
    ExpectTrue("percent mult eligible", mc::Eligible("mod_ships_upkeep_mult", 21, 1u));
    ExpectTrue("percent non-mult eligible", mc::Eligible("MOD_POP_HAPPINESS", 17, 1u | 2u));
    ExpectTrue("non-percent rejected", !mc::Eligible("MOD_PLANET_DEFENSE_ARMIES_ADD", 29, 0u));
    ExpectTrue("non-percent without _add rejected", !mc::Eligible("MOD_COUNTRY_LEADER_POOL_SIZE", 28, 2u));
    ExpectTrue("percent _add rejected (lower)", !mc::Eligible("mod_ship_shield_hardening_add", 29, 1u));
    ExpectTrue("percent _add rejected (upper)", !mc::Eligible("MOD_HABITABILITY_FLOOR_ADD", 26, 1u));
    ExpectTrue("short name eligible if percent", mc::Eligible("add", 3, 1u));

    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("modifiercurve_test: all passed\n");
    return 0;
}
