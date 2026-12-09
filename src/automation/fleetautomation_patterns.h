// Locations for the fleet automation settings (re/fleet_automation.md): the automation settings
// menu (CFleetViewEntry), the automation order (CAutomateFleetOrder) and what its target searches
// read. Offsets in the comments are Steam 4.6.1's. The menu keeps the checked toggles' keys in the
// order since 4.6.0; 4.5.x has neither the keys nor this menu's code, and the feature stays off.
// Countries, wars, systems, planets and fleet power come from the outliner Wars group's locators.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "../ai/ai_patterns.h"
#include "fleetautomation.h"
#include "../core/locate.h"
#include "../interface/outlinerwars/outlinerwars_patterns.h"

namespace fleetautomation {

struct Locations {
    // The settings menu.
    uint8_t* populateScience = nullptr; // CFleetViewEntry::PopulateScienceAutomation(entry, gui, fleet) (hooked)
    uint8_t* addToggle = nullptr;       // AddAutomationToggle(entry, gui, int type, CString* key, bool on, CString* tip)
    uint8_t* addSpecialProjects = nullptr; // AddSpecialProjectsToggle(entry, gui)
    uint8_t* toggleCtor = nullptr;      // CFleetAutomationToggleItem's constructor, both call it
    uint8_t* localize = nullptr;        // PdxLocalize(CString* out, const SView* key) -> CString*
    uint8_t* changeText = nullptr;      // CInstantTextBox::ChangeStringInternal<CString>(box, const CString*)
    uint8_t* destroyString = nullptr;   // CString's destructor
    size_t toggleLabel = 0;             // CFleetAutomationToggleItem: its label, CInstantTextBox*   +0x2b0
    uint8_t* commit = nullptr;          // CFleetViewEntry::CommitAutomationConfig(entry, config, bool) (hooked)
    size_t configActionCount = 0;       // the config: scripted actions' count        +0x14
    size_t configFlags = 0;             // the config: ushort flags                     +0x30
    size_t configByte = 0;              // the config: the byte the arkship's settings use  +0x32
    size_t configKeys = 0;              // the config: CPdxArray<CString> checked keys  +0x38

    // The automation order.
    size_t orderFlags = 0; // CAutomateFleetOrder: ushort flags (anomalies 0x4, dig sites 0x10)  +0x70
    size_t orderKeys = 0;  // CAutomateFleetOrder: CPdxArray<CString> checked keys (saved)    +0x58

    // The automate button: CAutomateFleetButton::IsPotential's vtable slot.
    uintptr_t* isPotentialSlot = nullptr;
    uint8_t* isPotential = nullptr;           // CAutomateFleetButton::IsPotential(button) (slot swapped)
    uint8_t* orderButtonIsPotential = nullptr; // CFleetOrderButton::IsPotential(button), its base check
    size_t buttonFleet = 0;                   // the button: uint32* fleet id            +0x10

    // Fleets and countries.
    uint8_t** fleetDb = nullptr;
    size_t fleetId = 0;    // CFleet: uint32 id        +0x30
    size_t fleetType = 0;  // CFleet: byte class (0 military, 3 science)   +0x1280
    size_t fleetOwner = 0; // CFleet: controller's id, the menu's country (owner is +4)  +0x448
    uint8_t** countryDb = nullptr;
    size_t countryId = 0;  // CCountry: uint32 id      +0x20

    // Finding a target.
    uint8_t* buildAutomateCall = nullptr; // TryStartSubOrder's call of BuildAutomateOrder(order, fleet) (redirected)
    uint8_t* buildScienceCall = nullptr;  // BuildAutomateOrder's call of BuildScienceOrder(order, fleet) (redirected)
    uint8_t* surveyCall = nullptr;        // BuildScienceOrder's call of ListSurveyTargetsSortedByPriority (redirected)
    uint8_t* siteValidCall = nullptr;     // FindDigSite's call of CArchaeologicalSite::IsValidAutomationTarget (redirected)
    size_t siteType = 0;                  // CArchaeologicalSite: its type             +0xe0
    size_t typeKey = 0;                   // CArchaeologicalSiteType: CString key        +0x10
    uint8_t** systemDb = nullptr;
    size_t systemId = 0;                  // CGalacticObject: uint32 id                  +0x8
    size_t systemOwner = 0;               // CGalacticObject: owner's id                 +0x1598
    uint8_t* calcDistance = nullptr;      // CGalacticMapCache::CalcDistance(int64* out, country, fleet, system)
    uint8_t* starPlanet = nullptr;        // CGalacticObject::GetStarPlanetObject(system) -> CPlanet*
    size_t planetValidSlot = 0;           // CPlanet's vtable: IsValid                   0x20
    uint8_t* gameNew = nullptr;           // operator new
    size_t orbitSize = 0;                 // COrbitPlanetFleetOrder's allocation          0x60
    uint8_t* orbitCtor = nullptr;         // COrbitPlanetFleetOrder::COrbitPlanetFleetOrder(this, CPlanet*)

    // Anomalies.
    size_t planetCarrier = 0;    // CPlanet: the sub-object whose vtable has HasAnomaly   +0x20
    size_t hasAnomalySlot = 0;   // its vtable: HasAnomaly(carrier, CCountry*)            0x1d0
    uint8_t* hasAnomaly = nullptr; // CPlanet::HasAnomaly, what that slot holds
    size_t carrierAnomaly = 0;   // the carrier: CAnomalyType*                              +0x560
    size_t anomalyLevel = 0;     // CAnomalyType: int level                                 +0x98
    size_t anomalyHasLevel = 0;  // CAnomalyType: bool, whether it has a level               +0xa8

    // Military fleets: whom to attack, and the way there.
    size_t countryType = 0;      // CCountry: CCountryType* (its key: typeKey, the database object's)  +0x2ee8
    uint8_t* getSystem = nullptr;   // CGalacticMapCache::GetSystem(fleet) -> CGalacticObject*
    uint8_t* getDistance = nullptr; // CGalacticMapCache::GetDistance(int64* out, country, system, system); <0: no route
    size_t followSize = 0;          // CFollowFleetOrder's allocation                     0x60
    uint8_t** nullOrder = nullptr;  // &TPdxNullObject<CFleetOrder>::_pInstance, its sub-order
    uint16_t followWord = 0;        // what the order's +0x10 starts as                    0x100
    uint32_t followType = 0;        // what its +0x18 starts as                            0x33a1
    uint8_t* followVtbl = nullptr;  // CFollowFleetOrder's vtable
    uint8_t* coordVtbl = nullptr;   // CCelestialCoordinate's vtable (the order's +0x30)
    size_t orderPossibleSlot = 0;   // CFleetOrder's vtable: IsPossible(order, fleet, 0)     0xa0

    // Army fleets: the aggressive stance's invasion check, and the order that lands armies.
    uint8_t* armyPower = nullptr;      // CFleet::CalcMilitaryPower(fleet, int64* out, int mode, bool)
    uint8_t** colonyDb = nullptr;
    size_t planetColony = 0;           // CPlanet: its colony's id                         +0xe0
    size_t colonyId = 0;               // CColony: uint32 id                               +0x10
    uint8_t* colonyStrength = nullptr; // CColony::CalcMilitaryStrength(colony, int64* out, CCountry* attacker)
    const int64_t* invadeRatio = nullptr; // the define the defence is multiplied by
    uint8_t invadeShift = 0;           // then shifted right by                             15
    uint8_t* landCtor = nullptr;       // CLandArmiesFleetOrder::CLandArmiesFleetOrder(this, CPlanet*)
    uint8_t* landVtbl = nullptr;
    size_t landSize = 0;               // its allocation (Clone's)                         0x50
    size_t landColony = 0;             // the land order: its colony's id                  +0x28

