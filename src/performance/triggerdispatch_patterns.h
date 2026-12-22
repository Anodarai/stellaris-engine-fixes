#pragma once
#include "../core/locate.h"
#include "triggerdispatch.h"

namespace triggerdispatch {
// The two jump sites have position-independent prefixes: three register saves (AND)
// or two register saves and three pushes (Evaluate, verification only).
constexpr size_t andStolen = 15, evaluateStolen = 14;

inline bool Locate(const locate::Image& img, Targets& t, std::string& error) {
    t.andFn = locate::FindOne(img, "AND evaluation",
                              "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 41 54 41 55 41 56 41 57 48 83 EC 20 "
                              "4C 8B E2 48 8B F9 4C 63 B9 8C 00 00 00 4D 85 FF 0F 8E 88 00 00 00 45 33 ED 41 8B F5 "
                              "0F 1F 84 00 00 00 00 00 48 8B 87 80 00 00 00 48 8B 0C F0 80 7F 08 00 75 1C 48 83 7F 30 "
                              "00 75 0F 48 8B 01 49 8B D4 FF 50 10 44 0F B6 F0 EB 46 48 8B 47 30 EB 04 48 8D 47 10 "
                              "48 8D 59 08 48 89 5C 24 50 48 89 43 28 48 8B 01 49 8B D4 FF 50 10 44 0F B6 F0 80 3B "
                              "00 74 19 C6 03 00 48 8B 6B 10 E8 ?? ?? ?? ?? 48 3B E8 74 08 48 8B CD E8 ?? ?? ?? ?? "
                              "4C 89 6B 28 45 84 F6 74 27 48 FF C6 49 3B F7 7C 86 B0 01 48 8B 5C 24 58 48 8B 6C 24 60 "
                              "48 8B 74 24 68 48 83 C4 20 41 5F 41 5E 41 5D 41 5C 5F C3 32 C0 EB DF",
                              error);
    if (!t.andFn)
        return false;
    const std::string anyLoop = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 48 63 B9 8C 00 00 00 "
                                "48 8B EA 48 8B F1 48 85 FF 7E 2A 33 DB 0F 1F 84 00 00 00 00 00 48 8B 86 80 00 00 00 "
                                "48 8B D5 48 8B 0C D8 48 8B 01 FF 50 10 ";
    const std::string restore = " 48 8B 5C 24 30 48 8B 6C 24 38 48 8B 74 24 40 48 83 C4 20 5F C3 ";
    t.orFn = locate::FindOne(img, "OR evaluation",
                             (anyLoop + "84 C0 75 1F 48 FF C3 48 3B DF 7C E0 32 C0" + restore + "B0 01 EB E7").c_str(),
                             error);
    if (!t.orFn)
        return false;
    t.norFn = locate::FindOne(img, "NOR evaluation",
                              (anyLoop + "3C 01 74 1F 48 FF C3 48 3B DF 7C E0 B0 01" + restore + "32 C0 EB E7").c_str(),
                              error);
    if (!t.norFn)
        return false;
    t.scripted =
        locate::FindOne(img, "scripted Boolean evaluation",
                        "40 53 48 83 EC 20 48 8B D9 48 8B 89 D0 00 00 00 48 85 C9 75 08 32 C0 48 83 C4 20 5B C3 "
                        "0F B6 83 E8 00 00 00 3C 01 75 22 48 8B 01 FF 50 10 80 BB E8 00 00 00 01 0F 85 ?? ?? ?? ?? "
                        "38 83 E0 00 00 00 0F 94 C0 48 83 C4 20 5B C3",
                        error);
    if (!t.scripted)
        return false;
    // 4.5.2 keeps the scope in rbp instead of r14. Both branches around profiling
    // land at the scope check, followed by ActualEvaluate only if the check succeeds.
    t.evaluate = locate::FindOne(img, "CTrigger::Evaluate",
                                 "48 89 5C 24 10 48 89 6C 24 20 56 57 41 54 41 56 41 57 48 83 EC 20 ?? 8B ?? 48 8B F9 "
                                 "45 33 E4 41 8B DC 48 89 5C 24 50 ?? 8B ?? ?? 38 ?? ?? ?? ?? ?? 74 ?? 48 63 59 38 E8",
                                 error);
    if (!t.evaluate)
        return false;
    auto* e = t.evaluate;
    auto* dispatch = e + 51 + e[50];
    bool old = e[50] == 0x53 && e[22] == 0x48 && e[24] == 0xea && e[42] == 0x44 && e[44] == 0x35;
    bool newer = e[50] == 0x57 && e[22] == 0x4c && e[24] == 0xf2 && e[42] == 0x40 && e[44] == 0x2d;
    if ((!old && !newer) ||
        !locate::MatchAt(dispatch,
                         locate::Parse("48 8B 07 ?? 8B ?? 48 8B CF FF 90 B8 00 00 00 84 C0 75 05 40 32 F6 EB 0F "
                                       "48 8B 07 ?? 8B ?? 48 8B CF FF 50 18 0F B6 F0"))) {
        error = "unexpected CTrigger::Evaluate dispatch";
        return false;
    }
    t.profiler = locate::RelTarget(e + 45, e + 49);
    t.scopeOk =
        locate::FindOne(img, "CTrigger::IsScopeOk",
                        "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 41 56 41 57 48 8D 6C 24 B9 48 81 EC A0 "
                        "00 00 00 4C 8B FA 4C 8B F1 48 8B 01 FF 50 70 48 8B F0 48 85 C0 0F 84 ?? ?? ?? ??",
                        error);
    if (!t.scopeOk)
        return false;

    // Use OR's unique ActualEvaluate slot to identify the shared "return zero" scope method.
    size_t count = 0;
    auto* slot = locate::FindPointer(img, t.orFn, &count);
    auto va = [&](uint8_t* p) { return img.pointerBase + (p - img.base); };
    if (count != 1 || slot[-1] != va(t.evaluate) || slot[(0xb8 - 0x18) / 8] != va(t.scopeOk) ||
        !locate::MatchAt(locate::RelTarget(t.scopeOk + 52, t.scopeOk + 56), locate::Parse("B0 01"))) {
        error = "unexpected OR vtable or scope test";
        return false;
    }
    uintptr_t zero = slot[(0x70 - 0x18) / 8];
    for (auto s : img.code)
        if (zero >= va(s.begin) && zero + 3 <= va(s.end)) {
            t.noScope = img.base + (zero - img.pointerBase);
            if (locate::MatchAt(t.noScope, locate::Parse("33 C0 C3")))
                return true;
        }
    error = "expected no-scope method on OR";
    return false;
}
} // namespace triggerdispatch
