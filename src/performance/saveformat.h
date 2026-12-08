// Fast integer and fixed-point formatting for Stellaris's save serializer (no game access).
// Replaces the C runtime's printf machinery for the eight formats the save writer uses most
// ("%d", "%u", "%lld", "%s", "%s%lld.%0.5d", "%0*lld", "%lld.%s", "-%lld.%s"). Everything else
// goes to __stdio_common_vsprintf unchanged. Each format is self-tested byte-for-byte against
// the runtime at startup.
#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstring>

namespace saveformat {

enum Format { kD, kU, kLld, kS, kFixed, kPadLld, kLldDotS, kNegLldDotS, kCount };

inline constexpr const char* kFormats[kCount] = {
    "%d", "%u", "%lld", "%s", "%s%lld.%0.5d", "%0*lld", "%lld.%s", "-%lld.%s",
};

inline constexpr int kLocal = 128;

inline int Which(const char* fmt) {
    if (!fmt || (fmt[0] != '%' && fmt[0] != '-'))
        return -1;
    for (int i = 0; i < kCount; ++i) {
        if (strcmp(fmt, kFormats[i]) == 0)
            return i;
    }
    return -1;
}

inline char* Digits(uint64_t v, char* end) {
    char* p = end;
    do {
        *--p = static_cast<char>('0' + v % 10);
        v /= 10;
    } while (v);
    return p;
}

// "%lld" with optional precision (minimum digits after sign) and zero-padded minimum width.
inline int PutInt(char* out, int64_t v, int precision, int width) {
    char tmp[32];
    const uint64_t mag = v < 0 ? 0 - static_cast<uint64_t>(v) : static_cast<uint64_t>(v);
    char* d = Digits(mag, tmp + sizeof(tmp));
    const int ndigits = static_cast<int>(tmp + sizeof(tmp) - d);
    int zeros = precision > ndigits ? precision - ndigits : 0;
    const int sign = v < 0 ? 1 : 0;
    if (width > sign + zeros + ndigits)
        zeros = width - sign - ndigits;
    char* p = out;
    if (sign)
        *p++ = '-';
    for (int i = 0; i < zeros; ++i)
        *p++ = '0';
    memcpy(p, d, static_cast<size_t>(ndigits));
    return static_cast<int>(p + ndigits - out);
}

inline int PutStr(char* out, const char* s) {
    const size_t n = strlen(s);
    memcpy(out, s, n);
    return static_cast<int>(n);
}

// Formats into `out` (caller ensured StringFits) and returns the length (without NUL).
inline int Fast(int which, char* out, va_list va) {
    switch (which) {
    case kD:
        return PutInt(out, va_arg(va, int), 0, 0);
    case kU: {
        char tmp[32];
        char* d = Digits(va_arg(va, unsigned), tmp + sizeof(tmp));
        const int n = static_cast<int>(tmp + sizeof(tmp) - d);
        memcpy(out, d, static_cast<size_t>(n));
        return n;
    }
    case kLld:
        return PutInt(out, va_arg(va, long long), 0, 0);
    case kS:
        return PutStr(out, va_arg(va, const char*));
    case kFixed: {
        const char* s = va_arg(va, const char*);
        const long long whole = va_arg(va, long long);
        const int frac = va_arg(va, int);
        int n = PutStr(out, s);
        n += PutInt(out + n, whole, 0, 0);
        out[n++] = '.';
        n += PutInt(out + n, frac, 5, 0);
        return n;
    }
    case kPadLld: {
        const int width = va_arg(va, int);
        const long long v = va_arg(va, long long);
        return PutInt(out, v, 0, width);
    }
    case kLldDotS:
    case kNegLldDotS: {
        const long long v = va_arg(va, long long);
        const char* s = va_arg(va, const char*);
        int n = 0;
        if (which == kNegLldDotS)
            out[n++] = '-';
        n += PutInt(out + n, v, 0, 0);
        out[n++] = '.';
        n += PutStr(out + n, s);
        return n;
    }
    default:
        return -1;
    }
}

// Checks whether the formatted output fits in a kLocal-byte buffer (always true for pure integers
// with reasonable widths; strings must be non-null and short enough).
inline bool StringFits(int which, va_list va) {
    va_list copy;
    va_copy(copy, va);
    bool fits = true;
    switch (which) {
    case kS: {
        const char* s = va_arg(copy, const char*);
        fits = s != nullptr && strnlen(s, kLocal) < kLocal;
        break;
    }
    case kFixed: {
        const char* s = va_arg(copy, const char*);
        fits = s != nullptr && strnlen(s, kLocal - 40) < kLocal - 40;
        break;
    }
    case kPadLld: {
        const int width = va_arg(copy, int);
        fits = width >= 0 && width < kLocal - 24;
        break;
    }
    case kLldDotS:
    case kNegLldDotS: {
        (void)va_arg(copy, long long);
        const char* s = va_arg(copy, const char*);
        fits = s != nullptr && strnlen(s, kLocal - 24) < kLocal - 24;
        break;
    }
    default:
        break;
    }
    va_end(copy);
    return fits;
}

inline int FastVar(int which, char* out, ...) {
    va_list va;
    va_start(va, out);
    const int r = Fast(which, out, va);
    va_end(va);
    out[r] = '\0';
    return r;
}

// Self-tests every format against a runtime printf function `runtimeFn(option, buf, n, fmt, ...)`.
// Writes per-format pass flags into `outOk[kCount]` and returns how many passed.
template <typename RuntimeFn>
inline int SelfTest(RuntimeFn runtimeFn, uint64_t sprintfOpt, uint64_t snprintfOpt, bool outOk[kCount]) {
    const long long ll[] = {
        0,         1,          -1,          7,           42,          -42,         99999,
        100000,    -100000,    123456789,   -987654321,  2147483647LL, -2147483648LL, 4294967295LL,
        9007199254740993LL, 9223372036854775807LL, (-9223372036854775807LL - 1),
    };
    const int ints[] = {0, 1, -1, 9, 10, 99, 100, 12345, -12345, 2147483647, (-2147483647 - 1)};
    const char* strs[] = {"", "yes", "no", "-", "a b", "x\"y"};
    auto same = [](const char* a, int ra, const char* b, int rb) { return ra == rb && strcmp(a, b) == 0; };

    char a[kLocal], b[kLocal];
    for (int i = 0; i < kCount; ++i)
        outOk[i] = true;

    for (int v : ints) {
        if (!same(a, FastVar(kD, a, v), b, runtimeFn(sprintfOpt, b, static_cast<size_t>(-1), "%d", v)))
            outOk[kD] = false;
        if (!same(a, FastVar(kU, a, static_cast<unsigned>(v)), b,
                  runtimeFn(sprintfOpt, b, static_cast<size_t>(-1), "%u", static_cast<unsigned>(v))))
            outOk[kU] = false;
        for (int w = 0; w <= 7; ++w) {
            if (!same(a, FastVar(kPadLld, a, w, static_cast<long long>(v)), b,
                      runtimeFn(snprintfOpt, b, 64, "%0*lld", w, static_cast<long long>(v))))
                outOk[kPadLld] = false;
        }
    }
    for (long long v : ll) {
        if (!same(a, FastVar(kLld, a, v), b, runtimeFn(sprintfOpt, b, static_cast<size_t>(-1), "%lld", v)))
            outOk[kLld] = false;
        for (int w = 0; w <= 7; ++w) {
            if (!same(a, FastVar(kPadLld, a, w, v), b, runtimeFn(snprintfOpt, b, 64, "%0*lld", w, v)))
                outOk[kPadLld] = false;
        }
        for (const char* s : strs) {
            for (int f : ints) {
                if (!same(a, FastVar(kFixed, a, s, v, f), b, runtimeFn(snprintfOpt, b, 64, "%s%lld.%0.5d", s, v, f)))
                    outOk[kFixed] = false;
            }
            if (!same(a, FastVar(kLldDotS, a, v, s), b, runtimeFn(snprintfOpt, b, 64, "%lld.%s", v, s)))
                outOk[kLldDotS] = false;
            if (!same(a, FastVar(kNegLldDotS, a, v, s), b, runtimeFn(snprintfOpt, b, 64, "-%lld.%s", v, s)))
                outOk[kNegLldDotS] = false;
        }
    }
    for (const char* s : strs) {
        if (!same(a, FastVar(kS, a, s), b, runtimeFn(sprintfOpt, b, static_cast<size_t>(-1), "%s", s)))
            outOk[kS] = false;
    }

    int passed = 0;
    for (int i = 0; i < kCount; ++i)
        passed += outOk[i] ? 1 : 0;
    return passed;
}

} // namespace saveformat
