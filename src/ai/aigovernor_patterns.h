#pragma once

// Pattern locators for [ai_fixes] economic_governor (4.5.2-4.6.2 Steam and GOG):
//   1. CTechnologyStatus::GetTechToResearch: GetAIWeight call + GetWeightedRandomInternal call.
//   2. CCountryAI::UpdateUpkeepBudget: prologue offsets + UpdateInternalUpkeepCache call, plus
//      CEconomyCountryModule offsets from CCountry::HandlePlanetAutomation.
//   3. CAIEconomicStrategy::UpdatePlanetDesignations::<lambda_3>: designation score call (r15 = CColonyType*).

#include <cstdint>
#include <string>
#include <vector>

#include "../core/locate.h"

namespace aigovernor {

// TGameDatabaseObject<T>::_Key CString offset (CTechnology, CColonyType, CCountryType).
constexpr size_t kDatabaseObjectKey = 0x10;
// CTechnologyStatus::_Country offset (verified 4.5.2-4.6.2: mov rax,[r14+0x10]; mov ecx,[rax+0x20]).
constexpr size_t kTechStatusCountry = 0x10;

// 1. CTechnologyStatus::GetTechToResearch: inner loop calling CanQueueResearch, GetAIWeight (+46),
//    and clamping to 0x8000; followed by the GetWeightedRandomInternal call (+26).
constexpr char kTechWeightLoop[] =
    "45 33 C0 49 8B D7 48 8B 8D C0 01 00 00 E8 ?? ?? ?? ?? 84 C0 75 04 33 C9 EB 2D "
    "4C 8B CB 4D 8B C7 48 8D 95 D8 01 00 00 48 8B 8D C0 01 00 00 E8 ?? ?? ?? ?? "
    "B9 00 80 00 00 48 39 8D D8 01 00 00 48 0F 4D 8D D8 01 00 00";
constexpr size_t kTechWeightCallOff = 46;

constexpr char kTechPickCall[] =
    "8B 85 D0 01 00 00 99 41 F7 FE 44 8B CA 44 8B 85 D0 01 00 00 49 8B D4 41 8B CE E8 ?? ?? ?? ?? EB 1B";
constexpr size_t kTechPickCallOff = 26;

// 2. CCountryAI::UpdateUpkeepBudget:
//    4.5.2-4.6.1 keeps `this` in rbx (48 8B D9; 48 63 B3 <size>; 44 8B 83 <owner>);
//    4.6.2 keeps `this` in r12 (4C 8B E1; 49 63 B4 24 ... -> actually 49 63 B4? No: 49 63 74 24 / 49 63 B4).
//    Let's match both variants explicitly!
constexpr char kUpkeepPrologue45[] =
    "48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 81 EC 38 02 00 00 48 8D 6C 24 20 "
    "48 8B D9 E8 ?? ?? ?? ?? 48 63 B3 ?? ?? 00 00 89 B5 68 02 00 00 85 F6 0F 8E ?? ?? 00 00 "
    "48 8B 15 ?? ?? ?? ?? 48 85 D2 74 2D 44 8B 83 ?? ?? 00 00";
constexpr char kUpkeepPrologue462[] =
    "48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 81 EC 38 02 00 00 48 8D 6C 24 20 "
    "4C 8B E1 E8 ?? ?? ?? ?? 49 63 B4 24 ?? ?? 00 00 89 B5 68 02 00 00 85 F6 0F 8E ?? ?? 00 00 "
    "48 8B 15 ?? ?? ?? ?? 48 85 D2 74 2E 45 8B 84 24 ?? ?? 00 00";

constexpr char kUpkeepCacheCall[] =
    "E8 ?? ?? ?? ?? 90 48 8D 8D 00 01 00 00 E8 ?? ?? ?? ?? 48 8B 8D F0 00 00 00 48 85 C9 74 0A";
constexpr size_t kUpkeepCacheCallOff = 0;
constexpr size_t kUpkeepScanSpan = 0xE00;

// Inside CCountry::HandlePlanetAutomation: economy module lookup + vfunc GetResources(mod, &table, 1),
// plus CCountry::_Budget._CurrentMonth._Total._SummedBalance offset (+6).
constexpr char kEconomyModuleCall[] =
    "48 8B 8B ?? ?? 00 00 48 8B 01 FF 90 ?? 00 00 00 84 C0 48 8B 0D ?? ?? ?? ?? 74 07 "
    "48 8B 8B ?? ?? 00 00 48 8B 01 41 B8 01 00 00 00 48 8D 55 58 FF 90 ?? 00 00 00";
constexpr char kSummedBalanceRead[] =
    "48 8B ?? 48 8B 83 ?? ?? 00 00 48 8B 00 48 8B 09 48 8B 04 D0 48 01 04 D1";
constexpr size_t kEconomyModuleSpan = 0x260;

// 3. CAIEconomicStrategy::UpdatePlanetDesignations::<lambda_3>:
//    r15 holds CColonyType*, E8 at +61 calls lambda_1::operator()(rcx, rdx=outScore, r8=diffTable).
constexpr char kDesigScore[] =
    "48 8B 45 20 48 29 45 B0 48 8B 45 28 48 29 45 B8 48 8B 45 30 48 29 45 C0 "
    "48 8B 45 78 48 29 45 08 41 83 BF ?? ?? 00 00 00 0F 84 ?? ?? 00 00 "
    "4C 8D 45 C8 48 8D 95 90 00 00 00 48 8B 4E 08 E8 ?? ?? ?? ?? 48 8B 18";
constexpr size_t kDesigScoreCallOff = 61;

// 4. Phase 2: HandleScriptedJobMicro::<lambda_1> calling CalcJobMicroChangeCommand (+45),
//    with CAIModule->GetCountryAI vtable offset at +102, and CPopJob::_WorkforceLimit inside it.
constexpr char kJobMicroLambda[] =
    "41 3B 40 20 73 17 48 03 C0 4D 8B 40 18 4D 8B 44 C0 08 4D 85 C0 74 06 41 39 50 10 74 07 "
    "4C 8B 05 ?? ?? ?? ?? 48 8D 54 24 20 48 8B 4E 08 E8 ?? ?? ?? ?? 90 33 D2 48 8D 4C 24 20 "
    "E8 ?? ?? ?? ?? 84 C0 75 16 FF C3 3B DF 75 87 48 8B 5C 24 60 48 8B 74 24 70 48 83 C4 50 5F C3 "
    "48 8B 46 08 48 8B 48 08 48 8B 01 FF 50 ??";
constexpr size_t kJobMicroCallOff = 45;
constexpr size_t kJobMicroAiVfuncOff = 102;

constexpr char kJobWorkforceLimit[] =
    "48 8B 01 FF 50 38 8B 48 20 8B 53 10 48 8B 83 ?? ?? 00 00 49 03 C6 33 F6 "
    "41 89 4C 24 20 41 89 54 24 24 49 89 44 24 28";
constexpr size_t kJobWorkforceLimitDispOff = 15;

// 5. Phase 3: EstimateAndAppendToBuildPlan<CBuildableBuilding> calling AppendToBuildPlan.
constexpr char kEstBuildingAppend45[] =
    "41 B8 FF FF FF FF 74 04 44 8B 41 08 4D 8B CC 41 8B 57 10 48 8B C8 E8 ?? ?? ?? ?? "
    "48 89 44 24 40 4C 8D 8D ?? ?? 00 00 4C 8B C7 48 8D 54 24 40 49 8B CE E8 ?? ?? ?? ?? 90";
constexpr size_t kEstBuildingAppend45Off = 50;

constexpr char kEstBuildingAppend46[] =
    "41 B8 FF FF FF FF 74 04 44 8B 41 08 4D 8B CD 41 8B 54 24 10 48 8B C8 E8 ?? ?? ?? ?? "
    "48 89 44 24 48 4C 8B CF 4C 8B C6 48 8D 54 24 48 49 8B CE E8 ?? ?? ?? ?? 45 33 F6";
constexpr size_t kEstBuildingAppend46Off = 47;

// 6. Phase 4: CAIInteriorMinister::HandleTraditions & HandleAscensionPerks.
constexpr char kTradCatWeightCall[] =
    "E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? 00 00 4D 8B C6 48 8D 95 ?? 00 00 00 49 8B CF "
    "E8 ?? ?? ?? ?? 48 8B 00 48 63 4B 08";
constexpr size_t kTradCatWeightCallOff = 26;

constexpr char kTradPickCall[] =
    "41 8D 41 01 41 89 82 2C 03 00 00 41 0F BA F0 1F 41 B9 FF FF FF FF 49 8B ?? 41 8B 4F ?? "
    "E8 ?? ?? ?? ?? 85 C0 0F 88";
constexpr size_t kTradPickCallOff = 29;

constexpr char kPerkWeightCall[] =
    "41 B0 01 49 8B D5 48 8B CF E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? 00 00 4D 8B C5 "
    "48 8D 95 ?? ?? 00 00 48 8B CF E8 ?? ?? ?? ?? 48 83 BD ?? ?? 00 00 00 0F 8E";
constexpr size_t kPerkWeightCallOff = 35;

constexpr char kPerkPickCall[] =
    "41 8D 41 01 41 89 82 2C 03 00 00 41 0F BA F0 1F 44 8B CE 48 8B 5C 24 58 48 8B D3 "
    "8B 8D 84 00 00 00 E8 ?? ?? ?? ?? 85 C0 0F 88";
constexpr size_t kPerkPickCallOff = 33;

// 7. Phase 5: EstimateUpgradesAndRepairs (upgrade) & EstimateAndAppendToBuildPlan<CBuildableDistrict>.
constexpr char kUpgradeAppendCall[] =
    "89 50 18 48 8D 0D ?? ?? ?? ?? 48 89 08 48 89 44 24 ?? 83 8D ?? ?? 00 00 10 "
    "4C 8D 4D ?? 4C 8B C7 48 8D 54 24 ?? 49 8B CE E8 ?? ?? ?? ?? 90 48 8D";
constexpr size_t kUpgradeAppendCallOff = 40;

constexpr char kEstDistrictAppend45[] =
    "4C 89 78 08 89 50 10 48 8D 0D ?? ?? ?? ?? 48 89 08 48 89 85 ?? ?? 00 00 "
    "4C 8D 8D ?? ?? 00 00 4C 8B C7 48 8D 95 ?? ?? 00 00 48 8B CE E8 ?? ?? ?? ??";
constexpr size_t kEstDistrictAppend45Off = 44;

constexpr char kEstDistrictAppend46[] =
    "4C 89 78 08 89 50 10 48 8D 0D ?? ?? ?? ?? 48 89 08 48 89 85 ?? ?? 00 00 "
    "4C 8B ?? 4D 8B C6 48 8D 95 ?? ?? 00 00 48 8B CE E8 ?? ?? ?? ?? 33 F6";
constexpr size_t kEstDistrictAppend46Off = 40;

// Cached amenities minus usage is stored immediately before the stability calculation.
constexpr char kColonyStabilityStore[] =
    "48 8B 83 ?? ?? 00 00 48 8D 54 24 ?? 48 2B C7 "
    "45 33 C9 4D 8B C6 48 89 83 ?? ?? 00 00 48 8B CB E8 ?? ?? ?? ?? 48 8B 00 48 39 83 ?? ?? 00 00";
constexpr size_t kColonyFreeAmenitiesDispOff = 24;
constexpr size_t kColonyStabilityDispOff = 42;

constexpr char kUsedNavalCap[] =
    "49 BC 09 E1 D1 C6 11 6B F1 29 49 8B C4 48 F7 AF ?? ?? 00 00 48 C1 FA 0E 4C 8B C2 49 C1 E8 3F 49 03 D0 89 13";
constexpr size_t kUsedNavalCapDispOff = 16;

constexpr char kCalcNavalCapCall[] =
    "49 8B C4 48 F7 AF ?? ?? 00 00 48 C1 FA 0E 48 8B CA 48 C1 E9 3F 48 03 D1 41 0F BF 4F 04 03 D1 41 89 16 "
    "4C 89 4C 24 20 45 33 C9 45 33 C0 48 8D 55 70 48 8B CF E8 ?? ?? ?? ??";
constexpr size_t kCalcNavalCapCallOff = 52;

struct Locations {
    // Tech picker
    uint8_t* techWeightCall = nullptr;
    uint8_t* techWeightFn = nullptr;
    uint8_t* techPickCall = nullptr;
    uint8_t* techPickFn = nullptr;

