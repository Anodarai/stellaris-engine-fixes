// [gameplay] stockpile_decay: the arithmetic, with no game access (test/stockpiledecay_test.cpp).
//
// A resource can go above its stockpile cap; the part above (the excess) decays day by day and is
// gone by the last day of the month, so it can't be carried into the next. Monthly income arrives on
// the first, so what it brings above the cap lasts until the 30th at most.
//
// On a day with n days left in the month, counting that day (n = 30 on the 1st, 1 on the 30th), the
// excess E above the cap M becomes
//
//     E * (n-1)/n / (1 + s*E / (M*(n-1)))            (s = strength / 100)
//
// - A small excess (E much below M) keeps about (n-1)/n a day: an even drain to the 30th.
// - The larger the excess, the smaller the share it keeps; but what it keeps still grows with E, so
//   more in the morning always means more in the evening. It approaches (n-1)^2/n * M/s: about 28
//   caps on the 1st, a ceiling that falls as the month goes on, so a huge excess comes down fast.
// - On the 30th (n = 1) nothing is left. s = 0 is the even drain alone.
// Each day's step only grows with E, so a whole month of them does too. Integer arithmetic only, so
// every client in a multiplayer game gets the same answer.
#pragma once

#include <intrin.h>

#include <cstdint>

namespace stockpiledecay {

constexpr int32_t kEpochHours = 43800000; // 0.01.01 in the game's hours (dllmain.cpp FormatDate)
constexpr int kDaysPerMonth = 30;

// Days left in the month on the date given in hours, counting that day: 30 on the 1st, 1 on the
// 30th. 0 for a date before the epoch (never in a game).
inline int DaysLeft(int32_t hours) {
    if (hours < kEpochHours)
        return 0;
    const int32_t day = (hours - kEpochHours) / 24;
    return kDaysPerMonth - day % kDaysPerMonth;
}

// a * b / divisor, rounded down; the caller makes sure b <= divisor, so it fits.
inline uint64_t MulDivBelow(uint64_t a, uint64_t b, uint64_t divisor) {
    uint64_t high, low = _umul128(a, b, &high);
    uint64_t remainder;
    return _udiv128(high, low, divisor, &remainder);
}

// The excess left after a day: E * (n-1)/n * D / (D + s*E), with D = 100 * M * (n-1) and s in percent.
inline int64_t AfterDay(int64_t excess, int64_t cap, int daysLeft, int strengthPercent) {
    if (excess <= 0 || cap <= 0 || daysLeft <= 1)
        return 0;
    const uint64_t e = static_cast<uint64_t>(excess);
    const uint64_t kept = daysLeft - 1;
    uint64_t share = e; // E * D / (D + s*E)
    if (strengthPercent > 0) {
        // D and s*E as 128-bit numbers; scaled down together until their sum fits 64 bits (only for
        // values far beyond any game's, where the ratio loses a few low bits).
        uint64_t dHigh, dLow = _umul128(static_cast<uint64_t>(cap), 100 * kept, &dHigh);
        uint64_t sHigh, sLow = _umul128(e, static_cast<uint64_t>(strengthPercent), &sHigh);
        while (dHigh || sHigh || dLow > UINT64_MAX - sLow) {
            dLow = (dLow >> 1) | (dHigh << 63);
            dHigh >>= 1;
            sLow = (sLow >> 1) | (sHigh << 63);
            sHigh >>= 1;
        }
        if (dLow == 0)
            return 0;
        share = MulDivBelow(e, dLow, dLow + sLow);
    }
    return static_cast<int64_t>(MulDivBelow(share, kept, static_cast<uint64_t>(daysLeft)));
}

// The day's loss: between 0 and excess.
inline int64_t DailyLoss(int64_t excess, int64_t cap, int daysLeft, int strengthPercent) {
    return excess <= 0 ? 0 : excess - AfterDay(excess, cap, daysLeft, strengthPercent);
}

} // namespace stockpiledecay
