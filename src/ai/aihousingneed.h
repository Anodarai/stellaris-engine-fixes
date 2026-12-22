#pragma once

// [ai_fixes] housing_need_minus_idle (re/ai.md, section 2.27): the AI's housing need for a colony
// leaves out the pops in jobs the AI counts as available (civilians, maintenance drones and the
// unemployment jobs: count_as_available_for_ai). CAIEconomicStrategy::CalcMiscNeedsExceptNavalCap
// sets it to housing usage * AI_PLANET_HOUSING_TARGET_BUFFER_FACTOR - free housing, whatever the
// colony's jobs, and every build estimate adds the housing it fulfils times AI_HOUSING_SCORE_MULT.
// So a colony full of idle pops kept asking for city districts (1000 housing, few jobs), which grew
// more idle pops. The arithmetic is here; the game is read through offsets the patterns give.

#include <cstdint>
#include <string>

#include "../core/locate.h"

namespace aihousingneed {

// CalcMiscNeedsExceptNavalCap(SMiscProductionNeeds* out, const CColony* colony): its first three
// instructions (5 + 5 + 7 bytes, none RIP-relative) move to the trampoline.
constexpr size_t kNeedsStolenBytes = 17;
// SMiscProductionNeeds::_NeededHousing, as the function's tail stores it (mov [r9+8],rdx).
constexpr size_t kNeededHousingOffset = 8;

struct Locations {
    uint8_t* needs = nullptr;      // CAIEconomicStrategy::CalcMiscNeedsExceptNavalCap
    uint8_t** jobDatabase = nullptr; // TPdxRef<CPopJob>::_pDatabase
    int32_t jobsData = 0;          // CColony::_Jobs._pData (TPdxRef<CPopJob> ids)
    int32_t jobsSize = 0;          // CColony::_Jobs._nSize
    int32_t workforce = 0;         // CPopJob::_Workforce (fixed point)
    int32_t jobType = 0;           // CPopJob::_pJobType
    int32_t availableForAi = 0;    // CJobType::_CountsAsAvailableForAI
};

inline bool Locate(const locate::Image& image, Locations& out, std::string& error) {
    const auto needs = locate::FindOne(
        image, "CAIEconomicStrategy::CalcMiscNeedsExceptNavalCap",
        "48 89 5C 24 08 48 89 7C 24 10 48 8B 82 ?? ?? ?? ?? 4C 8B D2 4C 8B C9 49 BB 09 E1 D1 C6 11 6B F1 29 "
        "48 85 C0 79 0F 4C 8D 80 B0 3C FF FF 49 8B C3 49 F7 E8 EB 0D 48 8D 88 50 C3 00 00 49 8B C3 48 F7 E9 "
        "48 8B 1D ?? ?? ?? ?? 33 FF",
        error);
    if (!needs)
        return false;
    // The tail: crime and the housing need, then the stores into the result.
    const auto tail = locate::Parse("48 03 D1 49 8B 82 ?? ?? ?? ?? 49 2B 92 ?? ?? ?? ?? 48 8B 5C 24 08 48 63 CF "
                                    "48 8B 7C 24 10 4C 69 C1 A0 86 01 00 49 89 41 10 49 8B C1 4D 89 01 "
                                    "49 89 51 08 41 C6 41 18 00 C3");
    if (!locate::MatchAt(needs + 0xF3, tail)) {
        error = "CalcMiscNeedsExceptNavalCap's tail is not where expected";
        return false;
    }
    const auto avail = locate::FindOne(
        image, "CColony::HasAvailablePopsForAI",
        "48 8B 51 ?? 48 63 41 ?? 4C 8D 1C 82 49 3B D3 74 ?? 4C 8B 15 ?? ?? ?? ?? 4C 8B 0D ?? ?? ?? ?? 90 "
        "4D 85 D2 74 ?? 44 8B 02 41 8B C0 25 FF FF FF 00 41 3B 42 20 73 ?? 8B C8 49 8B 42 18 48 03 C9 "
        "48 8B 44 C8 08 48 85 C0 74 ?? 44 39 40 10 74 ?? 49 8B C1 48 83 B8 ?? ?? ?? ?? 00 7E ?? "
        "48 8B 48 ?? 80 B9 ?? ?? ?? ?? 00 75 ?? 48 83 C2 04 49 3B D3 75 ?? 32 C0 C3 B0 01 C3",
        error);
    if (!avail)
        return false;
    Locations found;
    found.needs = needs;
    found.jobDatabase = reinterpret_cast<uint8_t**>(locate::RelTarget(avail + 0x14, avail + 0x18));
    found.jobsData = avail[3];
    found.jobsSize = avail[7];
    found.workforce = locate::Disp32(avail + 0x55);   // cmp qword [rax+workforce],0
    found.jobType = avail[0x5F];                      // mov rcx,[rax+jobType]
    found.availableForAi = locate::Disp32(avail + 0x62); // cmp byte [rcx+flag],0
    if (found.jobsSize != found.jobsData + 0xC || found.workforce <= 0x10 || found.workforce % 8 != 0 ||
        found.jobType < 0 || found.availableForAi <= 0) {
        error = "HasAvailablePopsForAI did not agree with the colony and job layout";
        return false;
    }
    out = found;
    return true;
}

// The housing need without the colony's available pops; never below zero when it was positive,
// so the need only shrinks. Values are the game's fixed point (100000 = 1).
inline int64_t NeedWithoutIdle(int64_t need, int64_t idleWorkforce) {
    if (need <= 0 || idleWorkforce <= 0)
        return need;
    return idleWorkforce >= need ? 0 : need - idleWorkforce;
}

} // namespace aihousingneed
