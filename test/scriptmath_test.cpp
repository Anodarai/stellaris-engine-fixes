// Tests for scriptmath.h ([numeric_fixes] script_math_remainder): runs the stub on real operands and,
// given a stellaris.exe, checks that the remainder is found once with the bytes the stub replaces.
// Usage: scriptmath_test.exe [<stellaris.exe>]
#include <windows.h>

#include <cinttypes>
#include <cstdio>
#include <cstring>

#include "../src/numeric/scriptmath.h"

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        ++failures;
    }
}

// The stub reads [r8+8] (right) and [r9+8] (left) and writes the result to [r9+8], then jumps to
// `resume`. Called as fn(0, 0, right - 1, left - 1), r8 and r9 hold those pointers (x64 calling
// convention), and `resume` is a ret, which returns to this caller.
using StubFn = void (*)(void*, void*, int64_t*, int64_t*);

int RunStubs() {
    auto* mem = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!mem) {
        printf("FAIL VirtualAlloc\n");
        return 1;
    }
    mem[0] = 0xC3; // resume: ret
    volatile int64_t zeros = 0;
    std::vector<uint8_t> code = scriptmath::BuildStub(mem, &zeros);
    memcpy(mem + 16, code.data(), code.size());
    FlushInstructionCache(GetCurrentProcess(), mem, 4096);
    auto run = reinterpret_cast<StubFn>(mem + 16);

    const int64_t values[] = {0,       1,        -1,      7,          -7,        100000,     -100000, 250000,
                              -250000, 12345678, INT64_MAX, INT64_MIN, INT64_MIN + 1, 3,     -3,      99999};
    int64_t expectZeros = 0;
    for (int64_t left : values) {
        for (int64_t right : values) {
            int64_t l[2] = {0, left}, r[2] = {0, right};
            run(nullptr, nullptr, r, l);
            const int64_t want = scriptmath::Remainder(left, right);
            if (l[1] != want || r[1] != right) {
                printf("FAIL %" PRId64 " %% %" PRId64 " = %" PRId64 ", expected %" PRId64 "\n", left, right, l[1], want);
                ++failures;
            }
            if (right == 0)
                ++expectZeros;
        }
    }
    Check(zeros == expectZeros, "the stub counts every remainder by zero");
    printf("stub: %zu bytes, %d operand pairs, %" PRId64 " by zero\n", code.size(),
           static_cast<int>(sizeof(values) / sizeof(values[0]) * sizeof(values) / sizeof(values[0])),
           static_cast<int64_t>(zeros));
    VirtualFree(mem, 0, MEM_RELEASE);
    return 0;
}

int CheckImage(const char* path) {
    HMODULE mod = LoadLibraryExA(path, nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!mod) {
        printf("FAIL cannot map %s\n", path);
        return 1;
    }
    auto* base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(mod) & ~uintptr_t(3));
    locate::Image img = locate::Describe(base);
    std::string error;
    uint8_t* at = scriptmath::LocateRemainder(img, error);
    if (!at) {
        printf("FAIL script math remainder: %s\n", error.c_str());
        ++failures;
    } else {
        printf("located the script math remainder at 0x%llX\n",
               static_cast<unsigned long long>(at - base));
        Check(memcmp(at, scriptmath::kOriginal, scriptmath::kStolen) == 0, "the replaced bytes are the idiv sequence");
        Check(at[scriptmath::kStolen] == 0xE9, "a jmp follows the replaced bytes");
    }
    FreeLibrary(mod);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (RunStubs())
        return 1;
    if (argc > 1 && CheckImage(argv[1]))
        return 1;
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}