    // Upkeep budget stockpile horizon
    uint8_t* upkeepFn = nullptr;
    uint8_t* upkeepCacheCall = nullptr;
    uint8_t* upkeepCacheFn = nullptr;
    int32_t upkeepBudgetData = 0;   // CCountryAI::_UpkeepBudget._pData
    int32_t upkeepBudgetSize = 0;   // CCountryAI::_UpkeepBudget._nSize
    int32_t aiOwnerId = 0;          // CCountryAI::_Owner._nID
    uint8_t** countryDatabase = nullptr; // TPdxRef<CCountry>::_pDatabase
    int32_t economyModuleOff = 0;   // CCountry::_Modules[1]
    int32_t isEconomyModuleVfunc = 0;
    int32_t getResourcesVfunc = 0;

    // Designation governor
    uint8_t* desigScoreCall = nullptr;
    uint8_t* desigScoreFn = nullptr;

    // Phase 2: Job-slot micro
    uint8_t* jobMicroCall = nullptr;
    uint8_t* jobMicroFn = nullptr;
    int32_t aiGetterVfunc = 0;        // CAIModule->GetCountryAI vtable offset (0x28 on 4.5.x, 0x30 on 4.6.x)
    int32_t jobWorkforceLimitOff = 0; // CPopJob::_WorkforceLimit (0xA8 on 4.5.2, 0x110 on 4.5.3+)

