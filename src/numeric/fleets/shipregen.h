// [numeric_fixes] ship_regen_overflow: the ship's hull, armor and shield additions that clamp to
// [1, maximum] after an unchecked 64-bit add (re/numeric_overflow.md, "Ship regeneration").
//
// The game inlines one helper for "add `delta` to a hit-point value, keep it within 1..max" (4.6.1 Steam,
// CShip::DailyUpdateRepair 140db36a0, regeneration of hull 140db3efe/140db4025, armor 140db3f55/140db4197,
// shields 140db3faa/140db42aa; and a full repair, FUN_140e2fb70, that adds each maximum to the current
// value, 140e2ff74/140e2ffcf/140e3002a):
//
//   4C 8D 04 07      lea  r8,[rdi+rax]     ; s = cur + delta, unchecked  <- the jump goes here
//  (41 BF A0860100   mov  r15d,100000)     ; the first site sets "1.0" on the way
//   4D 85 C0         test r8,r8
//   7F 05            jg   L1
//   41 8B FF         mov  edi,r15d         ; low: delta = 1.0 ...
//   EB 08            jmp  Lsub
//   4C 3B C1    L1:  cmp  r8,rcx           ; rcx = maximum
//   7E 06            jle  Lkeep
//   48 8B F9         mov  rdi,rcx          ; high: delta = max ... (absent in the full repair,
//   48 2B F8  Lsub:  sub  rdi,rax          ;   whose delta register already holds max)  ... - cur
//   4C 8D 04 07 Lkeep: lea r8,[rdi+rax]    ; the new value, then stored and clamped again
//   4D 89 86 00 0B 00 00  mov [r14+0xb00],r8
//
// When cur + delta passes INT64_MAX (about 92 trillion hit points in fixed point), the sum wraps
// negative, the "low" branch runs, and the ship is left with 1 hit point. A maximum that
// fleet_stat_arithmetic saturated at INT64_MAX hits it with any regeneration at all.
//
// The fix replaces the first 14 bytes at each site with a jump to a stub that does the same thing with
// `mov s,x; add s,y; jo` in place of the lea: on a signed overflow it takes the branch the true sum
// would have taken (above max when it wrapped negative, below 1 otherwise) and counts it. Everything
// else is the game's own instructions, copied; the stub returns to the game's Lsub or Lkeep.
//
// Located by three patterns (the two shapes, one with the `mov r15d`), then each match decoded and
// checked: registers agree across the instructions, branches land where the shape says, and the
// stored field is one of three hit-point offsets 8 apart. 8 sites in 4.5.2-4.5.4 (no separate hull
// regeneration there), 9 in 4.6.0-4.6.2, Steam and GOG. No game access here: test/shipregen_test.cpp
// runs the stubs on every site's own bytes.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "../../core/locate.h"

