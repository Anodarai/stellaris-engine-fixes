// Unit tests for headless.h: the affinity setting and the task scheduler's size.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/performance/headless.h"

static int g_failures = 0;

static void ExpectMask(const char* text, unsigned long long want) {
    uint64_t mask = 1;
    std::string error;
    bool ok = headless::ParseAffinity(text, mask, error);
    if (!ok || mask != want) {
        ++g_failures;
        printf("FAIL \"%s\": got %s 0x%llX (%s), want 0x%llX\n", text, ok ? "ok" : "error",
               static_cast<unsigned long long>(mask), error.c_str(), want);
    }
}

static void ExpectError(const char* text) {
    uint64_t mask = 1;
    std::string error;
    if (headless::ParseAffinity(text, mask, error) || mask != 0 || error.empty()) {
        ++g_failures;
        printf("FAIL \"%s\": accepted as 0x%llX\n", text, static_cast<unsigned long long>(mask));
    }
}

static void ExpectInt(const char* what, int got, int want) {
    if (got != want) {
        ++g_failures;
        printf("FAIL %s: got %d, want %d\n", what, got, want);
    }
}

int main() {
    ExpectMask("", 0);
    ExpectMask("   ", 0);
    ExpectMask("0", 0x1);
    ExpectMask("0-7", 0xFF);
    ExpectMask(" 0 - 3 , 8 ,10-11 ", 0xD0F);
    ExpectMask("63", 0x8000000000000000ull);
    ExpectMask("0-63", ~0ull);
    ExpectMask("0xFF", 0xFF);
    ExpectMask("0Xff00", 0xFF00);
    ExpectMask("0xFFFFFFFFFFFFFFFF", ~0ull);
    ExpectError("64");
    ExpectError("7-3");
    ExpectError("0-");
    ExpectError("1;2");
    ExpectError("a");
    ExpectError("0x");
    ExpectError("0x0");
    ExpectError("0x1FFFFFFFFFFFFFFFF");
    ExpectError("0xFG");
    ExpectError("1,");

    // 8 cores with 2 threads each: processors 2k and 2k+1 share core k.
    std::vector<uint64_t> smt;
    for (int k = 0; k < 8; ++k)
        smt.push_back(uint64_t(3) << (2 * k));
    ExpectInt("whole SMT machine", headless::UsableThreads(0xFFFF, smt), 8);
    ExpectInt("SMT 0-7 (4 cores)", headless::UsableThreads(0xFF, smt), 4);
    ExpectInt("SMT even processors (8 cores)", headless::UsableThreads(0x5555, smt), 8);
    ExpectInt("SMT one processor", headless::UsableThreads(0x1, smt), 1);
    // 6 cores without SMT.
    std::vector<uint64_t> plain;
    for (int k = 0; k < 6; ++k)
        plain.push_back(uint64_t(1) << k);
    ExpectInt("plain 0-5", headless::UsableThreads(0x3F, plain), 6);
    ExpectInt("no core information", headless::UsableThreads(0xFF, {}), 4);
    ExpectInt("nothing at all", headless::UsableThreads(0, {}), 4);
    ExpectInt("workers for 8", headless::WorkerThreads(8), 7);
    ExpectInt("workers for 2", headless::WorkerThreads(2), 3);

    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("headless: all tests passed\n");
    return 0;
}