    // Phase 3: Building build-plan priority steering
    uint8_t* estBuildingAppendCall = nullptr;
    uint8_t* estBuildingAppendFn = nullptr;

    // Phase 4: Tradition & Ascension Perk deterministic ROI pickers
    uint8_t* tradCatWeightCall = nullptr;
    uint8_t* tradCatWeightFn = nullptr;
    uint8_t* tradPickCall = nullptr;
    uint8_t* tradPickFn = nullptr;
    uint8_t* perkWeightCall = nullptr;
    uint8_t* perkWeightFn = nullptr;
    uint8_t* perkPickCall = nullptr;
    uint8_t* perkPickFn = nullptr;

    // Phase 5: Building upgrades & District build-plan priority steering
    uint8_t* upgradeAppendCall = nullptr;
    uint8_t* upgradeAppendFn = nullptr;
    uint8_t* estDistrictAppendCall = nullptr;
    uint8_t* estDistrictAppendFn = nullptr;

    // Phase 8-9: Colony stability, naval capacity, and net monthly balance for runway controller
    int32_t colonyStabilityOff = 0;
    int32_t colonyFreeAmenitiesOff = 0;
    int32_t usedNavalCapOff = 0;
    uint8_t* calcNavalCapFn = nullptr;
    int32_t summedBalanceOff = 0;