    // Army fleets split between planets and merged back (LocateArmyGroups).
    uint8_t* tryStart = nullptr;       // CAutomateFleetOrder::TryStartSubOrder(order, fleet)
    uint8_t* automateVtbl = nullptr;   // CAutomateFleetOrder's vtable
    size_t subOrder = 0;               // CFleetOrder: its sub-order                        +0x8
    size_t orderAbortSlot = 0;         // CFleetOrder's vtable: (order, fleet), before an unfinished one goes  0x50
    size_t fleetOrder = 0;             // CFleet: the current order                          +0x2c8
    uint8_t* addOrder = nullptr;       // CFleet::AddOrder(fleet, order, 0, front, 0)
    uint8_t** gameState = nullptr;     // &g_CurrentGameState
    uint8_t** nullFleetDesign = nullptr;
    uint8_t* createFleet = nullptr;    // CGameState::CreateNewFleet(state, design, CCountry*) -> CFleet*
    uint8_t* addShip = nullptr;        // CFleet::AddShip(fleet, ship, 0xf, 2), out of its old fleet
    uint8_t* copySplit = nullptr;      // CFleet::CopyFleetDataOnSplit(new, old)
    uint8_t* createName = nullptr;     // CFleet::CreateName(fleet)
    size_t mergeSize = 0;              // CMergeFleetOrder's allocation                      0x38
    uint32_t mergeType = 0;            // what its +0x18 starts as                           0x350a
    uint8_t* mergeVtbl = nullptr;
    size_t mergeTarget = 0, mergeCountry = 0, mergeByte = 0; // the fleet to join, its country, a flag  +0x28/+0x2c/+0x30
    uint8_t* canEmbark = nullptr;      // CArmy::CanEmbark(army)
    uint8_t* moveToOrbit = nullptr;    // CArmy::MoveToOrbit(army, bool retreat, 0)
    uint8_t** armyDb = nullptr;
    size_t armyId = 0;                 // CArmy: uint32 id                                   +0x10
    size_t armyOwner = 0;              // CArmy: owner's id                                  +0x16c
    size_t colonyCarrier = 0;          // CColony: its carrier: the planet's id, then a byte that is 0 for a planet  +0x10f8
    size_t colonyArmies = 0, colonyArmyCount = 0; // CColony: army ids on it              +0xd0/+0xdc
    size_t fleetShips = 0, fleetShipCount = 0;    // CFleet: ship ids                     +0x320/+0x32c
    uint8_t** shipDb = nullptr;
    size_t shipId = 0;                 // CShip: uint32 id                                   +0x18
    uint8_t* shipPower = nullptr;      // CShip::CalcMilitaryPower(ship, int64* out, bool), what the fleet's sums
    size_t shipArmy = 0;               // CShip: the army it carries                         +0xb28
    uint8_t* isLanding = nullptr;      // CShip::IsLandingArmy(ship)
    uint8_t* insertKeys = nullptr;     // CPdxArray<CString>::InsertAt(array, index, const CString* src, int count)

