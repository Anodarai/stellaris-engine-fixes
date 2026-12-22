#pragma once

// [ai_fixes] planet_automation: AI empires run the game's own planet automation (the player's
// "Planet Automation" toggle: common/colony_automation*, the colony's designation decides what it
// builds) on every colony, beside their own build plan. CCountry::HandlePlanetAutomation, the
// country's monthly pass, returns at once for a country without human players
// (`cmp dword [country+_HumanIds._nSize],0 / jz`), and each AI colony's
// CColonyAutomationManager::_IsEnabled stays false. The AI plan orders at most one building or
// zone a week for the whole empire (re/ai.md 2.1); automation tries one item on every enabled
// colony each month. Every AI colony already carries the country's default automation settings
// (ApplyDefaultAutomationSettings), so only the flag and the gate are in the way.
//
// The fix: the gate's jz becomes NOPs, and a jump hook on the function's start returns before the
// original for a country without human players, as the gate did, unless the country is an AI
// empire of type "default"; for those it sets _IsEnabled on each controlled colony first. Human
// countries take the original path unchanged.

#include <cstdint>
#include <string>

#include "../core/locate.h"

namespace aiplanetautomation {

// CCountry::HandlePlanetAutomation from its start through the gate and the HumanAI cheat check.
// 4.6.x: push rbp; push r14; push r15; sub rsp,..; lea rbp,.. (18 bytes moved to the trampoline).
constexpr char kStart46[] =
    "40 55 41 56 41 57 48 81 EC ?? ?? ?? ?? 48 8D 6C 24 ?? 48 89 9D ?? ?? ?? ?? 48 89 B5 ?? ?? ?? ?? "
    "48 89 BD ?? ?? ?? ?? 48 8B D9 83 B9 ?? ?? ?? ?? 00 0F 84 ?? ?? ?? ?? 80 3D ?? ?? ?? ?? 00 0F 85 ?? ?? ?? ?? "
    "48 8B";
constexpr size_t kStolen46 = 18;
constexpr size_t kGate46 = 0x2A; // cmp dword [rcx+humans],0; the jz follows at +7
// 4.5.x: push rbp; sub rsp,..; lea rbp,.. (14 bytes).
constexpr char kStart45[] =
    "40 55 48 81 EC ?? ?? ?? ?? 48 8D 6C 24 ?? 48 89 9D ?? ?? ?? ?? 48 89 B5 ?? ?? ?? ?? 48 89 BD ?? ?? ?? ?? "
    "4C 89 B5 ?? ?? ?? ?? 48 8B D9 83 B9 ?? ?? ?? ?? 00 0F 84 ?? ?? ?? ?? 80 3D ?? ?? ?? ?? 00 0F 85 ?? ?? ?? ?? "
    "48 8B";
constexpr size_t kStolen45 = 14;
constexpr size_t kGate45 = 0x2D;
constexpr size_t kGateJzSize = 6;

// The loop over the controlled colonies: the array's data and size, the colony database's lookup
// (id at +0x10) and `cmp byte [colony+_AutomationManager._IsEnabled],0 / jz`.
constexpr char kColonyLoop[] =
    "48 8B BB ?? ?? ?? ?? 48 63 83 ?? ?? ?? ?? 4C 8D 34 87 49 3B FE 0F 84 ?? ?? ?? ?? 4C 8B 0D ?? ?? ?? ?? "
    "4C 8B 05 ?? ?? ?? ?? 8B 07 4D 85 C9 74 ?? 8B C8 81 E1 FF FF FF 00 41 3B 49 20 73 ?? 8B D1 48 03 D2 "
    "49 8B 49 18 48 8B 5C D1 08 48 85 DB 74 ?? 39 43 10 74 ?? 49 8B D8 80 BB ?? ?? ?? ?? 00 0F 84";
constexpr size_t kLoopSpan = 0x400; // the loop starts within this many bytes of the function

// CCountry::_pCountryType -> TGameDatabaseObject<CCountryType>::_Key, a CString (GOG 4.5.2 PDB).
constexpr size_t kTypeKey = 0x10;

struct Locations {
    uint8_t* function = nullptr;   // CCountry::HandlePlanetAutomation
    size_t stolen = 0;             // whole instructions moved to the trampoline
    uint8_t* gateJz = nullptr;     // the jz of the human-player gate (6 bytes)
    int32_t humans = 0;            // CCountry::_HumanIds._nSize
    int32_t coloniesData = 0;      // CCountry::_ControlledColonies._pData (TPdxRef<CColony> ids)
    int32_t coloniesSize = 0;      // CCountry::_ControlledColonies._nSize
    uint8_t** colonyDatabase = nullptr; // TPdxRef<CColony>::_pDatabase
    int32_t enabled = 0;           // CColony::_AutomationManager._IsEnabled
};

inline bool Locate(const locate::Image& image, Locations& out, std::string& error) {
    using namespace locate;
    Locations found;
    const std::vector<uint8_t*> a = FindInCode(image, kStart46, 2);
    const std::vector<uint8_t*> b = FindInCode(image, kStart45, 2);
    size_t gate = 0;
    if (a.size() == 1 && b.empty()) {
        found.function = a[0];
        found.stolen = kStolen46;
        gate = kGate46;
    } else if (b.size() == 1 && a.empty()) {
        found.function = b[0];
        found.stolen = kStolen45;
        gate = kGate45;
    } else {
        error = "CCountry::HandlePlanetAutomation: " + std::to_string(a.size()) + "+" + std::to_string(b.size()) +
                " matches, want 1";
        return false;
    }
    if (FunctionStart(image, found.function + gate) != found.function) {
        error = "CCountry::HandlePlanetAutomation: the gate is not in the matched function";
        return false;
    }
    found.humans = Disp32(found.function + gate + 2);
    found.gateJz = found.function + gate + 7;

    const Pattern loop = Parse(kColonyLoop);
    uint8_t* at = nullptr;
    for (uint8_t* p = found.function + gate; p < found.function + kLoopSpan; ++p) {
        if (MatchAt(p, loop)) {
            if (at) {
                error = "CCountry::HandlePlanetAutomation: two colony loops";
                return false;
            }
            at = p;
        }
    }
    if (!at) {
        error = "CCountry::HandlePlanetAutomation: the colony loop not found";
        return false;
    }
    found.coloniesData = Disp32(at + 3);
    found.coloniesSize = Disp32(at + 10);
    found.colonyDatabase = reinterpret_cast<uint8_t**>(RelTarget(at + 0x1E, at + 0x22));
    found.enabled = Disp32(at + 0x5B);
    if (found.coloniesSize != found.coloniesData + 0xC || found.humans <= 0 || found.enabled <= 0x40 ||
        found.coloniesData <= 0 || !found.colonyDatabase) {
        error = "CCountry::HandlePlanetAutomation: the country and colony layout did not agree";
        return false;
    }
    out = found;
    return true;
}

} // namespace aiplanetautomation