    // Phase 12: CAIInteriorMinister::HandlePlanetaryAscension gate + CCountry::_AscensionPerks
    uint8_t* planetaryAscensionCall = nullptr;
    uint8_t* planetaryAscensionFn = nullptr;
    int32_t ascensionPerksSizeOff = 0;
};

inline bool Locate(const locate::Image& image, uint8_t* handlePlanetAutomationFn, Locations& out, std::string& error) {
    using namespace locate;
    Locations found;

    // 1. Tech picker
    uint8_t* techLoop = FindOne(image, "CTechnologyStatus::GetTechToResearch weight loop", kTechWeightLoop, error);
    uint8_t* techPick = FindOne(image, "CTechnologyStatus::GetTechToResearch pick call", kTechPickCall, error);
    if (!techLoop || !techPick)
        return false;
    if (FunctionStart(image, techLoop) != FunctionStart(image, techPick) || techPick <= techLoop) {
        error = "CTechnologyStatus::GetTechToResearch: weight loop and pick call are not in the same function";
        return false;
    }
    found.techWeightCall = techLoop + kTechWeightCallOff;
    found.techWeightFn = RelTarget(found.techWeightCall + 1, found.techWeightCall + 5);
    found.techPickCall = techPick + kTechPickCallOff;
    found.techPickFn = RelTarget(found.techPickCall + 1, found.techPickCall + 5);

    // 2. Upkeep budget
    const std::vector<uint8_t*> u45 = FindInCode(image, kUpkeepPrologue45, 2);
    const std::vector<uint8_t*> u462 = FindInCode(image, kUpkeepPrologue462, 2);
    if (u45.size() == 1 && u462.empty()) {
        found.upkeepFn = u45[0];
        found.upkeepBudgetSize = Disp32(found.upkeepFn + 40);
        found.countryDatabase = reinterpret_cast<uint8_t**>(RelTarget(found.upkeepFn + 61, found.upkeepFn + 65));
        found.aiOwnerId = Disp32(found.upkeepFn + 73);
    } else if (u462.size() == 1 && u45.empty()) {
        found.upkeepFn = u462[0];
        found.upkeepBudgetSize = Disp32(found.upkeepFn + 41);
        found.countryDatabase = reinterpret_cast<uint8_t**>(RelTarget(found.upkeepFn + 62, found.upkeepFn + 66));
        found.aiOwnerId = Disp32(found.upkeepFn + 75);
    } else {
        error = "CCountryAI::UpdateUpkeepBudget: " + std::to_string(u45.size()) + "+" + std::to_string(u462.size()) +
                " matches, want 1";
        return false;
    }
    found.upkeepBudgetData = found.upkeepBudgetSize - 0xC;
    if (found.upkeepBudgetData <= 0 || found.aiOwnerId <= 0 || !found.countryDatabase) {
        error = "CCountryAI::UpdateUpkeepBudget: invalid offsets";
        return false;
    }
    const Pattern cachePat = Parse(kUpkeepCacheCall);
    for (uint8_t* p = found.upkeepFn; p < found.upkeepFn + kUpkeepScanSpan; ++p) {
        if (MatchAt(p, cachePat)) {
            if (found.upkeepCacheCall) {
                error = "CCountryAI::UpdateUpkeepBudget: two UpdateInternalUpkeepCache calls";
                return false;
            }
            found.upkeepCacheCall = p + kUpkeepCacheCallOff;
            found.upkeepCacheFn = RelTarget(found.upkeepCacheCall + 1, found.upkeepCacheCall + 5);
        }
    }
    if (!found.upkeepCacheCall) {
        error = "CCountryAI::UpdateUpkeepBudget: UpdateInternalUpkeepCache call not found";
        return false;
    }

    // Economy module offsets from HandlePlanetAutomation
    if (!handlePlanetAutomationFn) {
        error = "economic_governor: HandlePlanetAutomation function not located";
        return false;
    }
    const Pattern econPat = Parse(kEconomyModuleCall);
    uint8_t* econAt = nullptr;
    for (uint8_t* p = handlePlanetAutomationFn; p < handlePlanetAutomationFn + kEconomyModuleSpan; ++p) {
        if (MatchAt(p, econPat)) {
            if (econAt) {
                error = "HandlePlanetAutomation: two economy module calls";
                return false;
            }
            econAt = p;
        }
    }
    if (!econAt) {
        error = "HandlePlanetAutomation: economy module call not found";
        return false;
    }
    found.economyModuleOff = Disp32(econAt + 3);
    found.isEconomyModuleVfunc = Disp32(econAt + 12);
    found.getResourcesVfunc = Disp32(econAt + 49);
    const Pattern balPat = Parse(kSummedBalanceRead);
    for (uint8_t* p = handlePlanetAutomationFn; p < handlePlanetAutomationFn + kEconomyModuleSpan; ++p) {
        if (MatchAt(p, balPat)) {
            found.summedBalanceOff = Disp32(p + 6);
            break;
        }
    }
    if (found.economyModuleOff <= 0 || found.isEconomyModuleVfunc <= 0 || found.getResourcesVfunc <= 0 ||
        found.summedBalanceOff <= 0) {
        error = "HandlePlanetAutomation: invalid economy module or summed-balance offsets";
        return false;
    }

    // 3. Designation governor
    uint8_t* desig = FindOne(image, "UpdatePlanetDesignations designation score", kDesigScore, error);
    if (!desig)
        return false;
    found.desigScoreCall = desig + kDesigScoreCallOff;
    found.desigScoreFn = RelTarget(found.desigScoreCall + 1, found.desigScoreCall + 5);

    // 4. Phase 2: Job-slot micro
    uint8_t* jm = FindOne(image, "HandleScriptedJobMicro CalcJobMicroChangeCommand call", kJobMicroLambda, error);
    uint8_t* wf = FindOne(image, "CalcJobMicroChangeCommand _WorkforceLimit store", kJobWorkforceLimit, error);
    if (!jm || !wf)
        return false;
    found.jobMicroCall = jm + kJobMicroCallOff;
    found.jobMicroFn = RelTarget(found.jobMicroCall + 1, found.jobMicroCall + 5);
    found.aiGetterVfunc = jm[kJobMicroAiVfuncOff];
    found.jobWorkforceLimitOff = Disp32(wf + kJobWorkforceLimitDispOff);
    if (found.aiGetterVfunc <= 0 || found.jobWorkforceLimitOff <= 0) {
        error = "CalcJobMicroChangeCommand: invalid job micro offsets";
        return false;
    }

    // 5. Phase 3: Building build-plan priority steering
    const std::vector<uint8_t*> b45 = FindInCode(image, kEstBuildingAppend45, 2);
    const std::vector<uint8_t*> b46 = FindInCode(image, kEstBuildingAppend46, 2);
    if (b45.size() == 1 && b46.empty()) {
        found.estBuildingAppendCall = b45[0] + kEstBuildingAppend45Off;
    } else if (b46.size() == 1 && b45.empty()) {
        found.estBuildingAppendCall = b46[0] + kEstBuildingAppend46Off;
    } else {
        error = "EstimateAndAppendToBuildPlan<CBuildableBuilding>: " + std::to_string(b45.size()) + "+" +
                std::to_string(b46.size()) + " matches, want 1";
        return false;
    }
    found.estBuildingAppendFn = RelTarget(found.estBuildingAppendCall + 1, found.estBuildingAppendCall + 5);

    // 6. Phase 4: Traditions & Ascension Perks
    uint8_t* tcW = FindOne(image, "HandleTraditions CTraditionCategory::CalcAIWeight", kTradCatWeightCall, error);
    uint8_t* tcP = FindOne(image, "HandleTraditions GetWeightedRandomInternal", kTradPickCall, error);
    uint8_t* apW = FindOne(image, "HandleAscensionPerks CTraditionType::CalcAIWeight", kPerkWeightCall, error);
    uint8_t* apP = FindOne(image, "HandleAscensionPerks GetWeightedRandomInternal", kPerkPickCall, error);
    if (!tcW || !tcP || !apW || !apP)
        return false;
    found.tradCatWeightCall = tcW + kTradCatWeightCallOff;
    found.tradCatWeightFn = RelTarget(found.tradCatWeightCall + 1, found.tradCatWeightCall + 5);
    found.tradPickCall = tcP + kTradPickCallOff;
    found.tradPickFn = RelTarget(found.tradPickCall + 1, found.tradPickCall + 5);
    found.perkWeightCall = apW + kPerkWeightCallOff;
    found.perkWeightFn = RelTarget(found.perkWeightCall + 1, found.perkWeightCall + 5);
    found.perkPickCall = apP + kPerkPickCallOff;
    found.perkPickFn = RelTarget(found.perkPickCall + 1, found.perkPickCall + 5);

    // 7. Phase 5: Building upgrades & District build-plan priority steering
    uint8_t* upg = FindOne(image, "EstimateUpgradesAndRepairs upgrade AppendToBuildPlan", kUpgradeAppendCall, error);
    if (!upg)
        return false;
    found.upgradeAppendCall = upg + kUpgradeAppendCallOff;
    found.upgradeAppendFn = RelTarget(found.upgradeAppendCall + 1, found.upgradeAppendCall + 5);

    const std::vector<uint8_t*> d45 = FindInCode(image, kEstDistrictAppend45, 2);
    const std::vector<uint8_t*> d46 = FindInCode(image, kEstDistrictAppend46, 2);
    if (d45.size() == 1 && d46.empty()) {
        found.estDistrictAppendCall = d45[0] + kEstDistrictAppend45Off;
    } else if (d46.size() == 1 && d45.empty()) {
        found.estDistrictAppendCall = d46[0] + kEstDistrictAppend46Off;
    } else {
        error = "EstimateAndAppendToBuildPlan<CBuildableDistrict>: " + std::to_string(d45.size()) + "+" +
                std::to_string(d46.size()) + " matches, want 1";
        return false;
    }
    found.estDistrictAppendFn = RelTarget(found.estDistrictAppendCall + 1, found.estDistrictAppendCall + 5);

    // 8. Phase 8: Colony stability & naval capacity
    uint8_t* stab = FindOne(image, "CColony::MicroUpdateCachedValues stability store", kColonyStabilityStore, error);
    uint8_t* unc = FindOne(image, "CalcNavalCapacityValues _UsedNavalCapacity", kUsedNavalCap, error);
    uint8_t* cnc = FindOne(image, "CalcNavalCapacityValues CalcNavalCapacity call", kCalcNavalCapCall, error);
    if (!stab || !unc || !cnc)
        return false;
    found.colonyStabilityOff = Disp32(stab + kColonyStabilityDispOff);
    found.colonyFreeAmenitiesOff = Disp32(stab + kColonyFreeAmenitiesDispOff);
    found.usedNavalCapOff = Disp32(unc + kUsedNavalCapDispOff);
    uint8_t* cncCall = cnc + kCalcNavalCapCallOff;
    if (*cncCall != 0xE8) {
        error = "economic_governor: calcNavalCapCall is not a CALL rel32 (0xE8)";
        return false;
    }
    found.calcNavalCapFn = RelTarget(cncCall + 1, cncCall + 5);
    if (found.colonyFreeAmenitiesOff <= 0 || found.colonyStabilityOff != found.colonyFreeAmenitiesOff + 24 ||
        found.usedNavalCapOff <= 0 || !found.calcNavalCapFn) {
        error = "economic_governor: invalid stability or naval capacity offsets";
        return false;
    }

    // 9. Phase 12: CAIInteriorMinister::HandlePlanetaryAscension call + CCountry::_AscensionPerks._nSize
    constexpr char kPlanetaryAscensionCall[] =
        "E8 ?? ?? ?? ?? 2B 85 ?? ?? 00 00 85 C0 7E 08 48 8B ?? E8 ?? ?? ?? ?? 48 8B ?? E8 ?? ?? ?? ??";
    uint8_t* paCallSite = FindOne(image, "CAIInteriorMinister HandlePlanetaryAscension call", kPlanetaryAscensionCall, error);
    if (!paCallSite)
        return false;
    found.ascensionPerksSizeOff = Disp32(paCallSite + 7);
    found.planetaryAscensionCall = paCallSite + 26;
    found.planetaryAscensionFn = RelTarget(found.planetaryAscensionCall + 1, found.planetaryAscensionCall + 5);
    if (found.ascensionPerksSizeOff <= 0x10) {
        error = "economic_governor: invalid _AscensionPerks._nSize offset";
        return false;
    }

    auto checkCall = [&](const char* name, uint8_t* p) {
        if (!p || *p != 0xE8) {
            error = std::string("economic_governor: ") + name + " is not a CALL rel32 (0xE8)";
            return false;
        }
        return true;
    };
    if (!checkCall("techWeightCall", found.techWeightCall) ||
        !checkCall("techPickCall", found.techPickCall) ||
        !checkCall("upkeepCacheCall", found.upkeepCacheCall) ||
        !checkCall("desigScoreCall", found.desigScoreCall) ||
        !checkCall("jobMicroCall", found.jobMicroCall) ||
        !checkCall("estBuildingAppendCall", found.estBuildingAppendCall) ||
        !checkCall("tradCatWeightCall", found.tradCatWeightCall) ||
        !checkCall("tradPickCall", found.tradPickCall) ||
        !checkCall("perkWeightCall", found.perkWeightCall) ||
        !checkCall("perkPickCall", found.perkPickCall) ||
        !checkCall("upgradeAppendCall", found.upgradeAppendCall) ||
        !checkCall("estDistrictAppendCall", found.estDistrictAppendCall) ||
        !checkCall("planetaryAscensionCall", found.planetaryAscensionCall)) {
        return false;
    }

    out = found;
    return true;
}

} // namespace aigovernor
