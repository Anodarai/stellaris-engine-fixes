#pragma once
#include "tick_patterns.h"

namespace combatwork {
inline uint8_t* Callee(uint8_t* call) {
    return locate::RelTarget(call + 1, call + 5);
}

// Only dereference a derived address after checking the containing code section.
inline bool CodeMatches(const locate::Image& img, uint8_t* p, const char* text) {
    auto pat = locate::Parse(text);
    for (auto s : img.code)
        if (p >= s.begin && p < s.end && size_t(s.end - p) >= pat.size())
            return locate::MatchAt(p, pat);
    return false;
}

struct Targets {
    uint8_t* parallelCall = nullptr;
    uint32_t initialType = 0;
};

// Steam 4.6.1 BuildPotentialTargetsData +BB01B0. Match the descriptor construction,
// the two initializers, append, and the serial route to the same worker as the tasks.
inline bool LocateTargets(const locate::Image& img, Targets& out, std::string& error) {
    auto* setup = locate::FindOne(img, "targeting descriptor",
                                  "48 8D 45 B8 48 89 45 50 0F 10 45 18 0F 11 45 58 48 8B 05 ?? ?? ?? ?? "
                                  "8B 55 CC 48 89 45 18 48 C7 45 20 01 00 00 00 89 55 28",
                                  error);
    if (!setup)
        return false;
    auto* build = locate::FunctionStart(img, setup, true);
    if (!build || setup - build != 0xffd ||
        !CodeMatches(img, build + 0x400, "C7 44 18 38 FF FF FF FF 8B 4D CC FF C1 89 4D CC 3B CE") ||
        !CodeMatches(img, build + 0x4a0, "48 63 C8 48 C1 E1 06 48 8B 45 D8 48 C7 44 01 38 ?? ?? 00 00 4C 89 3C 01") ||
        !CodeMatches(img, build + 0x90a, "48 63 75 CC 89 75 F0 89 74 24 34 8B 45 C8 3B F0") ||
        !CodeMatches(img, setup + 107, "89 45 30 C7 45 34 01 00 00 00 48 8D 55 50 48 8D 4D 18 E8 ?? ?? ?? ?? 90 E8")) {
        error = "targeting initializers, append or parallel descriptor changed";
        return false;
    }
    out.initialType = static_cast<uint32_t>(locate::Disp32(build + 0x4b0));
    out.parallelCall = setup + 125;
    auto* parallel = Callee(out.parallelCall);
    if (!CodeMatches(img, parallel,
                     "48 89 5C 24 08 48 89 74 24 10 4C 89 4C 24 20 4C 89 44 24 18 55 57 41 54 41 56 41 57 "
                     "48 8D AC 24 20 FE FF FF 48 81 EC E0 02 00 00 4C 8B FA 48 8B F1 8B 79 10 8B 59 0C 3B FB") ||
        !CodeMatches(img, parallel + 0xcc, "8B 46 0C 89 85 A0 01 00 00 0F 10 06") ||
        !CodeMatches(img, parallel + 0x2c1,
                     "3B DF 74 3A 49 8D 47 08 48 89 85 20 02 00 00 E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? "
                     "89 58 10 89 9D 28 02 00 00 4C 8D 85 28 02 00 00 48 8D 8D 20 02 00 00 E8")) {
        error = "unexpected target loop range or callback";
        return false;
    }
    auto* worker = Callee(parallel + 0x2f4);
    if (!CodeMatches(img, worker + 0x1c,
                     "4C 8B 21 49 63 10 48 C1 E2 06 49 8B 0C 24 4C 8B B1 80 00 00 00 4C 8B B9 98 00 00 00 "
                     "4C 03 F2 4C 03 FA 48 8B 15 ?? ?? ?? ?? 48 85 D2 74 2A 45 8B 46 38 41 8B C0 25 FF FF FF 00") ||
        !CodeMatches(img, worker + 0x116,
                     "49 89 0E 48 8B 48 10 66 44 0F 44 C7 49 89 4E 10 66 44 0B C3 48 8B 48 18 49 89 4E 18 "
                     "48 8B 48 20 49 89 4E 20 8B 48 28 41 89 4E 28 0F B6 48 2C 41 88 4E 2C 48 8D 4C 24 20 "
                     "0F B6 40 2D 41 88 46 2D 48 8B 42 30 49 89 46 30 8B 42 38 48 8B D5 41 89 46 38 "
                     "E8 ?? ?? ?? ?? 4C 8D 5C 24 60 49 8B 5B 30 49 8B 6B 38 0F 10 00 49 8B 73 40 41 0F 11 07 "
                     "0F 10 48 10 41 0F 11 4F 10 0F 10 40 20 41 0F 11 47 20 0F 10 48 30 41 0F 11 4F 30")) {
        error = "unexpected targeting worker input or output layout";
        return false;
    }
    return true;
}

struct ControllerSites {
    uint8_t* buildCall = nullptr;
    uint8_t* settingsCall = nullptr;
    uint8_t** idler = nullptr;
    size_t multiplayer = 0;
};

inline bool LocateControllers(const locate::Image& img, const locate::TickLocations& ticks, ControllerSites& out,
                              std::string& error) {
    locate::TickPhaseCalls phases;
    locate::FleetLoopCall loop;
    if (!ticks.turnTick || !ticks.renderFrame || !locate::LocateTickPhases(ticks, phases, error) ||
        !locate::LocateFleetLoop(img, phases, loop, error))
        return false;
    // The country pair is in rcx,rdx. Fleet flags are combined with ax after the call.
    auto* p =
        locate::FindOne(img, "target controller settings",
                        "48 8B 82 ?? ?? 00 00 8B 80 ?? ?? 00 00 89 45 08 48 8B 4D 00 E8 ?? ?? ?? ?? "
                        "48 8B 8B ?? ?? 00 00 80 E1 C0 F6 D9 66 1B C9 66 83 E1 08 66 0B C1 66 89 44 24 30 66 09 45 E8",
                        error);
    if (!p)
        return false;
    auto* settings = Callee(p + 20);
    if (locate::FunctionStart(img, p, true) != Callee(loop.targetsCall) ||
        !(CodeMatches(img, settings, "48 89 5C 24 18 48 89 6C 24 20 56 57 41 56 48 83 EC 20 48 8B FA 48 8B F1") ||
          CodeMatches(img, settings,
                      "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 48 8B FA 48 8B F1"))) {
        error = "controller settings outside the expected fleet loop or unexpected callee";
        return false;
    }
    out = {loop.targetsCall, p + 20,
           reinterpret_cast<uint8_t**>(locate::RelTarget(ticks.renderFrame + 29, ticks.renderFrame + 33)),
           ticks.idlerMultiplayer};
    return true;
}

struct BypassSites {
    uint8_t* searchCall = nullptr;
    uint8_t* contains[2] = {};
};

inline bool LocateBypasses(const locate::Image& img, BypassSites& out, std::string& error) {
    // ValidateAdjacency checks the active connection, then both endpoints in the same country's
    // usable array. Only redirect the latter two. Its country displacement changes in 4.6.2.
    auto* p =
        locate::FindOne(img, "bypass adjacency checks",
                        "48 8D 4B 38 48 8D 54 24 50 E8 ?? ?? ?? ?? 84 C0 74 3A 8B 43 08 48 8D 54 24 58 49 8B 1C 24 "
                        "89 44 24 58 48 8D 8B ?? ?? 00 00 E8 ?? ?? ?? ?? 84 C0 74 1A 48 8D 54 24 58 44 89 7C 24 58 "
                        "48 8D 8B ?? ?? 00 00 E8 ?? ?? ?? ?? 84 C0 75 29",
                        error);
    if (!p)
        return false;
    auto* validator = locate::FunctionStart(img, p, true);
    auto* contains = Callee(p + 9);
    if (!validator || locate::Disp32(p + 37) != locate::Disp32(p + 63) || Callee(p + 41) != contains ||
        Callee(p + 67) != contains ||
        !CodeMatches(img, contains,
                     "48 83 EC 08 4C 8B 51 08 4C 8B DA 4C 63 49 14 4D 8B C2 48 89 3C 24 49 8B C2 4B 8D 3C 8A "
                     "4D 85 C9 7E 33 48 89 5C 24 10 8B 1A 0F 1F 80 00 00 00 00 49 8B D1 48 D1 EA 4C 2B CA "
                     "41 39 1C 90 4B 8D 0C 88 4C 8B CA 4C 0F 42 C1 49 8B C0 48 85 D2 75 E0 48 8B 5C 24 10 "
                     "48 3B C7 48 8B 3C 24 74 19 8B 08 41 39 0B 72 12 49 2B C2 48 C1 F8 02 83 F8 FF 0F 95 C0 "
                     "48 83 C4 08 C3 B8 FF FF FF FF 3B C0 0F 95 C0 48 83 C4 08 C3")) {
        error = "bypass array or ContainsSorted mismatch";
        return false;
    }
    // Four similar GetBypassPathInfoInternal calls. Only one Find invokes this validator.
    auto calls =
        locate::FindInCode(img,
                           "48 89 45 1F 4C 89 55 CF 48 89 5C 24 30 4C 89 7C 24 28 48 8D 45 CF 48 89 44 24 20 "
                           "4C 8D 4D 1F 4C 8B C6 49 8B D6 48 8D 4D 0F E8 ?? ?? ?? ?? B9 FF FF 00 00 66 39 4D 17",
                           5);
    int matches = 0;
    for (auto* site : calls) {
        auto* find = Callee(site + 41);
        if (CodeMatches(img, find,
                        "4C 89 4C 24 20 4C 89 44 24 18 48 89 4C 24 08 55 53 56 57 41 54 41 55 "
                        "41 56 41 57 48 81 EC B8 00 00 00 48 8D 6C 24 40 0F 29 75 60") &&
            locate::CallsWithin(img, find, 0x900, validator)) {
            out.searchCall = site + 41;
            ++matches;
        }
    }
    if (matches != 1 || calls.size() == 5) {
        error = "could not isolate the country bypass search";
        return false;
    }
    out.contains[0] = p + 41;
    out.contains[1] = p + 67;
    return true;
}
} // namespace combatwork
