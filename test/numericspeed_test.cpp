#include <cassert>
#include <cstdio>
#include <vector>
#include "../src/numeric/fleets/shipstats.h"

namespace {
using numeric::Integer;
unsigned checks, failures, mappings;
void Record(bool match) {
    ++checks;
    if (!match)
        ++failures;
}

void TestDivision(bool fast, bool verify, bool narrow = false) {
    numeric::smallIntegers.enabled = narrow;
    numeric::integerDivision.enabled = fast;
    numeric::integerDivision.verify = verify ? Record : nullptr;
    checks = failures = 0;
    unsigned expected = 0;
    for (int64_t d : {1LL, 2LL, 10LL, 128LL, 256LL, 348LL, 100000LL, 2147483648LL, 4294967294LL,
                      4294967295LL, 4294967296LL, 4294967297LL}) {
        for (int bits : {0, 1, 31, 32, 63, 64, 127, 128, 255, 256, 257, 511, 1024}) {
            Integer x(1);
            for (int i = 0; i < bits; ++i)
                x = x * Integer(2);
            for (int sign : {-1, 1})
                for (int ds : {-1, 1})
                    for (int delta : {-1, 0, 1})
                        for (int64_t rem : {int64_t(0), d - 1}) {
                            const Integer q = x + Integer(delta);
                            const Integer value = (q * Integer(d) + Integer(rem)) * Integer(sign);
                            const Integer div(d * ds);
                            const Integer eq = q * Integer(sign * ds), er(rem * sign);
                            Integer a(value), b(div);
                            Integer::DivMod(a, b, a, b);
                            assert(a == eq && b == er);
                            a = value;
                            b = div;
                            Integer::DivMod(a, b, b, a);
                            assert(a == er && b == eq);
                            const Integer floor = q * Integer(sign) - Integer(sign < 0 && rem != 0);
                            assert(value.FloorDivide(Integer(d)) == floor);
                            if (fast && verify && d <= UINT32_MAX && !narrow)
                                expected += 3;
                        }
        }
    }
    Integer q(19), r(23);
    try {
        Integer::DivMod(Integer(1), Integer(), q, r);
        assert(false);
    } catch (const std::domain_error&) {
        assert(q == Integer(19) && r == Integer(23));
    }
    assert((narrow || checks == expected) && !failures);
    numeric::smallIntegers.enabled = true;
}

// Every operation with the int64 path on agrees with the wide arithmetic, from either
// representation, at the int64 limits and across them.
struct Op {
    Integer sum, difference, product, quotient, remainder, floor, abs, negated;
    int compare;
    size_t bits;
    int64_t clamp;
    bool zero, negative, positive, divided;
};
Op Apply(const Integer& a, const Integer& b) {
    Op o{a + b, a - b, a * b, {}, {}, {}, a.Abs(), -a, a.Compare(b), a.Bits(), a.Clamp(),
         a.Zero(), a.Negative(), a.Positive(), !b.Zero()};
    if (o.divided) {
        Integer::DivMod(a, b, o.quotient, o.remainder);
        o.floor = a.FloorDivide(b.Abs());
    }
    return o;
}
bool Same(const Op& x, const Op& y) {
    return x.sum == y.sum && x.difference == y.difference && x.product == y.product && x.quotient == y.quotient &&
           x.remainder == y.remainder && x.floor == y.floor && x.abs == y.abs && x.negated == y.negated &&
           x.compare == y.compare && x.bits == y.bits && x.clamp == y.clamp && x.zero == y.zero &&
           x.negative == y.negative && x.positive == y.positive && x.sum.Clamp() == y.sum.Clamp() &&
           x.product.Clamp() == y.product.Clamp() && x.quotient.Clamp() == y.quotient.Clamp();
}
void TestSmallIntegers(bool verify) {
    auto& path = numeric::smallIntegers;
    numeric::integerDivision.enabled = true;
    numeric::integerDivision.verify = nullptr;
    std::vector<int64_t> values{0,          1,         -1,         2,          -2,         3,
                                100000,     -100000,   127,        128,        INT32_MAX,  INT32_MIN,
                                UINT32_MAX, -int64_t(UINT32_MAX), int64_t(1) << 32, -(int64_t(1) << 32),
                                INT64_MAX,  INT64_MIN, INT64_MAX - 1, INT64_MIN + 1, INT64_MAX / 2,
                                INT64_MIN / 2, 3037000499LL, 3037000500LL, -3037000500LL};
    uint64_t state = 0x9E3779B97F4A7C15ull;
    for (int i = 0; i < 200; ++i) {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        const int shift = int(state % 64);
        values.push_back(static_cast<int64_t>(state) >> shift);
    }
    unsigned compared = 0;
    for (int wideA = 0; wideA < 3; ++wideA)
        for (int64_t x : values)
            for (int64_t y : values) {
                // 0: an int64 value; 1: the same value reached through a wide intermediate;
                // 2: a value beyond int64 (scaled by 2^40).
                auto make = [&](int64_t v, int kind) {
                    if (kind == 0)
                        return Integer(v);
                    Integer big = Integer(v) * Integer(int64_t(1) << 40);
                    return kind == 1 ? big / Integer(int64_t(1) << 40) : big + Integer(1);
                };
                path.enabled = false;
                path.verify = nullptr;
                const Op reference = Apply(make(x, wideA), make(y, 0));
                path.enabled = true;
                path.verify = verify ? Record : nullptr;
                checks = failures = 0;
                const Op fast = Apply(make(x, wideA), make(y, 0));
                assert(!failures && (!verify || wideA == 2 || checks > 0));
                assert(Same(fast, reference));
                // Mixed representations: wide operands from the old path, small ones from the new.
                path.verify = nullptr;
                path.enabled = false;
                const Integer oldA = make(x, wideA);
                path.enabled = true;
                assert(Same(Apply(oldA, make(y, 0)), reference));
                ++compared;
            }
    path.enabled = true;
    path.verify = nullptr;
    // A mismatch report switches the path off; existing small values keep working.
    const Integer kept(INT64_MAX);
    path.verify = Record;
    path.Compared(false);
    assert(!path.Active() && kept + Integer(1) == Integer(INT64_MAX) + Integer(1) &&
           (kept + Integer(1)).Clamp() == INT64_MAX && kept * Integer(2) / Integer(2) == kept);
    path.enabled = true;
    path.verify = nullptr;
    std::printf("numeric speed: %u small-integer operand pairs agree with the wide arithmetic (verify=%d)\n",
                compared, int(verify));
}

int mappedId;
int64_t* change = nullptr;
int __fastcall Special(uint8_t*, int) {
    ++mappings;
    if (change)
        *change = 7; // force a disagreement after the reference read
    return mappedId;
}
template <class T> void Put(uint8_t* p, size_t offset, T value) {
    memcpy(p + offset, &value, sizeof(value));
}

void TestModifiers(bool fast, bool verify, bool avx2) {
    shipstats::numericModifiers.enabled = fast;
    shipstats::numericModifiers.verify = verify ? Record : nullptr;
    shipstats::useAvx2 = avx2;
    checks = failures = mappings = 0;
    uint8_t defs[4 * 0xb0]{}, *table = defs, mods[0x50]{};
    shipstats::Locations loc;
    loc.special = Special;
    loc.modifierTypes = &table;
    int32_t ids[19]{};
    int64_t entries[38]{};
    Put(mods, 0x10, ids);
    Put(mods, 0x38, entries);
    ids[3] = ids[8] = 1;
    ids[16] = 2;
    entries[6] = entries[32] = INT64_MAX;
    entries[16] = -1;
    mappedId = 2;
    for (int n = 0; n <= 19; ++n) {
        Put(mods, 0x1c, n);
        Integer first(n > 3 ? INT64_MAX : 0), second(n > 16 ? INT64_MAX : 0);
        assert(shipstats::Modifier(loc, mods, 1) == first);
        assert(shipstats::Combined(loc, nullptr, mods, 1) == first + second);
        assert(shipstats::Combined(loc, nullptr, mods, 3) == second);
    }
    mappedId = 1;
    assert(shipstats::Combined(loc, nullptr, mods, 1) == Integer(INT64_MAX) * Integer(2));
    Put(defs, 0xb0 + 0xa8, uint32_t(32));
    assert(shipstats::Combined(loc, nullptr, mods, 1) == Integer(200000));
    entries[6] = INT64_MIN;
    mappedId = 2;
    assert(shipstats::Combined(loc, nullptr, mods, 1) == Integer(INT64_MAX));
    assert(mappings == 43 && checks == (fast && verify ? 63u : 0u) && !failures);
    if (fast && verify) {
        change = entries + 6;
        assert(shipstats::Combined(loc, nullptr, mods, 1) == Integer(INT64_MAX));
        change = nullptr;
        assert(failures == 1 && !shipstats::numericModifiers.Active() && numeric::integerDivision.Active());
        assert(shipstats::Modifier(loc, mods, 1) == Integer(7) && checks == 64);
    }
    Put(mods, 0x1c, -1);
    try {
        shipstats::Modifier(loc, mods, 1);
        assert(false);
    } catch (const std::runtime_error&) {
    }
}
} // namespace

int main() {
    TestSmallIntegers(false);
    TestSmallIntegers(true);
    TestDivision(false, false);
    TestDivision(true, false);
    TestDivision(true, true, true);
    TestDivision(true, true);
    for (bool avx2 : {false, true}) {
        if (avx2 && !IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE))
            continue;
        TestModifiers(false, false, avx2);
        TestModifiers(true, false, avx2);
        TestModifiers(true, true, avx2);
    }
    shipstats::numericModifiers.enabled = true;
    numeric::integerDivision.Compared(false);
    assert(!numeric::integerDivision.Active() && shipstats::numericModifiers.Active());
    const unsigned before = checks;
    assert(Integer(-11) / Integer(2) == Integer(-5) && checks == before);
    puts("numeric speed: division, SIMD, verification and independent fallback passed");
}
