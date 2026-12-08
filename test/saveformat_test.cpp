// Unit tests for saveformat.h (fast integer/fixed-point formatting against MSVC CRT printf).
#define _CRT_SECURE_NO_WARNINGS
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "../src/performance/saveformat.h"

namespace {

int RuntimePrintf(uint64_t, char* buf, size_t n, const char* fmt, ...) {
    va_list va;
    va_start(va, fmt);
    const int r = (n == static_cast<size_t>(-1)) ? vsprintf(buf, fmt, va) : vsnprintf(buf, n, fmt, va);
    va_end(va);
    return r;
}

bool CheckFits(int which, ...) {
    va_list va;
    va_start(va, which);
    bool r = saveformat::StringFits(which, va);
    va_end(va);
    return r;
}

} // namespace

int main() {
    bool ok[saveformat::kCount]{};
    int passed = saveformat::SelfTest(&RuntimePrintf, 1, 2, ok);
    if (passed != saveformat::kCount) {
        printf("FAIL: only %d of %d formats passed self-test\n", passed, saveformat::kCount);
        return 1;
    }
    if (saveformat::Which("%d") != saveformat::kD || saveformat::Which("%f") != -1 || saveformat::Which(nullptr) != -1) {
        printf("FAIL: Which() mismatch\n");
        return 1;
    }
    char big[200];
    memset(big, 'a', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    if (CheckFits(saveformat::kS, big) || !CheckFits(saveformat::kS, "short") || CheckFits(saveformat::kS, nullptr)) {
        printf("FAIL: StringFits(kS) mismatch\n");
        return 1;
    }
    if (CheckFits(saveformat::kPadLld, 200, 1LL) || CheckFits(saveformat::kPadLld, -1, 1LL) ||
        !CheckFits(saveformat::kPadLld, 5, 42LL)) {
        printf("FAIL: StringFits(kPadLld) mismatch\n");
        return 1;
    }
    printf("all saveformat tests passed (%d formats)\n", passed);
    return 0;
}
