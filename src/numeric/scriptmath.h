// [numeric_fixes] script_math_remainder: the `%` operator of inline script math (`@[ a % b ]`).
//
// NMathParser::SolveExpression<CFixedPoint> (4.6.1 Steam 141d6ff80) applies each binary operator to
// the two values on top of its stack. Division tests the divisor for zero; the remainder does not:
//
//   49 8B 41 08        mov rax,[r9+8]       ; left value (raw fixed point)
//   48 99              cqo
//   49 F7 78 08        idiv qword [r8+8]    ; right value: 0 raises EXCEPTION_INT_DIVIDE_BY_ZERO,
//                                           ; INT64_MIN / -1 raises EXCEPTION_INT_OVERFLOW
//   49 89 51 08        mov [r9+8],rdx       ; the remainder replaces the left value
//   E9 ?? ?? ?? ??     jmp next             ; (kept)
//   4D 8B 50 08        mov r10,[r8+8]       ; the division that follows...
//   4D 8B 59 08        mov r11,[r9+8]
//   4D 85 D2 75 0C     test r10,r10 / jnz   ; ...does test for zero
//
// So a script that writes `@[ x % 0 ]` (or a % whose right side works out to 0) crashes the game while
// it loads. The fix replaces the first 14 bytes with a jump to a stub that answers 0 for a divisor of
// 0 (counting it) or -1 (whose remainder is always 0), and otherwise runs the same idiv. One match,
// and the division beside it, in every Windows build 4.5.2-4.6.1, Steam and GOG [V, sigscan].
// No game access here: the stub is built from plain bytes, so test/scriptmath_test.cpp runs it.
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../core/locate.h"

namespace scriptmath {

constexpr char kRemainder[] =
    "49 8B 41 08 48 99 49 F7 78 08 49 89 51 08 E9 ?? ?? ?? ?? "
    "4D 8B 50 08 4D 8B 59 08 4D 85 D2 75 0C";

constexpr size_t kStolen = 14; // the four instructions up to the jmp, exactly one absolute jump
constexpr unsigned char kOriginal[kStolen] = {0x49, 0x8B, 0x41, 0x08, 0x48, 0x99, 0x49,
                                              0xF7, 0x78, 0x08, 0x49, 0x89, 0x51, 0x08};

// The remainder's idiv sequence in SolveExpression<CFixedPoint>.
inline uint8_t* LocateRemainder(const locate::Image& img, std::string& error) {
    return locate::FindOne(img, "the script math remainder", kRemainder, error);
}

// The stub: `resume` is where the game continues (the jmp after the stolen bytes); `zeroCount` an
// int64 counter of remainders by zero, incremented atomically. Register use matches the original:
// rax = quotient, rdx = remainder, [r9+8] = result; nothing else is written.
inline std::vector<uint8_t> BuildStub(const void* resume, volatile int64_t* zeroCount) {
    std::vector<uint8_t> c;
    auto put = [&c](std::initializer_list<uint8_t> b) { c.insert(c.end(), b); };
    auto put64 = [&c](uint64_t v) {
        for (int i = 0; i < 8; ++i)
            c.push_back(static_cast<uint8_t>(v >> (8 * i)));
    };
    auto jumpBack = [&] {
        put({0xFF, 0x25, 0, 0, 0, 0}); // jmp qword [rip+0]
        put64(reinterpret_cast<uint64_t>(resume));
    };
    put({0x49, 0x83, 0x78, 0x08, 0x00}); // cmp qword [r8+8],0
    const size_t jeZero = c.size();
    put({0x74, 0x00});                   // je zero
    put({0x49, 0x83, 0x78, 0x08, 0xFF}); // cmp qword [r8+8],-1
    const size_t jeMinusOne = c.size();
    put({0x74, 0x00});                   // je minusOne
    c.insert(c.end(), kOriginal, kOriginal + kStolen); // the game's own idiv and store
    jumpBack();
    c[jeZero + 1] = static_cast<uint8_t>(c.size() - (jeZero + 2));
    // zero: count it; quotient and remainder 0.
    put({0x48, 0xB8});                   // mov rax,imm64
    put64(reinterpret_cast<uint64_t>(zeroCount));
    put({0xF0, 0x48, 0xFF, 0x00});       // lock inc qword [rax]
    put({0x31, 0xC0});                   // xor eax,eax
    put({0x31, 0xD2});                   // xor edx,edx
    put({0x49, 0x89, 0x51, 0x08});       // mov [r9+8],rdx
    jumpBack();
    c[jeMinusOne + 1] = static_cast<uint8_t>(c.size() - (jeMinusOne + 2));
    // minusOne: x % -1 is 0, the quotient -x (wrapping as the hardware would for INT64_MIN's
    // neighbours; INT64_MIN itself, which faults in idiv, gives INT64_MIN).
    put({0x49, 0x8B, 0x41, 0x08});       // mov rax,[r9+8]
    put({0x48, 0xF7, 0xD8});             // neg rax
    put({0x31, 0xD2});                   // xor edx,edx
    put({0x49, 0x89, 0x51, 0x08});       // mov [r9+8],rdx
    jumpBack();
    return c;
}

// What the stub answers for a remainder, as the oracle for its test: C++ `%` where that is defined.
inline int64_t Remainder(int64_t left, int64_t right) {
    if (right == 0 || right == -1)
        return 0;
    return left % right;
}

} // namespace scriptmath
