// Patterns and locators for design_upkeep_once and per-frame GUI caches (latest_design_cache,
// ui_power_cache, fleet_upgrade_cache, cursor_path_cache, tooltip_cache).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "../core/locate.h"
#include "speed_patterns.h"

namespace locate {

struct DesignUpkeepLocations {
    uint8_t* calcUpkeep = nullptr;      // CShipGrowthStageEconomicUnit::CalcUpkeepResource (hooked, 15 stolen)
    uint8_t* applyGlobalMult = nullptr; // CEconomicUnitBase::ApplyGlobalMultModifiers<Upkeep> (hooked, 15 stolen)
    uint8_t* applyPerResMult = nullptr; // CEconomicUnitBase::ApplyPerResourceMultModifiers<Upkeep> (hooked, 15 stolen)
    uint8_t* globalReturn = nullptr;    // return address of GlobalMult call inside CalcUpkeepResource
    uint8_t* resourceReturn = nullptr;  // return address of PerResourceMult call inside CalcUpkeepResource
};

constexpr size_t kUpkeepStolenBytes = 15;
constexpr size_t kApplyGlobalStolenBytes = 15;
constexpr size_t kApplyPerResStolenBytes = 15;

// The pair of multiplier calls inside CalcUpkeepResource:
// +25: E8 <ApplyGlobalMult> (return at +30), +67: E8 <ApplyPerResMult> (return at +72).
constexpr char kUpkeepMultSites[] =
    "48 8D 85 ?? ?? ?? ?? 48 89 44 24 20 4D 8B CF 4C 8D 44 24 50 48 8B D6 E8 ?? ?? ?? ?? "
    "4C 89 64 24 30 48 8D 85 ?? ?? ?? ?? 48 89 44 24 28 4C 89 7C 24 20 4C 8B 8D ?? ?? ?? ?? "
    "4C 8D 44 24 50 48 8B D6 E8 ?? ?? ?? ??";

// CShipGrowthStageEconomicUnit::CalcUpkeepResource prologue (15 stolen bytes: 5+5+1+1+1+2).
constexpr char kCalcUpkeepPrologue[] =
    "48 89 5C 24 20 4C 89 44 24 18 55 56 57 41 54 41 55 41 56 41 57";

// Both Apply*MultModifiers<Upkeep> start with 20 bytes of mov [rsp+N], reg (15+ stolen).
constexpr char kApplyMultPrologue[] = "?? 89 ?? 24 20 4C 89 44 24 18 48 89 54 24 10 48 89 4C 24 08";

inline bool LocateDesignUpkeep(const Image& img, DesignUpkeepLocations& out, std::string& error) {
    auto hits = FindInCode(img, kUpkeepMultSites, 8);
    Pattern progPat = Parse(kCalcUpkeepPrologue);
    Pattern multPat = Parse(kApplyMultPrologue);
    uint8_t* matchedSite = nullptr;
    uint8_t* matchedFn = nullptr;
    uint8_t* glob = nullptr;
    uint8_t* res = nullptr;
    for (uint8_t* h : hits) {
        uint8_t* fn = FunctionStart(img, h, true);
        if (!fn || !MatchAt(fn, progPat))
            continue;
        uint8_t* g = RelTarget(h + 24, h + 28);
        uint8_t* r = RelTarget(h + 66, h + 70);
        if (!MatchAt(g, multPat) || !MatchAt(r, multPat))
            continue;
        if (!matchedSite) {
            // CShipGrowthStageEconomicUnit::CalcUpkeepResource is the lowest-RVA instantiation.
            matchedSite = h;
            matchedFn = fn;
            glob = g;
            res = r;
            break;
        }
    }
    if (!matchedSite) {
        error = "CalcUpkeepResource: not found";
        return false;
    }
    out.calcUpkeep = matchedFn;
    out.applyGlobalMult = glob;
    out.applyPerResMult = res;
    out.globalReturn = matchedSite + 28;
    out.resourceReturn = matchedSite + 70;
    return true;
}

struct GuiCacheLocations {
    uint8_t* idlerUpdate = nullptr;      // CInGameIdler::Update (hooked, 15 stolen)
    uint8_t* sessionUpdate = nullptr;    // CSession::Update (hooked, 16 stolen)
    uint8_t* latestDesign = nullptr;     // CCountry::GetLatestShipDesign (optional 4.5.4+, hooked, 15 stolen)
    uint8_t* calcMilPower = nullptr;     // CFleet::CalcMilitaryPower (hooked, 16 stolen if fleet_power_arithmetic off)
    uint8_t* canAffordUpgrade = nullptr; // NFleetUtil::CanAffordUpgrade (hooked, 15 stolen)
    uint8_t* upgradeBtnReturn = nullptr; // return address inside CFleetActionUpgradeButton::IsValid
    uint8_t* calcCanMoveTo = nullptr;    // CFleetMovementManager::CalcCanMoveTo (hooked, 15 stolen)
    uint8_t* cursorReturn = nullptr;     // return address inside CInGameIdler::UpdateCursor
    uint8_t* hoverReturn = nullptr;      // return address inside CGalacticObjectMapIcon::UpdateHoverIndicator (optional)
    uint8_t* ttHandlerSite = nullptr;    // 6-byte `call qword ptr [rax + slot*8]` in CTooltipManager::Update
    size_t ttHandlerSlot = 0;
    uint8_t* ttBuildSite = nullptr;      // 6-byte `call qword ptr [rax + slot*8]` in CTooltipManager::Update
    size_t ttBuildSlot = 0;
    uint8_t* stringAssign = nullptr;     // CString::Assign (from LocateLexer)
};

constexpr size_t kIdlerUpdateStolen = 15;
constexpr size_t kSessionUpdateStolen = 16;
constexpr size_t kLatestDesignStolen = 15;
constexpr size_t kGuiMilPowerStolen = 16;
constexpr size_t kCanAffordUpgradeStolen = 15;
constexpr size_t kCalcCanMoveToStolen = 15;

// CInGameIdler::Update: `48 8B C4` (3) + `48 89 58 10` (4) + `55 56 57` (3) + `41 54 41 55 41 56` (6) -> 16 bytes!
constexpr size_t kIdlerUpdateHookStolen = 16;

constexpr char kGuiIdlerUpdate[] =
    "48 8B C4 48 89 58 10 55 56 57 41 54 41 55 41 56 41 57 48 8D 68 ?? 48 81 EC ?? ?? ?? ?? "
    "0F 29 70 B8 0F 29 78 A8 48 8B F1 48 8D 05 ?? ?? ?? ?? 48 89 45 ?? 0F B6 05 ?? ?? ?? ??";

// CSession::Update: `48 89 5C 24 08` (5) + `57` (1) + `48 81 EC 20 01 00 00` (7) + `48 8B F9` (3) = 16 bytes!
constexpr char kGuiSessionUpdate[] =
    "48 89 5C 24 08 57 48 81 EC 20 01 00 00 48 8B F9 80 B9 ?? ?? ?? ?? 00 74 36 C6 81 ?? ?? ?? ?? 00 "
    "48 8B 59 10 48 85 DB 74 1E";

// CCountry::GetLatestShipDesign (4.5.4–4.6.1): 15 bytes of mov [rsp+N], reg.
constexpr char kGuiLatestDesign[] =
    "44 89 4C 24 20 4C 89 44 24 18 48 89 54 24 10 55 53 56 57 41 54 41 55 41 56 41 57 "
    "48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? 45 8B E1 4C 8B E9 C7 02 FF FF FF FF 45 33 DB 44 89 5A 04 41 8B DB";

// CFleet::CalcMilitaryPower: `40 56` (2) + `57` (1) + `41 56` (2) + `48 83 EC 20` (4) + `44 8B 91 xx xx xx xx` (7) = 16.
constexpr char kGuiCalcMilPower[] =
    "40 56 57 41 56 48 83 EC 20 44 8B 91 ?? ?? ?? ?? 45 0F B6 F1 41 8B C2 48 8B F2 D1 E8 A8 01 "
    "0F 84 ?? ?? ?? ?? 80 B9 ?? ?? ?? ?? 0A 0F 85 ?? ?? ?? ?? 41 C1 EA 09 41 F6 C2 01";

// CFleetActionUpgradeButton::IsValid call to NFleetUtil::CanAffordUpgrade (+16 E8, return at +21).
constexpr char kGuiUpgradeBtnSite[] =
    "80 7D 30 00 0F 84 ?? ?? ?? ?? 48 8B D7 48 8B CB E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? B0 01 E9 ?? ?? ?? ??";

// NFleetUtil::CanAffordUpgrade prologue: 5 + 3 + 8 = 16 bytes (or 15: 5+1+1+1+2+2+2+2 = 16).
constexpr size_t kCanAffordUpgradeHookStolen = 16;
constexpr char kGuiCanAffordPrologue[] = "48 89 54 24 10 55 56 57 41 54 41 55 41 56 41 57";

// CInGameIdler::UpdateCursor call to CFleetMovementManager::CalcCanMoveTo (+19 E8, return at +24).
constexpr char kGuiCursorSite[] =
    "8B 15 ?? ?? ?? ?? 45 33 C9 45 33 C0 48 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 75 18 45 84 F6 74 0C";

// CGalacticObjectMapIcon::UpdateHoverIndicator call to CalcCanMoveTo (+19 E8, return at +24).
constexpr char kGuiHoverSite[] =
    "8B 15 ?? ?? ?? ?? 45 33 C9 45 33 C0 49 8D 8D ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 0F 85 ?? ?? ?? ?? 49 8B 04 24 8B 40 08";

// CFleetMovementManager::CalcCanMoveTo prologue: 15 bytes of mov [rsp+N], reg.
constexpr char kGuiCalcCanMovePrologue[] = "48 89 5C 24 08 48 89 74 24 18 48 89 7C 24 20";

// CTooltipManager::Update: +17 is 6-byte `FF 90 <disp32>` (GetToolTipHandler).
constexpr char kGuiTooltipHandler[] =
    "4D 85 FF 74 1D 41 38 47 08 75 17 49 8B 07 49 8B CF FF 90 ?? ?? ?? ?? 48 8B C8 4D 8B 67 38";

// CTooltipManager::Update: +20 is 6-byte `FF 90 <disp32>` (BuildToolTip).
constexpr char kGuiTooltipBuild[] =
    "48 8B 0D ?? ?? ?? ?? 48 8B 01 4C 8D 05 ?? ?? ?? ?? 49 8B D7 FF 90 ?? ?? ?? ?? 84 C0 0F 85";

inline bool LocateGuiCaches(const Image& img, GuiCacheLocations& out, std::string& error) {
    LexerLocations lexer;
    if (!LocateLexer(img, lexer, error))
        return false;
    out.stringAssign = lexer.assign;

    out.idlerUpdate = FindOne(img, "CInGameIdler::Update", kGuiIdlerUpdate, error);
    if (!out.idlerUpdate)
        return false;
    out.sessionUpdate = FindOne(img, "CSession::Update", kGuiSessionUpdate, error);
    if (!out.sessionUpdate)
        return false;
    out.calcMilPower = FindOne(img, "CFleet::CalcMilitaryPower", kGuiCalcMilPower, error);
    if (!out.calcMilPower)
        return false;

    uint8_t* upgSite = FindOne(img, "CFleetActionUpgradeButton::IsValid", kGuiUpgradeBtnSite, error);
    if (!upgSite)
        return false;
    out.upgradeBtnReturn = upgSite + 21;
    out.canAffordUpgrade = RelTarget(upgSite + 17, upgSite + 21);
    if (!MatchAt(out.canAffordUpgrade, Parse(kGuiCanAffordPrologue))) {
        error = "NFleetUtil::CanAffordUpgrade: unexpected prologue";
        return false;
    }

    uint8_t* curSite = FindOne(img, "CInGameIdler::UpdateCursor CalcCanMoveTo", kGuiCursorSite, error);
    if (!curSite)
        return false;
    out.cursorReturn = curSite + 24;
    out.calcCanMoveTo = RelTarget(curSite + 20, curSite + 24);
    if (!MatchAt(out.calcCanMoveTo, Parse(kGuiCalcCanMovePrologue))) {
        error = "CFleetMovementManager::CalcCanMoveTo: unexpected prologue";
        return false;
    }

    std::string ignored;
    if (uint8_t* hovSite = FindOne(img, "UpdateHoverIndicator CalcCanMoveTo", kGuiHoverSite, ignored)) {
        if (RelTarget(hovSite + 20, hovSite + 24) == out.calcCanMoveTo)
            out.hoverReturn = hovSite + 24;
    }

    out.latestDesign = FindOne(img, "CCountry::GetLatestShipDesign", kGuiLatestDesign, ignored);

    uint8_t* ttH = FindOne(img, "CTooltipManager GetToolTipHandler", kGuiTooltipHandler, error);
    if (!ttH)
        return false;
    uint8_t* ttB = FindOne(img, "CTooltipManager BuildToolTip", kGuiTooltipBuild, error);
    if (!ttB)
        return false;
    out.ttHandlerSite = ttH + 17;
    out.ttHandlerSlot = static_cast<size_t>(Disp32(ttH + 19)) / 8;
    out.ttBuildSite = ttB + 20;
    out.ttBuildSlot = static_cast<size_t>(Disp32(ttB + 22)) / 8;
    return true;
}

} // namespace locate
