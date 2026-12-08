// Unit tests for stockpiledecay.h: days left in the month; a larger excess always keeps more but a
// smaller share of itself; everything gone by the 30th; values near the int64 limit.
#include <cstdio>
#include <initializer_list>

#include "../src/gameplay/stockpiledecay.h"

namespace sd = stockpiledecay;

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++failures;                                                 \
        }                                                               \
    } while (0)

constexpr int64_t kUnit = 100000; // the game's fixed point: 1.0

static int32_t Date(int year, int month, int day) {
    return sd::kEpochHours + 24 * ((year * 360) + (month - 1) * 30 + (day - 1));
}

// The excess left after days `from`..`to` of a month.
static int64_t Through(int64_t excess, int64_t cap, int strength, int from, int to) {
    for (int day = from; day <= to; ++day)
        excess = sd::AfterDay(excess, cap, 31 - day, strength);
    return excess;
}

int main() {
    // Days left: 30 on the 1st, 1 on the 30th; any hour of the day.
    CHECK(sd::DaysLeft(Date(2200, 1, 1)) == 30);
    CHECK(sd::DaysLeft(Date(2200, 1, 1) + 23) == 30);
    CHECK(sd::DaysLeft(Date(2200, 1, 2)) == 29);
    CHECK(sd::DaysLeft(Date(2200, 1, 30)) == 1);
    CHECK(sd::DaysLeft(Date(2200, 2, 1)) == 30);
    CHECK(sd::DaysLeft(Date(2450, 12, 15)) == 16);
    CHECK(sd::DaysLeft(sd::kEpochHours - 1) == 0);

    const int64_t cap = 100 * kUnit;
    // Nothing above the cap, no cap, or the last day: nothing left.
    CHECK(sd::AfterDay(0, cap, 30, 100) == 0);
    CHECK(sd::AfterDay(-5, cap, 30, 100) == 0);
    CHECK(sd::AfterDay(50 * kUnit, 0, 30, 100) == 0);
    CHECK(sd::AfterDay(50 * kUnit, cap, 1, 100) == 0);
    // Strength 0: an even drain, 29/30 kept on the 1st.
    CHECK(sd::AfterDay(300 * kUnit, cap, 30, 0) == 290 * kUnit);
    CHECK(Through(300 * kUnit, cap, 0, 1, 15) == 150 * kUnit);
    // The user's example, cap 100: 30,000 in stock keeps more than 200 does, and both lose a day.
    {
        const int64_t big = sd::AfterDay(29900 * kUnit, cap, 30, 100);
        const int64_t small = sd::AfterDay(100 * kUnit, cap, 30, 100);
        CHECK(big > small);
        CHECK(small > 90 * kUnit && small < 100 * kUnit); // about 93.4
        CHECK(big > 2500 * kUnit && big < 2800 * kUnit);  // about 2,640: most of it gone
    }
    // A tiny excess keeps about (n-1)/n.
    CHECK(sd::AfterDay(kUnit, cap, 30, 100) >= kUnit * 29 / 30 * 99 / 100);

    // More in, at least as much out, on every day of the month, and every share of the cap; a
    // larger excess keeps a smaller share of itself.
    for (int strength : {0, 50, 100, 300, 10000}) {
        for (int n = 1; n <= 30; ++n) {
            int64_t previousLeft = 0;
            double previousShare = 2.0;
            for (int64_t excess = 1; excess < 2000 * cap; excess = excess * 5 / 4 + 1) {
                const int64_t left = sd::AfterDay(excess, cap, n, strength);
                CHECK(left >= previousLeft);
                CHECK(left >= 0 && left < excess);
                const double share = double(left) / double(excess);
                if (excess > 1000)
                    CHECK(share <= previousShare + 3.0 / double(excess)); // floor rounding: a unit or two
                previousLeft = left;
                previousShare = share;
            }
        }
    }
    // Over a whole month too: more on the 1st means at least as much on every later day.
    for (int day = 1; day <= 29; ++day) {
        int64_t previous = 0;
        for (int64_t excess : {kUnit, 10 * kUnit, cap, 5 * cap, 50 * cap, 500 * cap, 5000 * cap}) {
            const int64_t left = Through(excess, cap, 100, 1, day);
            CHECK(left >= previous);
            previous = left;
        }
    }
    // A huge excess comes down to a few caps in days; anything is gone on the 30th.
    CHECK(Through(1000000 * cap, cap, 100, 1, 1) < 29 * cap);
    CHECK(Through(1000000 * cap, cap, 100, 1, 5) < 20 * cap);
    for (int64_t excess : {int64_t(1), kUnit, cap, 1000 * cap, INT64_MAX - cap})
        CHECK(Through(excess, cap, 100, 1, 30) == 0);
    // Something that arrives mid-month is gone by the 30th too.
    CHECK(Through(400 * kUnit, cap, 100, 20, 29) > 0);
    CHECK(Through(400 * kUnit, cap, 100, 20, 30) == 0);
    // Monthly income every month never piles up.
    {
        int64_t excess = 0;
        const int64_t income = 400 * kUnit;
        for (int month = 0; month < 24; ++month) {
            excess += income; // arrives on the 1st
            CHECK(excess == income);
            excess = Through(excess, cap, 100, 1, 30);
            CHECK(excess == 0);
        }
    }
    // Near the int64 limit: no overflow or fault, still less than before.
    CHECK(sd::AfterDay(INT64_MAX, cap, 30, 10000) < INT64_MAX);
    CHECK(sd::AfterDay(INT64_MAX, INT64_MAX, 30, 100) < INT64_MAX);
    CHECK(sd::AfterDay(INT64_MAX / 4, INT64_MAX / 2, 30, 100) > 0);
    CHECK(sd::AfterDay(30 * kUnit, INT64_MAX, 30, 100) >= 29 * kUnit - 1); // a raw unit of rounding
    CHECK(sd::DailyLoss(30 * kUnit, INT64_MAX, 30, 100) <= kUnit + 1);

    if (failures) {
        printf("stockpiledecay_test: %d failures\n", failures);
        return 1;
    }
    printf("stockpiledecay_test: all passed\n");
    return 0;
}