    // From the outliner Wars group's locators.
    outlinerwars::Locations ow;
};

constexpr size_t kPopulateStolenBytes = 15; // three `mov [rsp+N],reg`
constexpr size_t kCommitStolenBytes = 20;   // four `mov [rsp+N],reg`
constexpr uint16_t kAnomalyFlag = 0x4;      // CAutomateFleetOrder's flags: research anomalies
constexpr uint16_t kDigSiteFlag = 0x10;     //                                excavate dig sites

// CFleetViewEntry::PopulateScienceAutomation: its prologue (moved by the hook); `cmp byte
// [r8+class],3` (+48); then the owner (+62), the country database (+69) and its id (+113).
constexpr char kPopulateScience[] =
    "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 20 55 41 54 41 55 41 56 41 57 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? "
    "4D 8B F0 48 8B F2 48 8B F9 41 80 B8 ?? ?? ?? ?? 03 0F 85 ?? ?? ?? ?? 41 8B 80 ?? ?? ?? ?? 4C 8B 0D ?? ?? ?? ?? "
    "4D 85 C9 74 ?? 8B C8 81 E1 FF FF FF 00 41 3B 49 20 73 ?? 8B D1 48 03 D2 49 8B 49 18 48 8B 5C D1 08 48 85 DB "
    "74 ?? 39 43 ??";
// CFleetViewEntry::ShowFleetAutomationSettings: the scripted, science (+27) and construction toggles,
// then AddSpecialProjectsToggle (+73) for construction ships.
constexpr char kShowSettings[] =
    "4C 8B C7 49 8B D7 48 8B CB E8 ?? ?? ?? ?? 4C 8B C7 49 8B D7 48 8B CB 44 0F B6 E0 E8 ?? ?? ?? ?? 4C 8B C7 49 8B "
    "D7 48 8B CB E8 ?? ?? ?? ?? 45 84 F6 4C 8B 74 24 ?? 74 ?? 40 80 FD 03 74 ?? 45 84 E4 75 ?? 49 8B D7 48 8B CB E8";
// CFleetViewEntry::AddAutomationToggle: new item; then the item's constructor (checked by CallsWithin).
constexpr char kAddToggle[] =
    "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 30 49 8B D9 41 8B F8 48 8B F2 48 8B E9 B9 ?? ?? ?? ?? "
    "E8 ?? ?? ?? ?? 48 89 44 24 40 4C 8B 54 24 68";
// The toggle item's constructor: its label (+3) gets PdxLocalize(key) (+49) through
// ChangeStringInternal (+61); the localised string is destroyed (+71).
constexpr char kToggleLabel[] =
    "48 8B 9F ?? ?? ?? ?? 41 8B 45 20 49 83 7E 18 10 72 03 4D 8B 36 4C 89 75 ?? 89 45 ?? C6 45 ?? 00 0F 28 45 ?? "
    "66 0F 7F 45 ?? 48 8D 55 ?? 48 8D 4D ?? E8 ?? ?? ?? ?? 90 48 8B D0 48 8B CB E8 ?? ?? ?? ?? 90 48 8D 4D ?? E8";
constexpr size_t kToggleLabelSearch = 0x400;
// CFleetViewEntry::CommitAutomationConfig: nothing to commit when the config has no scripted
// actions (+54), no flags (+64) and no arkship byte (+70).
constexpr char kCommit[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 55 41 56 41 57 48 83 EC 20 4C 8B E9 41 0F B6 D8 "
    "48 8B 0D ?? ?? ?? ?? 48 8B F2 E8 ?? ?? ?? ?? 83 7E ?? 00 48 8B E8 75 ?? 66 83 7E ?? 00 75 ?? 80 7E ?? 00 0F 84";
// The config becomes an order: its flags (+4) into the order's (+8), its keys (count +24, data +28)
// into the order's keys (+47).
constexpr char kConfigToOrder[] =
    "41 0F B7 46 ?? 66 89 43 ?? 4C 89 7D ?? 48 89 75 ?? 48 89 75 ?? 45 8B 4E ?? 4D 8B 46 ?? 33 D2 48 8D 4D ?? E8 "
    "?? ?? ?? ?? 48 8D 55 ?? 48 8D 4B ?? E8";
// CAutomateFleetOrder::WriteMembers: the keys (count +2, array +9) under their token.
constexpr char kWriteKeys[] = "83 7D ?? 00 74 ?? 4C 8D 45 ?? BA 9F 3F 00 00 48 8B CB E8";
// 4.6.2 renumbered the token (0x3F9F -> 0x3FA0). Exact variants: masked, the form matches in 4.5.4.
constexpr char kWriteKeys462[] = "83 7D ?? 00 74 ?? 4C 8D 45 ?? BA A0 3F 00 00 48 8B CB E8";

// Whether the automation order keeps checked keys (4.6.0 and later).
inline bool HasCheckedKeys(const locate::Image& img) {
    return !locate::FindInCode(img, kWriteKeys, 1).empty() || !locate::FindInCode(img, kWriteKeys462, 1).empty();
}

// CAutomateFleetButton::IsPotential: CFleetOrderButton::IsPotential (+22), the fleet database (+35)
// and, from the button's fleet id (+57), the fleet (id +94).
constexpr char kIsPotential[] =
    "40 55 48 83 EC 50 48 8D 6C 24 20 48 89 5D 40 48 89 7D 50 48 8B D9 E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? "
    "4C 8B 0D ?? ?? ?? ?? 4C 8B 05 ?? ?? ?? ?? 4D 85 C9 74 ?? 48 8B 43 ?? 8B 10 8B C2 25 FF FF FF 00 41 3B 41 20 "
    "73 ?? 8B C8 48 03 C9 49 8B 41 18 48 8B 44 C8 08 48 85 C0 74 ?? 39 50 ?? 74 ?? 49 8B C0 8B 80 ?? ?? ?? ?? "
    "C1 E8 14";

// CAutomateFleetOrder::TryStartSubOrder: BuildAutomateOrder(order, fleet) (+38).
constexpr char kTryStart[] =
    "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 41 56 41 57 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 48 8B F2 48 "
    "8B F9 E8 ?? ?? ?? ?? 48 89 47 08";
// BuildAutomateOrder: `test byte [rbx+flags],0x3f` (+2), then BuildScienceOrder(order, fleet) (+12).
constexpr char kScienceCall[] =
    "F6 43 ?? 3F 74 ?? 49 8B D5 48 8B CB E8 ?? ?? ?? ?? 48 8B F8 48 8B 00 48 8B CF FF 50 38 84 C0 75";
// BuildScienceOrder: ListSurveyTargetsSortedByPriority(order, country, fleet, surveying, pairs) (+22).
constexpr char kSurveyCall[] =
    "4D 8B CF 4C 8B C6 48 8B D3 49 8B CE 48 8D 7C 24 40 48 89 7C 24 20 E8 ?? ?? ?? ?? 85 C0 7E";
// FindDigSite: the site's system (database +3, id +46, owner +71, the country's id +77), then
// CanExcavateOutsideBorders, CanNomadExcavateSite and IsValidAutomationTarget(site, fleet) (+123).
constexpr char kDigSite[] =
    "48 8B 3D ?? ?? ?? ?? 48 85 FF 74 ?? 8B 48 20 8B C1 25 FF FF FF 00 3B 47 20 73 ?? 48 03 C0 48 8B 7F 18 48 8B 7C "
    "C7 08 48 85 FF 74 ?? 39 4F ?? 74 ?? 48 8B 3D ?? ?? ?? ?? 48 8B 07 48 8B CF FF 50 08 84 C0 74 ?? 8B 87 ?? ?? ?? "
    "?? 3B 45 ?? 74 ?? 4C 8B C7 48 8B D5 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 75 ?? 48 8B D5 48 8B CE E8 ?? ?? "
    "?? ?? 84 C0 74 ?? 49 8B D4 48 8B CE E8 ?? ?? ?? ?? 84 C0 75";
// IsValidAutomationTarget: mov rax,[rcx+type] (+13).
constexpr char kSiteValid[] = "48 89 5C 24 08 57 48 83 EC 20 48 8B 81 ?? ?? ?? ??";
// CArchaeologicalSite::GetName (and a twin of another class): the type (+12), its key's text (+22).
constexpr char kSiteName[] =
    "40 53 48 83 EC 40 48 8B DA 48 8B 81 ?? ?? ?? ?? 8B 48 ?? 48 83 C0 ?? 48 83 78 18 10 72 03 48 8B 00";
// ListSurveyTargetsSortedByPriority: CalcDistance(&out, country, fleet, system) (+19).
constexpr char kCalcDistance[] = "33 FF 4D 8B CC 4C 8B 85 ?? ?? ?? ?? 49 8B D7 48 8D 4D 40 E8";
// The anomaly search in a system: the planet's carrier (+20) and HasAnomaly's slot (+32).
constexpr char kAnomalySlot[] =
    "48 8B 06 48 8B CE FF 50 20 84 C0 0F 84 ?? ?? ?? ?? 4C 8D 7E ?? 49 8B 07 49 8B D6 49 8B CF FF 90 ?? ?? ?? ?? "
    "84 C0 0F 84";
// CPlanet::HasAnomaly(carrier, country): the anomaly (+19), the country that may research it.
constexpr char kHasAnomaly[] =
    "48 89 5C 24 08 57 48 83 EC 20 48 8B D9 48 8B FA 48 8B 89 ?? ?? ?? ?? 48 8B 01 FF 50 08 84 C0 74 ?? 8B 47 20 39 "
    "83 ?? ?? ?? ?? 75";
// CAnomalyType::GetLevelsDiffName: whether it has a level (+36), the level (+58).
constexpr char kAnomalyLevel[] =
    "48 89 5C 24 08 57 48 81 EC A0 00 00 00 48 8B DA 44 8B 0D ?? ?? ?? ?? 41 8B C1 99 2B C2 D1 F8 33 FF 40 38 B9 ?? "
    "?? ?? ?? 74 ?? 4D 8B 80 ?? ?? ?? ?? 49 8B D0 48 C1 EA 20 2B 91 ?? ?? ?? ??";
// BuildOrderForSystem's exploration: the star (GetStarPlanetObject +24, IsValid's slot +40), then
// new (size +46, +50) and COrbitPlanetFleetOrder's constructor (+69).
constexpr char kOrbitOrder[] =
    "F6 46 ?? 01 74 ?? 49 8B D4 48 8B CD E8 ?? ?? ?? ?? 84 C0 75 ?? 49 8B CC E8 ?? ?? ?? ?? 48 8B D8 48 8B 10 48 8B "
    "C8 FF 52 ?? 84 C0 74 ?? B9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 89 84 24 ?? ?? ?? ?? 48 8B D3 48 8B C8 E8";

// CIsCountryTypeTrigger::ActualEvaluate: the scope's country (+10), then `cmp [rax+type],rcx`
// (+22). Seven other triggers have the same shape; this one's tooltip, the next function (+0x30),
// first calls the helper that loads "IS_COUNTRY_TYPE".
constexpr char kCountryTypeTrigger[] =
    "48 83 EC 28 4C 8B C1 48 8B CA E8 ?? ?? ?? ?? 49 8B 48 ?? 48 39 88 ?? ?? ?? ?? 0F 94 C0 48 83 C4 28 C3";
constexpr size_t kCountryTypeTooltip = 0x30;
// CGalacticMapCache::CalcDistance(out, country, fleet, system): GetSystem(fleet) (+30), then
// GetDistance(out, country, system, system) (+52).
constexpr char kCalcDistanceBody[] =
    "48 89 5C 24 10 48 89 74 24 20 57 48 83 EC 70 48 8B F9 4D 8B D1 49 8B C8 49 8B D8 4C 8B DA E8 ?? ?? ?? ?? "
    "4D 8B CA 48 8D 8C 24 ?? ?? ?? ?? 4C 8B C0 49 8B D3 E8";
// CAttackNeutralFleetOrderButton::CanClick builds the order "attack" makes, a CFollowFleetOrder
// with +0x58 = 1: its size (+1), new (+5), the null sub-order (+24), +0x10 (+36), +0x18 (+48), the
// vtable (+66), CCelestialCoordinate's (+83); then it asks IsPossible's slot (+139).
constexpr char kFollowOrder[] =
    "B9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B F0 48 89 84 24 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 89 48 08 66 C7 40 10 "
    "?? ?? C7 40 12 FF FF FF FF C7 40 18 ?? ?? ?? ?? C7 40 1C FF FF FF FF C6 40 20 00 48 8D 05 ?? ?? ?? ?? 48 89 06 "
    "C6 46 28 00 89 ?? 2C 48 8D 05 ?? ?? ?? ?? 48 89 46 30 0F 57 C0 0F 11 46 38 4C 89 ?? 40 4C 89 ?? 48 C7 46 50 "
    "FF FF FF FF 66 C7 46 54 00 00 66 C7 46 58 01 00 48 89 B4 24 ?? ?? ?? ?? 48 8B 06 4C 8B 88 ?? ?? ?? ??";
// What the follow order's fields hold (the offsets above are the pattern's): the target fleet's id,
// the attack flag, CCelestialCoordinate's span.
constexpr size_t kFollowTarget = 0x2c;
constexpr size_t kFollowAttack = 0x58;

// CAggressiveStanceFleetOrder::FindInvadeTarget, after IsValidInvadeTarget: the army fleet's
// CalcMilitaryPower(fleet, &out, 1, 1) (+17), the colony database (+28) and the planet's colony
// (+40, its id +79), CColony::CalcMilitaryStrength(colony, &out, country) (+97), times the define
// (+109) shifted right (+116); the planet is a target when the fleet's power is at least that.
constexpr char kInvadeCheck[] =
    "41 B1 01 41 B8 01 00 00 00 48 8D 54 24 ?? ?? 8B ?? E8 ?? ?? ?? ?? ?? 8B ?? 48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? "
    "44 8B ?? ?? ?? ?? ?? 41 8B C0 25 FF FF FF 00 3B 42 20 73 ?? 8B C8 48 03 C9 48 8B 42 18 48 8B 4C C8 08 48 85 C9 "
    "74 ?? 44 39 41 ?? 74 ?? 48 8B 0D ?? ?? ?? ?? ?? 8B ?? 48 8D 54 24 ?? E8 ?? ?? ?? ?? 48 8B 08 48 0F AF 0D ?? ?? "
    "?? ?? 48 C1 F9 ??";
// CLandArmiesFleetOrder's constructor after its prologue (6 bytes): the null sub-order (+3), the
// vtable (+17), +0x10 (+28), +0x18 (+40), the planet's colony id (+57) into the order (+63).
constexpr char kLandOrder[] =
    "48 8B 05 ?? ?? ?? ?? 48 8B D9 48 89 41 08 48 8D 05 ?? ?? ?? ?? 48 89 01 66 C7 41 10 ?? ?? C7 41 12 FF FF FF FF "
    "C7 41 18 ?? ?? ?? ?? C7 41 1C FF FF FF FF C6 41 20 00 8B 82 ?? ?? ?? ?? 89 41 ?? 48 83 C1 ?? E8";
constexpr size_t kLandOrderPrologue = 6;
// A Clone: new(size) (+4, +8), the copy constructor, then the class's vtable (+35). About 110 of
// them; the land order's is the one with its vtable.
constexpr char kClone[] =
    "48 8B D9 B9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B F8 48 89 44 24 ?? 48 8B D3 48 8B C8 E8 ?? ?? ?? ?? 48 8D 05";

// CShip::MoveToNewFleet (the upgrade's helper): CreateNewFleet(state, null design, country) (design
// +6, state +13, the call +17), AddShip(fleet, ship, 0xf, 2) (+40), CopyFleetDataOnSplit(new, old)
// (+51), then, with a ship in it (count +84), CreateName (+98).
constexpr char kSplitFleet[] =
    "4D 8B C6 48 8B 15 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B F0 41 B9 02 00 00 00 41 B0 0F 49 8B D5 "
    "48 8B C8 E8 ?? ?? ?? ?? 49 8B D7 48 8B CE E8 ?? ?? ?? ?? 49 8D 97 ?? ?? ?? ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 90 "
    "48 83 7C 24 ?? 00 75 ?? 83 BE ?? ?? ?? ?? 00 0F 84 ?? ?? ?? ?? 48 8B CE E8";
// Then it sends the new fleet back to the nearest one with a CMergeFleetOrder: its size (+1), new
// (+5), the country's id (+21) and the fleet's (+24), the null sub-order (+28), +0x18 (+52), the
// vtable (+70), the fleet to join (+79), the country (+82), a flag (+85), and AddOrder (+101).
constexpr char kMergeOrder[] =
    "B9 ?? 00 00 00 E8 ?? ?? ?? ?? 48 89 84 24 ?? ?? ?? ?? 41 8B 56 ?? 8B 4D ?? 4C 8B 05 ?? ?? ?? ?? 4C 89 40 08 66 "
    "C7 40 10 00 01 C7 40 12 FF FF FF FF C7 40 18 ?? ?? ?? ?? C7 40 1C FF FF FF FF C6 40 20 00 4C 8D 05 ?? ?? ?? ?? "
    "4C 89 00 89 48 ?? 89 50 ?? C6 40 ?? 00 4C 89 64 24 20 45 33 C9 48 8B D0 48 8B CE E8";
// CMoveArmyToOrbitCommand::Execute: CArmy::CanEmbark(army) (+3), then MoveToOrbit(army, retreat, 0) (+26).
constexpr char kEmbark[] = "48 8B CB E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 45 33 C0 0F B6 56 ?? 48 8B CB E8";
// CAutomateFleetOrder's constructor: the null sub-order (+3) into +8 (+12), the vtable (+16), the
// keys array (+55).
constexpr char kAutomateCtor[] =
    "48 8B 05 ?? ?? ?? ?? 33 D2 48 89 41 08 48 8D 05 ?? ?? ?? ?? 48 89 01 48 8D 05 ?? ?? ?? ?? 48 89 41 28 48 8D 05 "
    "?? ?? ?? ?? 48 89 41 40 48 8D 05 ?? ?? ?? ?? 48 89 41 58 48 8B C1 66 C7 41 10 00 01";
// CAutomateFleetOrder::TickOrder: a sub-order that is not done and must stop (slot +6) is told so
// (+26), and deleted once IsValid (+36) holds.
constexpr char kAbortSubOrder[] =
    "45 33 C0 41 FF 91 ?? ?? ?? ?? 84 C0 74 ?? 48 8B 4B 08 48 8B D7 48 8B 01 FF 50 ?? 48 8B 4B 08 48 8B 01 FF 50 ?? "
    "84 C0 74 ?? 48 8B 4B 08 48 85 C9 74 ?? 48 8B 01 BA 01 00 00 00 FF 10";
// CArmy::CanEmbarkNoRetreatCheck: the army's owner (+15), a country (id +54).
constexpr char kArmyOwner[] =
    "48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? 44 8B 83 ?? ?? ?? ?? 41 8B C0 25 FF FF FF 00 3B 42 20 73 ?? 8B C8 48 8B 42 "
    "18 48 03 C9 48 8B 4C C8 08 48 85 C9 74 ?? 44 39 41 20 74 ?? 48 8B 0D ?? ?? ?? ?? 48 8D 44 24 ?? 48 C7 44 24 28 "
    "00 00 00 00 45 33 C9";
// CColony::CalcMilitaryStrength: the carrier (+29); the armies (+120) and their count (+127).
constexpr char kColonyArmies[] =
    "48 89 5C 24 18 55 56 57 41 56 41 57 48 83 EC 20 4C 8B F1 48 C7 02 00 00 00 00 48 8B 89 ?? ?? ?? ?? 4D 8B F8 48 "
    "8B FA E8 ?? ?? ?? ?? 48 8D 54 24 ?? 48 8B C8 4C 8B 08 41 FF 51 ?? 4C 8B 05 ?? ?? ?? ?? 4D 85 C0 74 ?? 8B 10 8B "
    "C2 25 FF FF FF 00 41 3B 40 20 73 ?? 8B C8 49 8B 40 18 48 03 C9 48 8B 6C C8 08 48 85 ED 74 ?? 39 55 20 74 ?? 48 "
    "8B 2D ?? ?? ?? ?? 49 8B 9E ?? ?? ?? ?? 49 63 86 ?? ?? ?? ??";
// CFleet::CalcMilitaryPower at kFleetShipsAt, for transports: the ships' count (+3), the ships
// (+17), the ship database (+38) and id (+80), CShip::CalcMilitaryPower (+99), summed.
constexpr size_t kFleetShipsAt = 63;
constexpr char kFleetShips[] =
    "48 63 81 ?? ?? ?? ?? 33 FF 48 89 5C 24 ?? 48 8B 99 ?? ?? ?? ?? 48 89 6C 24 ?? 48 8D 2C 83 48 3B DD 74 ?? 48 8B "
    "0D ?? ?? ?? ?? 48 85 C9 74 ?? 8B 13 8B C2 25 FF FF FF 00 3B 41 20 73 ?? 48 8B 49 18 48 03 C0 48 8B 4C C1 08 48 "
    "85 C9 74 ?? 39 51 ?? 74 ?? 48 8B 0D ?? ?? ?? ?? 45 0F B6 C6 48 8D 54 24 ?? E8";
// CShip::CalcMilitaryPower at kShipArmyAt: the army database (+3), the ship's army (+15), its id (+54).
constexpr size_t kShipArmyAt = 104;
constexpr char kShipArmy[] =
    "48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? 44 8B 86 ?? ?? ?? ?? 41 8B C0 25 FF FF FF 00 3B 42 20 73 ?? 8B C8 48 8B 42 "
    "18 48 03 C9 48 8B 4C C8 08 48 85 C9 74 ?? 44 39 41 ?? 74 ?? 48 8B 0D ?? ?? ?? ?? 48 8B 41 08 48 83 C1 08 FF 50 "
    "08 84 C0 74";
// CLandArmiesFleetOrder::TickOrder and a twin: a ship that is not landing (CShip::IsLandingArmy
// +10) has its army (database +22, the ship's army +34) land.
constexpr char kLandingCheck[] =
    "48 8B 1D ?? ?? ?? ?? 48 8B CB E8 ?? ?? ?? ?? 84 C0 75 ?? 48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? 44 8B 83 ?? ?? ?? ?? "
    "41 8B C0";
// CFleet::AddOrder: the fleet's current order (+40).
constexpr char kAddOrder[] =
    "48 89 5C 24 08 48 89 6C 24 18 48 89 54 24 10 56 57 41 54 41 56 41 57 48 83 EC 50 41 0F B6 E9 48 8B F2 48 8B F9 "
    "4C 8D B1 ?? ?? ?? ?? 49 8B 0E 48 8B 01 FF 50 38";

namespace detail {

inline size_t U32(const uint8_t* p) { return static_cast<size_t>(static_cast<uint32_t>(locate::Disp32(p))); }
inline uint8_t* Call(uint8_t* e8) { return locate::RelTarget(e8 + 1, e8 + 5); }

} // namespace detail

inline bool LocateMenu(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    using detail::Call;
    using detail::U32;

    uint8_t* science = FindOne(img, "CFleetViewEntry::PopulateScienceAutomation", kPopulateScience, error);
    uint8_t* show = science ? FindOne(img, "CFleetViewEntry::ShowFleetAutomationSettings", kShowSettings, error)
                            : nullptr;
    if (!show)
        return false;
    if (Call(show + 27) != science) {
        error = "ShowFleetAutomationSettings: it calls another PopulateScienceAutomation";
        return false;
    }
    l.populateScience = science;
    l.fleetType = U32(science + 48);
    l.fleetOwner = U32(science + 62);
    l.countryDb = reinterpret_cast<uint8_t**>(RelTarget(science + 69, science + 73));
    l.countryId = science[113];
    l.addSpecialProjects = Call(show + 73);

    if (!(l.addToggle = FindOne(img, "CFleetViewEntry::AddAutomationToggle", kAddToggle, error)))
        return false;
    // Both add a CFleetAutomationToggleItem; the constructor is where its label is set.
    std::vector<uint8_t*> labels;
    for (uint8_t* p : FindInCode(img, kToggleLabel, 4)) {
        uint8_t* ctor = FunctionStart(img, p, true);
        if (ctor && p - ctor < static_cast<ptrdiff_t>(kToggleLabelSearch) && CallsWithin(img, l.addToggle, 0x60, ctor) &&
            CallsWithin(img, l.addSpecialProjects, 0x120, ctor))
            labels.push_back(p);
    }
    if (labels.size() != 1) {
        error = "CFleetAutomationToggleItem: its label not found in the constructor both toggles call";
        return false;
    }
    uint8_t* label = labels[0];
    l.toggleCtor = FunctionStart(img, label, true);
    l.toggleLabel = U32(label + 3);
    l.localize = Call(label + 49);
    l.changeText = Call(label + 61);
    l.destroyString = Call(label + 71);

    uint8_t* commit = FindOne(img, "CFleetViewEntry::CommitAutomationConfig", kCommit, error);
    uint8_t* convert = commit ? FindOne(img, "the automation config's order", kConfigToOrder, error) : nullptr;
    uint8_t* write = convert ? FindOneOf(img, "CAutomateFleetOrder::WriteMembers' keys", kWriteKeys, kWriteKeys462, error) : nullptr;
    if (!write)
        return false;
    l.commit = commit;
    l.configActionCount = commit[54];
    l.configFlags = commit[64];
    l.configByte = commit[70];
    l.configKeys = convert[28] - game::kArrayDataOffset;
    l.orderFlags = convert[8];
    l.orderKeys = convert[47];
    l.insertKeys = Call(convert + 35);
    if (convert[4] != l.configFlags || convert[24] != l.configKeys + game::kArrayCountOffset ||
        write[9] != l.orderKeys || write[2] != l.orderKeys + game::kArrayCountOffset ||
        l.configByte != l.configFlags + 2) {
        error = "the automation config and order: their offsets don't agree";
        return false;
    }
    return true;
}

inline bool LocateButton(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    uint8_t* potential = FindOne(img, "CAutomateFleetButton::IsPotential", kIsPotential, error);
    if (!potential)
        return false;
    size_t slots = 0;
    uintptr_t* slot = FindPointer(img, potential, &slots);
    if (slots != 1) {
        error = "CAutomateFleetButton::IsPotential: not in exactly one vtable";
        return false;
    }
    l.isPotential = potential;
    l.isPotentialSlot = slot;
    l.orderButtonIsPotential = detail::Call(potential + 22);
    l.fleetDb = reinterpret_cast<uint8_t**>(RelTarget(potential + 38, potential + 42));
    l.buttonFleet = potential[57];
    l.fleetId = potential[94];
    return true;
}

inline bool LocateTargets(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    using detail::Call;
    using detail::U32;

    uint8_t* tryStart = FindOne(img, "CAutomateFleetOrder::TryStartSubOrder", kTryStart, error);
    uint8_t* scienceCall = tryStart ? FindOne(img, "BuildAutomateOrder's science call", kScienceCall, error) : nullptr;
    uint8_t* surveyCall =
        scienceCall ? FindOne(img, "BuildScienceOrder's survey target call", kSurveyCall, error) : nullptr;
    uint8_t* dig = surveyCall ? FindOne(img, "CAutomateFleetOrder::FindDigSite", kDigSite, error) : nullptr;
    if (!dig)
        return false;
    l.tryStart = tryStart;
    l.buildAutomateCall = tryStart + 38;
    l.buildScienceCall = scienceCall + 12;
    l.surveyCall = surveyCall + 22;
    l.siteValidCall = dig + 123;
    uint8_t* buildAutomate = Call(l.buildAutomateCall);
    uint8_t* buildScience = Call(l.buildScienceCall);
    uint8_t* findDigSite = FunctionStart(img, dig, true);
    if (FunctionStart(img, scienceCall, true) != buildAutomate || FunctionStart(img, surveyCall, true) != buildScience ||
        !findDigSite || !CallsWithin(img, buildScience, 0x400, findDigSite) || scienceCall[2] != l.orderFlags) {
        error = "BuildAutomateOrder, BuildScienceOrder and FindDigSite don't call each other as expected";
        return false;
    }
    l.systemDb = reinterpret_cast<uint8_t**>(RelTarget(dig + 3, dig + 7));
    l.systemId = dig[46];
    l.systemOwner = U32(dig + 71);
    if (dig[77] != l.countryId) {
        error = "FindDigSite: the country's id differs";
        return false;
    }

    uint8_t* valid = Call(l.siteValidCall);
    if (!MatchAt(valid, Parse(kSiteValid))) {
        error = "CArchaeologicalSite::IsValidAutomationTarget: unexpected code";
        return false;
    }
    l.siteType = U32(valid + 13);
    // GetName and a twin read the same layout; both must agree on where the type's key is.
    l.typeKey = 0;
    for (uint8_t* p : FindInCode(img, kSiteName, 4)) {
        if (U32(p + 12) != l.siteType)
            continue;
        size_t key = p[22] - 0x10; // the text is the CString's buffer, at +0x10 in it
        if (l.typeKey && l.typeKey != key) {
            l.typeKey = 0;
            break;
        }
        l.typeKey = key;
    }
    if (!l.typeKey) {
        error = "CArchaeologicalSite::GetName: the type's key not found";
        return false;
    }

    uint8_t* distance = FindOne(img, "ListSurveyTargetsSortedByPriority's CalcDistance", kCalcDistance, error);
    uint8_t* orbit = distance ? FindOne(img, "BuildOrderForSystem's exploration order", kOrbitOrder, error) : nullptr;
    if (!orbit)
        return false;
    if (FunctionStart(img, distance, true) != Call(l.surveyCall) || orbit[2] != l.orderFlags) {
        error = "CalcDistance or the exploration order: not where expected";
        return false;
    }
    l.calcDistance = Call(distance + 19);
    l.starPlanet = Call(orbit + 24);
    l.planetValidSlot = orbit[40];
    l.orbitSize = U32(orbit + 46);
    l.gameNew = Call(orbit + 50);
    l.orbitCtor = Call(orbit + 69);
    return l.orbitSize >= 0x30 && l.orbitSize < 0x400;
}

inline bool LocateAnomalies(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    using detail::U32;
    uint8_t* slot = FindOne(img, "the automation's anomaly search", kAnomalySlot, error);
    uint8_t* has = slot ? FindOne(img, "CPlanet::HasAnomaly", kHasAnomaly, error) : nullptr;
    uint8_t* level = has ? FindOne(img, "CAnomalyType::GetLevelsDiffName", kAnomalyLevel, error) : nullptr;
    if (!level)
        return false;
    l.planetCarrier = slot[20];
    l.hasAnomalySlot = U32(slot + 32);
    l.hasAnomaly = has;
    l.carrierAnomaly = U32(has + 19);
    l.anomalyHasLevel = U32(level + 36);
    l.anomalyLevel = U32(level + 58);
    if (has[35] != l.countryId || l.planetCarrier != l.ow.planetCarrier || l.anomalyLevel >= l.anomalyHasLevel) {
        error = "the anomaly search: its offsets don't agree";
        return false;
    }
    return true;
}

// The NUL-terminated `text` in a data section, after a NUL (so not the end of a longer string).
inline uint8_t* FindDataString(const locate::Image& img, std::string_view text) {
    std::string hex = "00";
    char byte[4];
    for (char c : text) {
        snprintf(byte, sizeof(byte), " %02X", static_cast<unsigned char>(c));
        hex += byte;
    }
    hex += " 00";
    const locate::Pattern pat = locate::Parse(hex.c_str());
    for (const locate::Section& s : img.data) {
        auto hits = locate::FindAll(s.begin, s.end, pat, 2, 1);
        if (!hits.empty())
            return hits[0] + 1;
    }
    return nullptr;
}

// Whether the code in [begin, begin + size) has a RIP-relative `lea reg,[target]`.
inline bool LoadsAddress(const uint8_t* begin, size_t size, const uint8_t* target) {
    for (const uint8_t* p = begin; p + 7 <= begin + size; ++p) {
        if ((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D && (p[2] & 0xC7) == 0x05 &&
            locate::RelTarget(p + 3, p + 7) == target)
            return true;
    }
    return false;
}

inline bool LocateMilitary(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    using detail::Call;
    using detail::U32;

    // The country's type: the one is_country_type trigger whose tooltip says IS_COUNTRY_TYPE.
    const uint8_t* text = FindDataString(img, "IS_COUNTRY_TYPE");
    l.countryType = 0;
    int found = 0;
    for (uint8_t* p : FindInCode(img, kCountryTypeTrigger, 16)) {
        uint8_t* tooltip = p + kCountryTypeTooltip;
        uint8_t* helper = nullptr;
        for (uint8_t* q = tooltip; q < tooltip + 0x40 && !helper; ++q) {
            if (*q == 0xE8)
                helper = Call(q);
        }
        if (text && helper && LoadsAddress(helper, 0x200, text)) {
            l.countryType = U32(p + 22);
            ++found;
        }
    }
    if (found != 1) {
        error = "CIsCountryTypeTrigger: the country's type not found";
        return false;
    }

    if (!MatchAt(l.calcDistance, Parse(kCalcDistanceBody))) {
        error = "CGalacticMapCache::CalcDistance: unexpected code";
        return false;
    }
    l.getSystem = Call(l.calcDistance + 30);
    l.getDistance = Call(l.calcDistance + 52);

    uint8_t* follow = FindOne(img, "the attack order (CFollowFleetOrder)", kFollowOrder, error);
    if (!follow)
        return false;
    l.followSize = U32(follow + 1);
    l.nullOrder = reinterpret_cast<uint8_t**>(RelTarget(follow + 24, follow + 28));
    memcpy(&l.followWord, follow + 36, sizeof(l.followWord));
    memcpy(&l.followType, follow + 48, sizeof(l.followType));
    l.followVtbl = RelTarget(follow + 66, follow + 70);
    l.coordVtbl = RelTarget(follow + 83, follow + 87);
    l.orderPossibleSlot = U32(follow + 139);
    if (Call(follow + 5) != l.gameNew || l.followSize < kFollowAttack + 2 || l.followSize > 0x400 ||
        l.orderPossibleSlot % 8 || l.orderPossibleSlot > 0x400) {
        error = "the attack order: its allocation or IsPossible's slot is unexpected";
        return false;
    }
    return true;
}

inline bool LocateArmies(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    using detail::Call;
    using detail::U32;

    uint8_t* check = FindOne(img, "CAggressiveStanceFleetOrder::FindInvadeTarget's strength check", kInvadeCheck, error);
    uint8_t* land = check ? FindOne(img, "CLandArmiesFleetOrder's constructor", kLandOrder, error) : nullptr;
    if (!land)
        return false;
    l.armyPower = Call(check + 17);
    l.colonyDb = reinterpret_cast<uint8_t**>(RelTarget(check + 28, check + 32));
    l.planetColony = U32(check + 40);
    l.colonyId = check[79];
    l.colonyStrength = Call(check + 97);
    l.invadeRatio = reinterpret_cast<const int64_t*>(RelTarget(check + 109, check + 113));
    l.invadeShift = check[116];

    l.landCtor = land - kLandOrderPrologue;
    l.landVtbl = RelTarget(land + 17, land + 21);
    l.landColony = land[63];
    if (reinterpret_cast<uint8_t**>(RelTarget(land + 3, land + 7)) != l.nullOrder || U32(land + 57) != l.planetColony ||
        memcmp(land + 28, &l.followWord, 2) != 0 || l.invadeShift == 0 || l.invadeShift > 32) {
        error = "the land order and the invasion check: their offsets don't agree";
        return false;
    }
    int clones = 0;
    for (uint8_t* p : FindInCode(img, kClone, 256)) {
        if (RelTarget(p + 35, p + 39) != l.landVtbl)
            continue;
        if (Call(p + 8) != l.gameNew) {
            error = "CLandArmiesFleetOrder::Clone: another allocator";
            return false;
        }
        l.landSize = U32(p + 4);
        ++clones;
    }
    if (clones != 1 || l.landSize < 0x30 || l.landSize > 0x400) {
        error = "CLandArmiesFleetOrder::Clone: its size not found";
        return false;
    }
    return true;
}

inline bool LocateArmyGroups(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    using detail::Call;
    using detail::U32;

    uint8_t* split = FindOne(img, "CShip::MoveToNewFleet's new fleet", kSplitFleet, error);
    uint8_t* merge = split ? FindOne(img, "CShip::MoveToNewFleet's merge order", kMergeOrder, error) : nullptr;
    uint8_t* embark = merge ? FindOne(img, "CMoveArmyToOrbitCommand::Execute's embark", kEmbark, error) : nullptr;
    uint8_t* ctor = embark ? FindOne(img, "CAutomateFleetOrder's constructor", kAutomateCtor, error) : nullptr;
    uint8_t* abort = ctor ? FindOne(img, "CAutomateFleetOrder::TickOrder's sub-order end", kAbortSubOrder, error) : nullptr;
    uint8_t* owner = abort ? FindOne(img, "CArmy::CanEmbarkNoRetreatCheck's owner", kArmyOwner, error) : nullptr;
    if (!owner)
        return false;
    l.nullFleetDesign = reinterpret_cast<uint8_t**>(RelTarget(split + 6, split + 10));
    l.gameState = reinterpret_cast<uint8_t**>(RelTarget(split + 13, split + 17));
    l.createFleet = Call(split + 17);
    l.addShip = Call(split + 40);
    l.copySplit = Call(split + 51);
    l.fleetShipCount = U32(split + 84);
    l.createName = Call(split + 98);

    l.mergeSize = U32(merge + 1);
    l.mergeType = static_cast<uint32_t>(U32(merge + 52));
    l.mergeVtbl = RelTarget(merge + 70, merge + 74);
    l.mergeTarget = merge[79];
    l.mergeCountry = merge[82];
    l.mergeByte = merge[85];
    l.addOrder = Call(merge + 101);

    l.canEmbark = Call(embark + 3);
    l.moveToOrbit = Call(embark + 26);
    l.subOrder = ctor[12];
    l.automateVtbl = RelTarget(ctor + 16, ctor + 20);
    l.orderAbortSlot = abort[26];
    l.armyOwner = U32(owner + 15);

    if (Call(merge + 5) != l.gameNew || merge[21] != l.countryId || merge[24] != l.fleetId ||
        reinterpret_cast<uint8_t**>(RelTarget(merge + 28, merge + 32)) != l.nullOrder ||
        reinterpret_cast<uint8_t**>(RelTarget(ctor + 3, ctor + 7)) != l.nullOrder || ctor[55] != l.orderKeys ||
        abort[17] != l.subOrder || abort[36] != 0x38 || U32(abort + 6) != l.orderPossibleSlot + 8 ||
        owner[54] != l.countryId || (l.ow.gameState && l.ow.gameState != l.gameState) ||
        l.mergeSize < l.mergeByte + 1 || l.mergeSize > 0x400 || l.orderAbortSlot % 8) {
        error = "the split, merge and embark code: their offsets don't agree";
        return false;
    }

    const Pattern colony = Parse(kColonyArmies);
    const Pattern ships = Parse(kFleetShips);
    if (!MatchAt(l.colonyStrength, colony) || !MatchAt(l.armyPower + kFleetShipsAt, ships)) {
        error = "CColony::CalcMilitaryStrength or CFleet::CalcMilitaryPower: unexpected code";
        return false;
    }
    l.colonyCarrier = U32(l.colonyStrength + 29);
    l.colonyArmies = U32(l.colonyStrength + 120);
    l.colonyArmyCount = U32(l.colonyStrength + 127);
    uint8_t* fs = l.armyPower + kFleetShipsAt;
    l.fleetShips = U32(fs + 17);
    l.shipDb = reinterpret_cast<uint8_t**>(RelTarget(fs + 38, fs + 42));
    l.shipId = fs[80];
    l.shipPower = Call(fs + 99);
    uint8_t* sa = l.shipPower + kShipArmyAt;
    if (U32(fs + 3) != l.fleetShipCount || !MatchAt(sa, Parse(kShipArmy)) || !MatchAt(l.addOrder, Parse(kAddOrder))) {
        error = "CShip::CalcMilitaryPower or CFleet::AddOrder: unexpected code";
        return false;
    }
    l.armyDb = reinterpret_cast<uint8_t**>(RelTarget(sa + 3, sa + 7));
    l.shipArmy = U32(sa + 15);
    l.armyId = sa[54];
    l.fleetOrder = U32(l.addOrder + 40);

    if (!(l.ow.invaded = FindOne(img, "CPlanet::IsBeingInvaded", outlinerwars::kInvaded, error)))
        return false;
    l.isLanding = nullptr;
    for (uint8_t* p : FindInCode(img, kLandingCheck, 4)) {
        if (reinterpret_cast<uint8_t**>(RelTarget(p + 22, p + 26)) != l.armyDb || U32(p + 34) != l.shipArmy)
            continue;
        if (l.isLanding && l.isLanding != Call(p + 10)) {
            l.isLanding = nullptr;
            break;
        }
        l.isLanding = Call(p + 10);
    }
    if (!l.isLanding) {
        error = "CShip::IsLandingArmy not found";
        return false;
    }
    return true;
}

// `knownAi`: [ai_fixes]' locations when its opportunist fix ran first and rewrote the code read
// for the wars (outlinerwars::LocateWars).
// --- The options panel (re/fleet_automation.md, "The options panel") ------------------------------
// With the UI mod's GUI types, the detail toggles go into a panel beside the settings window, built
// the way AddAutomationToggle builds an item, but added to the panel's list. The menu's item array
// still lists them, so the config, the defaults and the reset treat them as the game's own.

struct PanelLocations {
    size_t itemSize = 0;          // CFleetAutomationToggleItem's allocation          0x2f0
    uint8_t* itemNew = nullptr;   // operator new
    uint8_t* itemCtor = nullptr;  // its constructor (item, gui, type, key, on, tooltip)
    size_t menuWindow = 0;        // CFleetViewEntry: the settings window, CContainerWindow*  +0x928
    size_t menuList = 0;          // CFleetViewEntry: its CSmoothListbox* ("automation_list")  +0x930
    size_t menuItems = 0;         // CFleetViewEntry: CPdxArray<item*>, what the config reads  +0x950
    size_t listAddSlot = 0;       // CSmoothListbox's vtable: AddItem(list, item, 0)             0x20
    uint8_t* insertItem = nullptr; // CPdxArray<T*>::InsertAtEmplace(array, index, T* const*)
    size_t listClearSlot = 0;     // CSmoothListbox's vtable: removes (and deletes) its items     0xd0
    size_t listHead = 0;          // CSmoothListbox: its first node {item, ?, next}               +0x100
    size_t nodeNext = 0;          //                  a node's next                               +0x10
    size_t itemDirty = 0;         //                  the byte set on each item before a refresh  +9
    size_t listRefreshSlot = 0;   // CSmoothListbox's vtable: lays the items out                 0x100
    uint8_t* createWindow = nullptr; // CContainerWindow::CreateContainerWindow(parent, CString* type, CString* name)
    size_t windowChildren = 0;    // CContainerWindow: CPdxArray of its child windows             +0x870
    uint8_t* stayHidden = nullptr; // NGuiUtil::SetStayHiddenIfNeeded<CContainerWindow>(window, bool hide)
    size_t guiTypes = 0;          // CGui: the GUI types; vtable +8 finds one by name, or null    +0x110
    // The Automate button's shift and ctrl clicks, which the panel's Apply to all does together.
    uint8_t* collectKeys = nullptr; // CFleetViewEntry::CollectCheckedKeys(entry, CPdxArray<CString>* out) -> out
    uint8_t* postDefault = nullptr; // CFleetViewEntry::PostGroupDefault(entry, CPdxArray<CString>* keys); frees keys
    uint8_t* buildConfig = nullptr; // CFleetViewEntry::BuildAutomationConfigFromMenu(entry, SMenuAutomationConfig* out)
    uint8_t* configDtor = nullptr;  // SMenuAutomationConfig::~SMenuAutomationConfig(config)
};
constexpr size_t kConfigBytes = 0x100; // an SMenuAutomationConfig fits (0x48 on 4.6.1)
constexpr size_t kKeysBytes = 0x40;    // a CPdxArray<CString> fits (0x18)

// AddAutomationToggle, whole: new (size +33, call +37), the item's constructor (+80), the list
// (+96) and its AddItem slot (+112), the item array (+116) and its InsertAtEmplace (+128).
constexpr char kAddToggleBody[] =
    "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 30 49 8B D9 41 8B F8 48 8B F2 48 8B E9 B9 ?? ?? ?? ?? "
    "E8 ?? ?? ?? ?? 48 89 44 24 40 4C 8B 54 24 68 4C 89 54 24 28 44 0F B6 54 24 60 44 88 54 24 20 4C 8B CB 44 8B C7 "
    "48 8B D6 48 8B C8 E8 ?? ?? ?? ?? 48 8B D8 48 89 44 24 40 48 8B 8D ?? ?? ?? ?? 4C 8B 09 45 33 C0 48 8B D0 41 FF "
    "51 ?? 48 8D 8D ?? ?? ?? ?? 4C 8D 44 24 40 8B 51 14 E8";
// ShowFleetAutomationSettings: the settings window (+12) is shown only for the same fleet while not
// hidden (+0x41).
constexpr char kMenuWindow[] = "48 3B F7 0F 85 ?? ?? ?? ?? 48 8B 83 ?? ?? ?? ?? 80 78 41 00 0F 85";
// ...then its list (+3) is cleared (slot +19), and the item array's count (+37) set to 0.
constexpr char kMenuClear[] = "48 8B 8B ?? ?? ?? ?? 4C 8B B8 ?? ?? ?? ?? 48 8B 01 FF 90 ?? ?? ?? ?? 48 8D 8B ?? ?? ?? ?? "
                              "E8 ?? ?? ?? ?? C7 83 ?? ?? ?? ?? 00 00 00 00";
// ...and after the toggles, each item in the list (head +10) gets a byte set (+38; next +49), and
// the list (+58) is laid out (slot +67); then, with no scripted groups (+73) and no items (count
// +82), the window (+92) is hidden through SetStayHiddenIfNeeded (+105).
constexpr char kMenuRefresh[] =
    "48 8B 8B ?? ?? ?? ?? 48 8B 81 ?? ?? ?? ?? 48 85 C0 74 ?? 41 B8 ?? 00 00 00 0F 1F 40 00 48 8B 08 48 85 C9 48 8D "
    "51 ?? 49 0F 44 D0 C6 02 01 48 8B 40 ?? 48 85 C0 75 ?? 48 8B 8B ?? ?? ?? ?? 48 8B 01 FF 90 ?? ?? ?? ?? 83 BB "
    "?? ?? ?? ?? 00 75 ?? 83 BB ?? ?? ?? ?? 00 75 ?? 48 8B 8B ?? ?? ?? ?? B2 01 48 83 C4 20 5F 5E 5B E9";
// CContainerWindow::CreateContainerWindow: the CGui makes the window (+50); the child windows
// (+77).
constexpr char kCreateWindow[] =
    "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 20 48 8B E9 49 8B D8 48 8B 89 ?? ?? ?? ?? 4C 8B 8D "
    "?? ?? ?? ?? 48 8B 01 4C 8B 85 ?? ?? ?? ?? FF 50 58 48 8B D3 48 89 44 24 30 48 8B C8 4C 8B 00 41 FF 90 30 02 00 "
    "00 48 8D 8D";
// CGui::GetGuiType(gui, name): lea rbx,[rcx+types] (+13); call [rax+8].
constexpr char kGetGuiTypes[] =
    "48 89 5C 24 10 57 48 83 EC 40 48 8D 99 ?? ?? ?? ?? 48 8B FA 48 8B 03 48 8B CB FF 50 08 48 85 C0 0F 85";

// The Automate button's click (a lambda of CFleetViewEntry's constructor): with shift (input slot
// 0x28), CollectCheckedKeys (+52) and PostGroupDefault (+63); then BuildAutomationConfigFromMenu
// (+88) and CommitAutomationConfig (+104) for every fleet of the group with ctrl (slot 0x38).
constexpr char kAutomateClick[] =
    "48 89 5C 24 10 57 48 81 EC ?? ?? ?? ?? 48 8B 79 08 48 8B 05 ?? ?? ?? ?? 48 8B 98 ?? ?? ?? ?? 48 8B 03 48 8B CB "
    "FF 50 28 84 C0 74 ?? 48 8D 54 24 ?? 48 8B CF E8 ?? ?? ?? ?? 48 8B D0 48 8B CF E8 ?? ?? ?? ?? 48 8B 03 48 8B CB "
    "FF 50 38 0F B6 D8 48 8D 54 24 ?? 48 8B CF E8 ?? ?? ?? ?? 90 44 0F B6 C3 48 8B D0 48 8B CF E8";
// SMenuAutomationConfig's destructor: the keys at +0x38 (+23), the actions at +0x18 (+59).
constexpr char kConfigDtor[] =
    "48 89 5C 24 08 57 48 83 EC 20 48 8D 05 ?? ?? ?? ?? 48 8B D9 48 89 41 38 48 83 C1 38 E8 ?? ?? ?? ?? 48 8B 4B 40 "
    "48 85 C9 74 ?? E8 ?? ?? ?? ?? 48 C7 43 40 00 00 00 00 48 8D 4B 18 E8";

// The panel's GUI types, from the UI mod (stellaris-engine-fixes/mods/sef_fleet_automation_text).
constexpr char kPanelType[] = "sef_fleet_automation_options"; // a window with "automation_list" and "sef_close"
constexpr char kCogType[] = "sef_fleet_automation_cog";       // a window with the button "sef_cog"
// CContainerWindow's vtable: a child button by name (CString*), and a child smooth list box (the
// entry's constructor finds "automation_list" so). A miss gives a stand-in, not null.
constexpr size_t kWindowButtonSlot = 0xc0;
constexpr size_t kWindowSmoothListSlot = 0x170;
constexpr char kApplyAllButton[] = "sef_apply_all"; // optional, in kPanelType

inline bool LocatePanel(const locate::Image& img, const Locations& l, PanelLocations& p, std::string& error) {
    using namespace locate;
    using detail::Call;
    using detail::U32;
    uint8_t* add = FindOne(img, "AddAutomationToggle's body", kAddToggleBody, error);
    uint8_t* window = add ? FindOne(img, "the settings window", kMenuWindow, error) : nullptr;
    uint8_t* clear = window ? FindOne(img, "the settings list's clearing", kMenuClear, error) : nullptr;
    uint8_t* refresh = clear ? FindOne(img, "the settings list's refresh", kMenuRefresh, error) : nullptr;
    uint8_t* create = refresh ? FindOne(img, "CContainerWindow::CreateContainerWindow", kCreateWindow, error) : nullptr;
    uint8_t* types = create ? FindOne(img, "CGui::GetGuiType", kGetGuiTypes, error) : nullptr;
    uint8_t* click = types ? FindOne(img, "the Automate button's click", kAutomateClick, error) : nullptr;
    uint8_t* dtor = click ? FindOne(img, "SMenuAutomationConfig's destructor", kConfigDtor, error) : nullptr;
    if (!dtor)
        return false;
    p.collectKeys = Call(click + 52);
    p.postDefault = Call(click + 63);
    p.buildConfig = Call(click + 88);
    p.configDtor = dtor;
    if (Call(click + 104) != l.commit || dtor[23] != l.configKeys) {
        error = "the Automate button's click: not the commit and config located";
        return false;
    }
    p.itemSize = U32(add + 33);
    p.itemNew = Call(add + 37);
    p.itemCtor = Call(add + 80);
    p.menuList = U32(add + 96);
    p.listAddSlot = add[112];
    p.menuItems = U32(add + 116);
    p.insertItem = Call(add + 128);
    p.menuWindow = U32(window + 12);
    p.listClearSlot = U32(clear + 19);
    p.listHead = U32(refresh + 10);
    p.itemDirty = refresh[38];
    p.nodeNext = refresh[49];
    p.listRefreshSlot = U32(refresh + 67);
    p.createWindow = create;
    p.windowChildren = U32(create + 77);
    p.stayHidden = RelTarget(refresh + 106, refresh + 110);
    p.guiTypes = U32(types + 13);
    if (add != l.addToggle || p.itemCtor != l.toggleCtor || U32(clear + 3) != p.menuList ||
        U32(clear + 37) != p.menuItems + game::kArrayCountOffset || U32(refresh + 3) != p.menuList ||
        U32(refresh + 58) != p.menuList || U32(refresh + 92) != p.menuWindow ||
        U32(refresh + 82) != p.menuItems + game::kArrayCountOffset || p.menuList != p.menuWindow + 8 ||
        p.itemSize < 0x100 || p.itemSize > 0x1000 || !outlinerwars::detail::InCode(img, p.stayHidden) ||
        !outlinerwars::detail::InCode(img, p.insertItem) || p.guiTypes > 0x1000 || p.windowChildren > 0x1000) {
        error = "the settings window, its list and its items: the offsets don't agree";
        return false;
    }
    return true;
}

inline bool Locate(const locate::Image& img, Locations& l, std::string& error,
                   const locate::AiFixLocations* knownAi = nullptr) {
    if (!LocateMenu(img, l, error) || !LocateButton(img, l, error) || !LocateTargets(img, l, error))
        return false;
    if (!outlinerwars::LocateWars(img, l.ow, error, knownAi) || !outlinerwars::LocateSystems(img, l.ow, error))
        return false;
    if (!(l.ow.militaryPower = locate::FindOne(img, "CFleet::GetMilitaryPower", outlinerwars::kMilitaryPower, error)))
        return false;
    if (l.ow.countryId != l.countryId || l.ow.systemOwner != l.systemOwner) {
        error = "the Wars group's country and system offsets differ from the automation's";
        return false;
    }
    return LocateAnomalies(img, l, error) && LocateMilitary(img, l, error) && LocateArmies(img, l, error) &&
           LocateArmyGroups(img, l, error);
}

} // namespace fleetautomation