namespace shipregen {

constexpr char kShapeMov[] =
    "?? 8D ?? ?? 41 BF A0 86 01 00 ?? 85 ?? 7F 05 ?? 8B ?? EB 08 ?? 3B ?? 7E 06 ?? 8B ?? ?? 2B ?? ?? 8D";
constexpr char kShapeRegen[] = "?? 8D ?? ?? ?? 85 ?? 7F 05 ?? 8B ?? EB 08 ?? 3B ?? 7E 06 ?? 8B ?? ?? 2B ?? ?? 8D";
constexpr char kShapeRepair[] = "?? 8D ?? ?? ?? 85 ?? 7F 07 B8 A0 86 01 00 EB 05 ?? 3B ?? 7E 03 ?? 2B ?? ?? 8D";

constexpr size_t kStolen = 14;  // one absolute jump
constexpr size_t kMaxSite = 48; // bytes from the lea through the store, at most

// One decoded site. Offsets are from `at`; registers are 0-15 (rax..r15).
struct Site {
    uint8_t* at = nullptr;
    uint8_t bytes[kMaxSite] = {}; // the original bytes, from the lea through the store
    size_t length = 0;            // of those
    size_t preLen = 0;            // the optional `mov r32,imm32` after the lea (at offset 4)
    size_t test = 0, low = 0, lowLen = 0, cmp = 0, hi = 0, hiLen = 0, sub = 0, keep = 0;
    int s = 0, x = 0, y = 0, m = 0, c = 0, d = 0, s2 = 0;
    int addend = 0;      // the lea operand that is not `c`
    int one = -1;        // the register the low branch copies 1.0 from, or -1 for an immediate
    int32_t field = 0;   // the hit-point field the store writes
};

namespace detail {

inline bool Rex64(uint8_t b) { return (b & 0xF8) == 0x48; }

// `op r64, r64` with the register form (mod 11): reg and rm with their REX extensions.
inline bool RegReg(const uint8_t* p, uint8_t op, int& reg, int& rm) {
    if (!Rex64(p[0]) || p[1] != op || (p[2] & 0xC0) != 0xC0)
        return false;
    reg = ((p[0] >> 2) & 1) << 3 | ((p[2] >> 3) & 7);
    rm = (p[0] & 1) << 3 | (p[2] & 7);
    return true;
}

// `lea r64,[base+index*1]` with no displacement.
inline bool LeaSum(const uint8_t* p, int& dst, int& base, int& index) {
    if (!Rex64(p[0]) || p[1] != 0x8D || (p[2] & 0xC7) != 0x04 || (p[3] & 0xC0) != 0)
        return false;
    dst = ((p[0] >> 2) & 1) << 3 | ((p[2] >> 3) & 7);
    index = ((p[0] >> 1) & 1) << 3 | ((p[3] >> 3) & 7);
    base = (p[0] & 1) << 3 | (p[3] & 7);
    return index != 4 && (base & 7) != 5;
}

// `cmp a,b` as 3B /r (cmp reg,rm) or 39 /r (cmp rm,reg): first and second operand.
inline bool Cmp(const uint8_t* p, int& first, int& second) {
    int reg, rm;
    if (RegReg(p, 0x3B, reg, rm)) {
        first = reg;
        second = rm;
        return true;
    }
    if (RegReg(p, 0x39, reg, rm)) {
        first = rm;
        second = reg;
        return true;
    }
    return false;
}

// `sub a,b` as 2B /r or 29 /r.
inline bool Sub(const uint8_t* p, int& dst, int& src) {
    int reg, rm;
    if (RegReg(p, 0x2B, reg, rm)) {
        dst = reg;
        src = rm;
        return true;
    }
    if (RegReg(p, 0x29, reg, rm)) {
        dst = rm;
        src = reg;
        return true;
    }
    return false;
}

// The low branch's `mov d,...`: `mov r,r` (8B /r, with or without REX.W) or `mov r32,imm32`.
inline bool LowMov(const uint8_t* p, size_t len, int& d, int& src) {
    src = -1;
    if (len == 3 && (p[0] & 0xF0) == 0x40 && p[1] == 0x8B && (p[2] & 0xC0) == 0xC0) {
        d = ((p[0] >> 2) & 1) << 3 | ((p[2] >> 3) & 7);
        src = (p[0] & 1) << 3 | (p[2] & 7);
        return true;
    }
    if (len == 5 && p[0] >= 0xB8 && p[0] <= 0xBF) {
        d = p[0] - 0xB8;
        return true;
    }
    if (len == 6 && p[0] == 0x41 && p[1] >= 0xB8 && p[1] <= 0xBF) {
        d = 8 + p[1] - 0xB8;
        return true;
    }
    return false;
}

} // namespace detail

// Decodes the site whose original bytes are `p` (at least kMaxSite of them), at `at`.
inline bool Decode(uint8_t* at, const uint8_t* p, Site& out, std::string& why) {
    using namespace detail;
    Site site;
    site.at = at;
    if (!LeaSum(p, site.s, site.x, site.y)) {
        why = "no lea";
        return false;
    }
    size_t i = 4;
    if (p[i] == 0x41 && p[i + 1] >= 0xB8 && p[i + 1] <= 0xBF) {
        site.preLen = 6;
        i += 6;
    }
    int a, b;
    site.test = i;
    if (!RegReg(p + i, 0x85, a, b) || a != site.s || b != site.s || p[i + 3] != 0x7F) {
        why = "no test/jg";
        return false;
    }
    const size_t l1 = i + 5 + p[i + 4];
    site.low = i + 5;
    // The low branch ends with a short jmp right before L1.
    if (l1 < site.low + 2 || l1 > kMaxSite - 8 || p[l1 - 2] != 0xEB) {
        why = "no jmp before L1";
        return false;
    }
    site.lowLen = l1 - 2 - site.low;
    if (!LowMov(p + site.low, site.lowLen, site.d, site.one)) {
        why = "low branch is not one mov";
        return false;
    }
    const size_t lsub = l1 + p[l1 - 1];
    site.cmp = l1;
    int cmpS;
    if (!Cmp(p + l1, cmpS, site.m) || cmpS != site.s || p[l1 + 3] != 0x7E) {
        why = "no cmp/jle at L1";
        return false;
    }
    site.keep = l1 + 5 + p[l1 + 4];
    site.hi = l1 + 5;
    site.sub = lsub;
    if (lsub < site.hi || site.keep != lsub + 3 || site.keep + 11 > kMaxSite) {
        why = "branch targets out of shape";
        return false;
    }
    site.hiLen = lsub - site.hi;
    if (site.hiLen != 0) {
        int hd, hs;
        if (site.hiLen != 3 || !RegReg(p + site.hi, 0x8B, hd, hs) || hd != site.d || hs != site.m) {
            why = "high branch is not mov d,max";
            return false;
        }
    }
    int subD;
    if (!Sub(p + lsub, subD, site.c) || subD != site.d) {
        why = "no sub d,cur";
        return false;
    }
    if (site.x == site.c)
        site.addend = site.y;
    else if (site.y == site.c)
        site.addend = site.x;
    else {
        why = "lea does not add cur";
        return false;
    }
    int kb, ki;
    if (!LeaSum(p + site.keep, site.s2, kb, ki) || !((kb == site.c && ki == site.d) || (kb == site.d && ki == site.c))) {
        why = "no lea cur+delta at Lkeep";
        return false;
    }
    // mov [base+disp32],s2
    const uint8_t* st = p + site.keep + 4;
    const int stReg = ((st[0] >> 2) & 1) << 3 | ((st[2] >> 3) & 7);
    if (!Rex64(st[0]) || st[1] != 0x89 || (st[2] & 0xC0) != 0x80 || (st[2] & 7) == 4 || stReg != site.s2) {
        why = "no store after Lkeep";
        return false;
    }
    site.field = locate::Disp32(st + 3);
    // The stolen bytes must not reach past L1's cmp into code jumped to from outside: everything up
    // to Lsub is reached only from the site's own branches, so 14 bytes up to L1 + 3 are safe.
    if (kStolen > l1 + 3) {
        why = "site too short for the jump";
        return false;
    }
    site.length = site.keep + 11;
    memcpy(site.bytes, p, site.length);
    out = site;
    return true;
}

// Every site in the image, decoded; false (with `error`) unless all match and agree.
inline bool Locate(const locate::Image& img, std::vector<Site>& sites, std::string& error) {
    sites.clear();
    std::set<uint8_t*> starts;
    for (const char* pattern : {kShapeMov, kShapeRegen, kShapeRepair})
        for (uint8_t* h : locate::FindInCode(img, pattern, 32))
            starts.insert(h);
    for (uint8_t* at : starts) {
        uint8_t original[kMaxSite];
        locate::OriginalBytes(at, kMaxSite, original);
        Site site;
        std::string why;
        if (!Decode(at, original, site, why)) {
            char buf[160];
            snprintf(buf, sizeof(buf), "a hit-point add at +%llX does not decode (%s)",
                     static_cast<unsigned long long>(at - img.base), why.c_str());
            error = buf;
            return false;
        }
        sites.push_back(site);
    }
    if (sites.size() < 8 || sites.size() > 9) {
        error = "expected 8 or 9 hit-point adds, found " + std::to_string(sites.size());
        return false;
    }
    std::set<int32_t> fields;
    for (const Site& s : sites)
        fields.insert(s.field);
    if (fields.size() != 3 || *fields.rbegin() - *fields.begin() != 16 || !fields.count(*fields.begin() + 8)) {
        error = "the hit-point adds do not store three fields 8 bytes apart";
        return false;
    }
    return true;
}

// The stub for `site`; `lsub` and `lkeep` are where it returns (the game's Lsub and Lkeep, or a copy's),
// `overflows` an int64 counter incremented atomically on each overflow.
inline std::vector<uint8_t> BuildStub(const Site& site, const void* lsub, const void* lkeep,
                                      volatile int64_t* overflows) {
    std::vector<uint8_t> c;
    auto put = [&c](std::initializer_list<uint8_t> b) { c.insert(c.end(), b); };
    auto copy = [&](size_t off, size_t len) { c.insert(c.end(), site.bytes + off, site.bytes + off + len); };
    auto put64 = [&c](uint64_t v) {
        for (int i = 0; i < 8; ++i)
            c.push_back(static_cast<uint8_t>(v >> (8 * i)));
    };
    auto jumpTo = [&](const void* to) {
        put({0xFF, 0x25, 0, 0, 0, 0});
        put64(reinterpret_cast<uint64_t>(to));
    };
    auto rex = [](int reg, int rm) { return static_cast<uint8_t>(0x48 | ((reg >> 3) << 2) | (rm >> 3)); };
    auto modrm = [](int reg, int rm) { return static_cast<uint8_t>(0xC0 | ((reg & 7) << 3) | (rm & 7)); };
    auto patch8 = [&c](size_t at, size_t to) { c[at] = static_cast<uint8_t>(to - (at + 1)); };

    copy(4, site.preLen);                                   // mov r15d,100000, when the site has it
    put({rex(site.s, site.x), 0x8B, modrm(site.s, site.x)}); // mov s,x
    put({rex(site.s, site.y), 0x03, modrm(site.s, site.y)}); // add s,y
    put({0x0F, 0x80, 0, 0, 0, 0});                          // jo ovf
    const size_t joAt = c.size() - 4;
    copy(site.test, 3);                                     // test s,s
    put({0x7F, 0});                                         // jg L1
    const size_t jgAt = c.size() - 1;
    const size_t low = c.size();
    copy(site.low, site.lowLen); // low: mov d,1.0
    jumpTo(lsub);
    patch8(jgAt, c.size());
    copy(site.cmp, 3);           // L1: cmp s,max
    put({0x7F, 14});             // jg hi (jle -> Lkeep)
    jumpTo(lkeep);
    const size_t hi = c.size();
    copy(site.hi, site.hiLen);   // hi: mov d,max (or nothing)
    jumpTo(lsub);
    // ovf: flags are the add's. Wrapped negative means the true sum is above max; else below 1.
    const size_t ovf = c.size();
    const int32_t rel = static_cast<int32_t>(ovf - (joAt + 4));
    memcpy(&c[joAt], &rel, 4);
    put({0x78, 0});              // js high
    const size_t jsAt = c.size() - 1;
    auto count = [&] {
        put({0x50});             // push rax
        put({0x48, 0xB8});       // mov rax,imm64
        put64(reinterpret_cast<uint64_t>(overflows));
        put({0xF0, 0x48, 0xFF, 0x00}); // lock inc qword [rax]
        put({0x58});             // pop rax
    };
    count();
    put({0xE9, 0, 0, 0, 0});     // jmp low
    {
        const int32_t r = static_cast<int32_t>(static_cast<int64_t>(low) - static_cast<int64_t>(c.size()));
        memcpy(&c[c.size() - 4], &r, 4);
    }
    patch8(jsAt, c.size());
    count();
    put({0xE9, 0, 0, 0, 0});     // jmp hi
    {
        const int32_t r = static_cast<int32_t>(static_cast<int64_t>(hi) - static_cast<int64_t>(c.size()));
        memcpy(&c[c.size() - 4], &r, 4);
    }
    return c;
}

// What the stored value becomes, as the oracle for the test: cur + delta clamped to [one, max], exactly.
inline int64_t Expected(int64_t cur, int64_t delta, int64_t max, int64_t one) {
    if (delta > 0 && cur > INT64_MAX - delta)
        return max; // the true sum is above INT64_MAX, so above max
    if (delta < 0 && cur < INT64_MIN - delta)
        return one;
    const int64_t sum = cur + delta;
    if (sum <= 0)
        return one;
    return sum > max ? max : sum;
}

} // namespace shipregen
