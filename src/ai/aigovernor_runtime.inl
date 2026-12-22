// [ai_fixes] economic_governor=1 (re/ai_governor_design.md, Phase 1):
//   1. Deterministic ROI tech picker (CTechnologyStatus::GetTechToResearch): boosts compounding
//      pop-growth, orbital megastructure, building-tier, and output-multiplier technologies and
//      replaces weighted random selection with deterministic argmax for default AI empires.
//   2. Stockpile-aware upkeep budget (CCountryAI::UpdateUpkeepBudget): distributes a stockpile
//      allowance within the recurring surplus before UpdateInternalUpkeepCache.
//   3. Designation governor (CAIEconomicStrategy::UpdatePlanetDesignations): suppresses col_city
//      trade spam and peacetime fortress designations while boosting research and foundry worlds.
//
// All hooks run SEH-guarded; any fault turns off that hook cleanly and falls back to vanilla.

struct GovResourceArray {
    int64_t* values;
    int32_t capacity, count;
    void* alloc = nullptr;
};
struct GovResourceTable {
    GovResourceArray* array;
};

aigovernor::Locations g_gov;
aihousingneed::Locations g_govJobs;
stockpiledecay::Locations g_govSd;
bool g_govSdOk = false;
struct GovResHandle {
    uint8_t* res = nullptr;
    int32_t idx = -1;
};
bool g_govResInit = false;
GovResHandle g_govFood, g_govCg, g_govEnergy, g_govMinerals, g_govAlloys;
size_t g_govCountryTypeOff = 0;
size_t g_govPersonalityOff = 0;
int32_t g_govHumansOff = 0;
std::atomic<bool> g_govTechFailed{false};
std::atomic<bool> g_govUpkeepFailed{false};
std::atomic<bool> g_govDesigFailed{false};
std::atomic<bool> g_govJobMicroFailed{false};
std::atomic<bool> g_govBuildPlanFailed{false};
std::atomic<bool> g_govTradFailed{false};
std::atomic<bool> g_govPerkFailed{false};
std::atomic<bool> g_govUpgradePlanFailed{false};
std::atomic<bool> g_govDistrictPlanFailed{false};
std::atomic<bool> g_govPlanetaryAscFailed{false};
devstats::Counter g_govTechPicks{0}, g_govUpkeepBoosts{0}, g_govDesigAdjusts{0};
devstats::Counter g_govJobMicroCloses{0}, g_govBuildPlanAdjusts{0};
devstats::Counter g_govTradPicks{0}, g_govPerkPicks{0}, g_govUpgradeAdjusts{0}, g_govDistrictAdjusts{0};

using GovTechWeightFn = int64_t*(__fastcall*)(uint8_t* techStatus, int64_t* outWeight, uint8_t* tech, int64_t maxCost);
using GovTechPickFn = int(__fastcall*)(int count, int64_t* weights, int seed, int fallback);
using GovUpkeepCacheFn = void(__fastcall*)(uint8_t* countryAi);
using GovDesigScoreFn = int64_t*(__fastcall*)(void* lambda1, int64_t* outScore, void* diffTable);
using GovJobMicroFn = uint8_t*(__fastcall*)(uint8_t* minister, uint8_t* outCmd, uint8_t* colony);
using GovGetCountryAiFn = uint8_t*(__fastcall*)(uint8_t* aiSub);
using GovBuildAppendFn = void(__fastcall*)(void* strategy, uint8_t** scopedBuildable, int64_t weight, void* reason);
using GovTradWeightFn = int64_t*(__fastcall*)(uint8_t* obj, int64_t* outWeight, uint8_t* country);
using GovIsEconModFn = bool(__fastcall*)(uint8_t* module);
using GovGetResourcesFn = void(__fastcall*)(uint8_t* module, void* table, uint8_t includeConverters);
using GovGetOneResFn = void(__fastcall*)(uint8_t* module, int64_t* out, uint8_t* resource);
using GovCalcNavalCapFn = int64_t*(__fastcall*)(uint8_t* country, int64_t* outCap, void* a3, void* a4, void* a5);

thread_local bool g_govTechActiveForAi = false;
thread_local bool g_govTradActiveForAi = false;
thread_local bool g_govPerkActiveForAi = false;

bool GovIsDefaultAiCountry(const uint8_t* country) {
    if (!country)
        return false;
    if (*reinterpret_cast<const int32_t*>(country + g_govHumansOff) != 0)
        return false;
    const uint8_t* type = *reinterpret_cast<uint8_t* const*>(country + g_govCountryTypeOff);
    if (!type)
        return false;
    const auto* key = reinterpret_cast<const game::String*>(type + aigovernor::kDatabaseObjectKey);
    return key->size == 7 && memcmp(key->data(), "default", 7) == 0;
}

aigovernor::Personality GovCountryPersonality(const uint8_t* country) {
    if (!country || g_govPersonalityOff == 0)
        return aigovernor::Personality::Balanced;
    const uint8_t* pers = *reinterpret_cast<uint8_t* const*>(country + g_govPersonalityOff);
    if (!pers)
        return aigovernor::Personality::Balanced;
    const auto* key = reinterpret_cast<const game::String*>(pers + aigovernor::kDatabaseObjectKey);
    if (key->size <= 0 || key->size >= 128)
        return aigovernor::Personality::Balanced;
    return aigovernor::ClassifyPersonality(std::string_view(key->data(), key->size));
}

uint8_t* GovCountryFromMinister(uint8_t* minister, uint32_t* cidOut = nullptr) {
    if (!minister)
        return nullptr;
    uint8_t* aiSub = *reinterpret_cast<uint8_t**>(minister + 0x08);
    if (!aiSub)
        return nullptr;
    void** vtbl = *reinterpret_cast<void***>(aiSub);
    auto getAi = reinterpret_cast<GovGetCountryAiFn>(vtbl[g_gov.aiGetterVfunc / 8]);
    uint8_t* countryAi = getAi ? getAi(aiSub) : nullptr;
    if (!countryAi)
        return nullptr;
    uint8_t* cdb = *g_gov.countryDatabase;
    if (!cdb)
        return nullptr;
    const uint32_t cid = *reinterpret_cast<const uint32_t*>(countryAi + g_gov.aiOwnerId);
    const uint32_t cslot = cid & 0xFFFFFFu;
    if (cslot >= *reinterpret_cast<const uint32_t*>(cdb + 0x20))
        return nullptr;
    uint8_t* clookup = *reinterpret_cast<uint8_t**>(cdb + 0x18);
    uint8_t* country = *reinterpret_cast<uint8_t**>(clookup + 8 + size_t(cslot) * 16);
    if (!country || *reinterpret_cast<const uint32_t*>(country + 0x20) != cid)
        return nullptr;
    if (cidOut)
        *cidOut = cid;
    return country;
}

aigovernor::Personality GovPersonalityFromStrategy(void* strategy) {
    if (!strategy)
        return aigovernor::Personality::Balanced;
    uint8_t* minister = *reinterpret_cast<uint8_t**>(strategy);
    return GovCountryPersonality(GovCountryFromMinister(minister));
}

// Phase 7 + 10: Sum open productive job workforce slots across a colony (must be called inside __try).
// Returns 0 immediately if the colony has idle civilians/unemployed pops waiting for jobs, and ignores
// crime/maintenance jobs (e.g. capital enforcers) that vanilla intentionally leaves unfilled at 0 crime.
int64_t GovColonyOpenWorkforce(uint8_t* colony) {
    if (!colony || g_gov.jobWorkforceLimitOff - g_govJobs.workforce != 0x18)
        return 0;
    uint8_t* jdb = *g_govJobs.jobDatabase;
    if (!jdb)
        return 0;
    const auto* jids = *reinterpret_cast<const uint32_t* const*>(colony + g_govJobs.jobsData);
    const int32_t jcount = *reinterpret_cast<const int32_t*>(colony + g_govJobs.jobsSize);
    const uint32_t jslots = *reinterpret_cast<const uint32_t*>(jdb + 0x20);
    uint8_t* jlookup = *reinterpret_cast<uint8_t**>(jdb + 0x18);
    if (!jids || jcount <= 0 || jcount > 512 || !jlookup)
        return 0;
    int64_t openWf = 0;
    for (int i = 0; i < jcount; ++i) {
        const uint32_t jid = jids[i];
        const uint32_t jslot = jid & 0xFFFFFFu;
        if (jslot >= jslots)
            continue;
        uint8_t* job = *reinterpret_cast<uint8_t**>(jlookup + 8 + size_t(jslot) * 16);
        if (!job || *reinterpret_cast<const uint32_t*>(job + 0x10) != jid)
            continue;
        const int64_t wf = *reinterpret_cast<const int64_t*>(job + g_govJobs.workforce);
        const uint8_t* jtype = *reinterpret_cast<uint8_t* const*>(job + g_govJobs.jobType);
        if (jtype) {
            const auto* key = reinterpret_cast<const game::String*>(jtype + aigovernor::kDatabaseObjectKey);
            if (key->size > 0 && key->size < 128) {
                const std::string_view sv(key->data(), key->size);
                if (aigovernor::IsIdleJob(sv)) {
                    if (wf >= 50LL * aigovernor::kFixedScale)
                        return 0;
                    continue;
                }
                if (aigovernor::IsIgnoredOpenJob(sv))
                    continue;
            }
        }
        const int64_t maxWf = *reinterpret_cast<const int64_t*>(job + g_govJobs.workforce + 8);
        const int64_t limit = *reinterpret_cast<const int64_t*>(job + g_gov.jobWorkforceLimitOff);
        if (limit <= 0 || maxWf <= 0)
            continue;
        const int64_t cap = maxWf < limit ? maxWf : limit;
        if (cap > wf)
            openWf += (cap - wf);
    }
    return openWf;
}

int64_t GovBuildableOpenWorkforce(uint8_t* buildable, uint8_t** colonyOut = nullptr) {
    if (!buildable || !g_ai.resolveColony)
        return 0;
    uint8_t* colony = reinterpret_cast<ResolveColonyFn>(g_ai.resolveColony)(buildable);
    if (colonyOut)
        *colonyOut = colony;
    return GovColonyOpenWorkforce(colony);
}

int64_t GovColonyStability(uint8_t* colony) {
    if (!colony || g_gov.colonyStabilityOff <= 0)
        return 60 * aigovernor::kFixedScale;
    return *reinterpret_cast<const int64_t*>(colony + g_gov.colonyStabilityOff);
}

bool GovColonyNeedsAmenities(const uint8_t* colony) {
    return colony && *reinterpret_cast<const int64_t*>(colony + g_gov.colonyFreeAmenitiesOff) < 0;
}

int GovCountrySoldierNavalVal(uint8_t* country) {
    if (!country || g_gov.usedNavalCapOff <= 0 || !g_gov.calcNavalCapFn)
        return -1;
    const int64_t used = *reinterpret_cast<const int64_t*>(country + g_gov.usedNavalCapOff);
    if (used <= 0)
        return -1;
    int64_t maxCap = 0;
    reinterpret_cast<GovCalcNavalCapFn>(g_gov.calcNavalCapFn)(country, &maxCap, nullptr, nullptr, nullptr);
    return aigovernor::SoldierNavalCapValue(used, maxCap);
}

// Resolve the resource pointers and indices once the database is ready.
void GovInitResources() {
    if (g_govResInit || !g_govSdOk)
        return;
    uint8_t* db = *g_govSd.resources;
    if (!db)
        return;
    const auto* arr = reinterpret_cast<const GovResourceArray*>(db + g_govSd.resourceArray);
    if (!arr || !arr->values || arr->count <= 0 || arr->count > 256)
        return;
    auto** list = reinterpret_cast<uint8_t**>(arr->values);
    for (int i = 0; i < arr->count; ++i) {
        uint8_t* res = list[i];
        if (!res)
            continue;
        const auto* key = reinterpret_cast<const game::String*>(res + aigovernor::kDatabaseObjectKey);
        if (key->size <= 0 || key->size >= 64)
            continue;
        const std::string_view sv(key->data(), key->size);
        const int32_t idx = *reinterpret_cast<const int32_t*>(res + g_govSd.resourceIndex);
        if (sv == "food")
            g_govFood = {res, idx};
        else if (sv == "consumer_goods")
            g_govCg = {res, idx};
        else if (sv == "energy")
            g_govEnergy = {res, idx};
        else if (sv == "minerals")
            g_govMinerals = {res, idx};
        else if (sv == "alloys")
            g_govAlloys = {res, idx};
    }
    g_govResInit = true;
}

const GovResourceArray* GovMonthlyBalance(const uint8_t* country) {
    const auto* balance = *reinterpret_cast<const GovResourceArray* const*>(country + g_gov.summedBalanceOff);
    return balance && balance->values && balance->count > 0 && balance->count <= 256 ? balance : nullptr;
}

// Phase 9: Compute live resource runway (stock + net monthly balance) for a country (inside __try).
aigovernor::Runway GovResourceRunway(uint8_t* country, const GovResHandle& h) {
    if (!g_govSdOk || !country)
        return aigovernor::Runway::Normal;
    GovInitResources();
    if (!h.res || h.idx < 0 || h.idx >= 256)
        return aigovernor::Runway::Normal;
    uint8_t* mod = *reinterpret_cast<uint8_t**>(country + g_govSd.countryModule);
    if (!mod)
        return aigovernor::Runway::Normal;
    void** vtbl = *reinterpret_cast<void***>(mod);
    auto isValid = reinterpret_cast<GovIsEconModFn>(vtbl[g_govSd.moduleValidSlot / 8]);
    if (!isValid || !isValid(mod))
        return aigovernor::Runway::Normal;
    int64_t stock = 0;
    reinterpret_cast<GovGetOneResFn>(g_govSd.getResource)(mod, &stock, h.res);
    const auto* balance = GovMonthlyBalance(country);
    return balance && h.idx < balance->count ? aigovernor::ClassifyRunway(stock, balance->values[h.idx])
                                             : aigovernor::Runway::Normal;
}

bool GovAdjustTechWeightSeh(uint8_t* techStatus, int64_t* outWeight, uint8_t* tech, bool* isAi) {
    __try {
        *isAi = false;
        const uint8_t* country = *reinterpret_cast<uint8_t* const*>(techStatus + aigovernor::kTechStatusCountry);
        if (!GovIsDefaultAiCountry(country))
            return true;
        *isAi = true;
        if (tech && outWeight && *outWeight > 0) {
            const auto* key = reinterpret_cast<const game::String*>(tech + aigovernor::kDatabaseObjectKey);
            if (key->size > 0 && key->size < 256) {
                *outWeight = aigovernor::AdjustTechWeight(std::string_view(key->data(), key->size), *outWeight);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int64_t* __fastcall GovTechWeightHook(uint8_t* techStatus, int64_t* outWeight, uint8_t* tech, int64_t maxCost) {
    int64_t* ret = reinterpret_cast<GovTechWeightFn>(g_gov.techWeightFn)(techStatus, outWeight, tech, maxCost);
    if (g_govTechFailed.load(std::memory_order_relaxed))
        return ret;
    bool isAi = false;
    if (!GovAdjustTechWeightSeh(techStatus, outWeight, tech, &isAi)) {
        if (!g_govTechFailed.exchange(true))
            Log(LogLevel::Error, "ai_governor", "fault reading tech weight; tech picker off");
        g_govTechActiveForAi = false;
        return ret;
    }
    if (isAi)
        g_govTechActiveForAi = true;
    return ret;
}

int __fastcall GovTechPickHook(int count, int64_t* weights, int seed, int fallback) {
    const bool active = g_govTechActiveForAi;
    g_govTechActiveForAi = false;
    if (active && !g_govTechFailed.load(std::memory_order_relaxed) && count > 0 && weights) {
        g_govTechPicks.fetch_add(1, std::memory_order_relaxed);
        return aigovernor::PickBestTechIndex(weights, count, seed);
    }
    return reinterpret_cast<GovTechPickFn>(g_gov.techPickFn)(count, weights, seed, fallback);
}

bool GovBoostUpkeepSeh(uint8_t* countryAi, int* boostedOut) {
    __try {
        *boostedOut = 0;
        const auto& f = g_gov;
        uint8_t* db = *f.countryDatabase;
        if (!db)
            return true;
        const uint32_t id = *reinterpret_cast<const uint32_t*>(countryAi + f.aiOwnerId);
        const uint32_t slot = id & 0xFFFFFF;
        const uint32_t slots = *reinterpret_cast<const uint32_t*>(db + 0x20);
        if (slot >= slots)
            return true;
        uint8_t* lookup = *reinterpret_cast<uint8_t**>(db + 0x18);
        uint8_t* country = *reinterpret_cast<uint8_t**>(lookup + 8 + size_t(slot) * 16);
        if (!country || *reinterpret_cast<const uint32_t*>(country + 0x20) != id)
            return true;
        if (!GovIsDefaultAiCountry(country))
            return true;

        const int32_t numCats = *reinterpret_cast<const int32_t*>(countryAi + f.upkeepBudgetSize);
        uint8_t* catData = *reinterpret_cast<uint8_t**>(countryAi + f.upkeepBudgetData);
        if (numCats <= 0 || numCats > 256 || !catData)
            return true;

        // The country's resource tables share the same index and active resource count.
        constexpr int kMaxRes = 256;
        const auto* balance = GovMonthlyBalance(country);
        if (!balance)
            return true;
        const int32_t numRes = balance->count;
        int64_t* catPtrs[256] = {};
        for (int c = 0; c < numCats; ++c) {
            const auto* arr = *reinterpret_cast<GovResourceArray* const*>(catData + size_t(c) * 0x20);
            if (arr && arr->values && arr->count == numRes)
                catPtrs[c] = arr->values;
        }

        uint8_t* econMod = *reinterpret_cast<uint8_t**>(country + f.economyModuleOff);
        if (!econMod)
            return true;
        void** vtbl = *reinterpret_cast<void***>(econMod);
        auto isValid = reinterpret_cast<GovIsEconModFn>(vtbl[f.isEconomyModuleVfunc / 8]);
        if (!isValid || !isValid(econMod))
            return true;
        auto getRes = reinterpret_cast<GovGetResourcesFn>(vtbl[f.getResourcesVfunc / 8]);
        if (!getRes)
            return true;

        int64_t stocks[kMaxRes] = {};
        GovResourceArray stockArr{stocks, numRes, numRes};
        GovResourceTable stockTable{&stockArr};
        getRes(econMod, &stockTable, 1);

        *boostedOut = aigovernor::DistributeStockpileUpkeep(catPtrs, numCats, numRes, stocks, balance->values);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall GovUpkeepCacheHook(uint8_t* countryAi) {
    if (!g_govUpkeepFailed.load(std::memory_order_relaxed)) {
        int boosted = 0;
        if (!GovBoostUpkeepSeh(countryAi, &boosted)) {
            if (!g_govUpkeepFailed.exchange(true))
                Log(LogLevel::Error, "ai_governor", "fault boosting upkeep budget from stockpiles; off");
        } else if (boosted > 0) {
            g_govUpkeepBoosts.fetch_add(1, std::memory_order_relaxed);
        }
    }
    reinterpret_cast<GovUpkeepCacheFn>(g_gov.upkeepCacheFn)(countryAi);
}

bool GovAdjustDesigSeh(void* strategy, int64_t* outScore, const uint8_t* colType, bool* changed) {
    __try {
        *changed = false;
        if (!outScore || !colType)
            return true;
        const auto* key = reinterpret_cast<const game::String*>(colType + aigovernor::kDatabaseObjectKey);
        if (key->size > 0 && key->size < 128) {
            uint8_t* minister = strategy ? *reinterpret_cast<uint8_t**>(strategy) : nullptr;
            uint8_t* country = GovCountryFromMinister(minister);
            const auto pers = GovCountryPersonality(country);
            const auto cgRunway = GovResourceRunway(country, g_govCg);
            const auto foodRunway = GovResourceRunway(country, g_govFood);
            const auto energyRunway = GovResourceRunway(country, g_govEnergy);
            const auto mineralRunway = GovResourceRunway(country, g_govMinerals);
            const auto alloyRunway = GovResourceRunway(country, g_govAlloys);
            const int64_t before = *outScore;
            const int64_t after = aigovernor::AdjustDesignationScore(
                std::string_view(key->data(), key->size), before, pers, cgRunway, foodRunway, energyRunway,
                mineralRunway, alloyRunway);
            if (after != before) {
                *outScore = after;
                *changed = true;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int64_t* __fastcall GovDesigScoreHook(uint8_t* lambda3, int64_t* outScore, void* diffTable, const uint8_t* colType) {
    void* strategy = *reinterpret_cast<void**>(lambda3 + 0x00);
    void* lambda1 = *reinterpret_cast<void**>(lambda3 + 0x08);
    int64_t* ret = reinterpret_cast<GovDesigScoreFn>(g_gov.desigScoreFn)(lambda1, outScore, diffTable);
    if (g_govDesigFailed.load(std::memory_order_relaxed))
        return ret;
    bool changed = false;
    if (!GovAdjustDesigSeh(strategy, outScore, colType, &changed)) {
        if (!g_govDesigFailed.exchange(true))
            Log(LogLevel::Error, "ai_governor", "fault adjusting colony designation score; off");
    } else if (changed) {
        g_govDesigAdjusts.fetch_add(1, std::memory_order_relaxed);
    }
    return ret;
}

// Phase 2: Close excess soldier/clerk/trader job slots when vanilla CalcJobMicroChangeCommand emitted no command.
bool GovJobMicroSeh(uint8_t* minister, uint8_t* outCmd, uint8_t* colony, bool* emitted) {
    __try {
        *emitted = false;
        // If vanilla already populated a valid command (_Country != 0xFFFFFFFF), keep it.
        if (*reinterpret_cast<const uint32_t*>(outCmd + 0x20) != 0xFFFFFFFFu)
            return true;
        uint32_t cid = 0;
        uint8_t* country = GovCountryFromMinister(minister, &cid);
        if (!GovIsDefaultAiCountry(country))
            return true;
        const auto pers = GovCountryPersonality(country);
        const auto foodRunway = GovResourceRunway(country, g_govFood);
        const auto energyRunway = GovResourceRunway(country, g_govEnergy);
        const auto cgRunway = GovResourceRunway(country, g_govCg);
        const auto mineralRunway = GovResourceRunway(country, g_govMinerals);
        const auto alloyRunway = GovResourceRunway(country, g_govAlloys);
        const bool amenitiesShort = GovColonyNeedsAmenities(colony);
        const int64_t stability = GovColonyStability(colony);
        const int navalVal = GovCountrySoldierNavalVal(country);

        uint8_t* jdb = *g_govJobs.jobDatabase;
        if (!jdb)
            return true;
        const auto* jids = *reinterpret_cast<const uint32_t* const*>(colony + g_govJobs.jobsData);
        const int32_t jcount = *reinterpret_cast<const int32_t*>(colony + g_govJobs.jobsSize);
        const uint32_t jslots = *reinterpret_cast<const uint32_t*>(jdb + 0x20);
        uint8_t* jlookup = *reinterpret_cast<uint8_t**>(jdb + 0x18);
        if (!jids || jcount <= 0 || jcount > 512 || !jlookup)
            return true;

        const bool hasMaxWf = (g_gov.jobWorkforceLimitOff - g_govJobs.workforce == 0x18);
        for (int i = 0; i < jcount; ++i) {
            const uint32_t jid = jids[i];
            const uint32_t jslot = jid & 0xFFFFFFu;
            if (jslot >= jslots)
                continue;
            uint8_t* job = *reinterpret_cast<uint8_t**>(jlookup + 8 + size_t(jslot) * 16);
            if (!job || *reinterpret_cast<const uint32_t*>(job + 0x10) != jid)
                continue;
            const int64_t wf = *reinterpret_cast<const int64_t*>(job + g_govJobs.workforce);
            const int64_t maxWf = hasMaxWf ? *reinterpret_cast<const int64_t*>(job + g_govJobs.workforce + 8) : 0;
            const int64_t limit = *reinterpret_cast<const int64_t*>(job + g_gov.jobWorkforceLimitOff);
            if (limit <= 0 && maxWf <= 0)
                continue;
            const uint8_t* jtype = *reinterpret_cast<uint8_t* const*>(job + g_govJobs.jobType);
            if (!jtype)
                continue;
            const auto* key = reinterpret_cast<const game::String*>(jtype + aigovernor::kDatabaseObjectKey);
            if (key->size <= 0 || key->size >= 128)
                continue;
            const int64_t target = aigovernor::TargetJobWorkforceLimit(
                std::string_view(key->data(), key->size), limit, pers, foodRunway, stability, navalVal, maxWf,
                amenitiesShort, energyRunway, cgRunway, mineralRunway, alloyRunway);
            if (target >= 0 && target != limit && (target > limit || wf > 0)) {
                *reinterpret_cast<uint32_t*>(outCmd + 0x20) = cid;
                *reinterpret_cast<uint32_t*>(outCmd + 0x24) = jid;
                *reinterpret_cast<int64_t*>(outCmd + 0x28) = target;
                *emitted = true;
                return true;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint8_t* __fastcall GovJobMicroHook(uint8_t* minister, uint8_t* outCmd, uint8_t* colony) {
    uint8_t* ret = reinterpret_cast<GovJobMicroFn>(g_gov.jobMicroFn)(minister, outCmd, colony);
    if (g_govJobMicroFailed.load(std::memory_order_relaxed))
        return ret;
    bool emitted = false;
    if (!GovJobMicroSeh(minister, outCmd, colony, &emitted)) {
        if (!g_govJobMicroFailed.exchange(true))
            Log(LogLevel::Error, "ai_governor", "fault in job micro hook; off");
    } else if (emitted) {
        g_govJobMicroCloses.fetch_add(1, std::memory_order_relaxed);
    }
    return ret;
}

// Phase 3: Adjust building weights before they enter the monthly build plan.
bool GovAdjustBuildPlanSeh(void* strategy, uint8_t** scopedBuildable, int64_t* weight, bool* changed) {
    __try {
        *changed = false;
        if (!scopedBuildable || !*scopedBuildable || !weight || *weight <= 0)
            return true;
        const uint8_t* btype = *reinterpret_cast<uint8_t* const*>(*scopedBuildable + 0x08);
        if (!btype)
            return true;
        const auto* key = reinterpret_cast<const game::String*>(btype + aigovernor::kDatabaseObjectKey);
        if (key->size > 0 && key->size < 128) {
            const std::string_view bkey(key->data(), key->size);
            uint8_t* minister = strategy ? *reinterpret_cast<uint8_t**>(strategy) : nullptr;
            uint8_t* country = GovCountryFromMinister(minister);
            const auto pers = GovCountryPersonality(country);
            uint8_t* colony = nullptr;
            const int64_t openWf = GovBuildableOpenWorkforce(*scopedBuildable, &colony);
            const int64_t stability = GovColonyStability(colony);
            const int navalVal = GovCountrySoldierNavalVal(country);
            const int64_t before = *weight;
            int64_t after = aigovernor::AdjustBuildingPlanWeight(bkey, before, pers, stability, navalVal);
            const bool amenityRecovery = aigovernor::IsAmenityBuilding(bkey) && GovColonyNeedsAmenities(colony);
            if (amenityRecovery)
                after = aigovernor::ScaleFixed(after, 4, 1);
            else
                after = aigovernor::ApplyOpenJobGate(after, openWf, aigovernor::IsAlwaysUsefulBuilding(bkey));
            if (after != before) {
                *weight = after;
                *changed = true;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall GovBuildPlanAppendHook(void* strategy, uint8_t** scopedBuildable, int64_t weight, void* reason) {
    if (!g_govBuildPlanFailed.load(std::memory_order_relaxed)) {
        bool changed = false;
        if (!GovAdjustBuildPlanSeh(strategy, scopedBuildable, &weight, &changed)) {
            if (!g_govBuildPlanFailed.exchange(true))
                Log(LogLevel::Error, "ai_governor", "fault in building build-plan hook; off");
        } else if (changed) {
            g_govBuildPlanAdjusts.fetch_add(1, std::memory_order_relaxed);
        }
    }
    reinterpret_cast<GovBuildAppendFn>(g_gov.estBuildingAppendFn)(strategy, scopedBuildable, weight, reason);
}

// Phase 4a: Deterministic ROI tradition category picker (CAIInteriorMinister::HandleTraditions).
bool GovAdjustTradCatSeh(uint8_t* cat, int64_t* outWeight, uint8_t* country, bool* isAi) {
    __try {
        *isAi = false;
        if (!GovIsDefaultAiCountry(country))
            return true;
        *isAi = true;
        if (cat && outWeight && *outWeight > 0) {
            const auto* key = reinterpret_cast<const game::String*>(cat + aigovernor::kDatabaseObjectKey);
            if (key->size > 0 && key->size < 128) {
                const auto pers = GovCountryPersonality(country);
                *outWeight = aigovernor::AdjustTraditionCategoryWeight(std::string_view(key->data(), key->size),
                                                                       *outWeight, pers);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int64_t* __fastcall GovTradCatWeightHook(uint8_t* cat, int64_t* outWeight, uint8_t* country) {
    int64_t* ret = reinterpret_cast<GovTradWeightFn>(g_gov.tradCatWeightFn)(cat, outWeight, country);
    if (g_govTradFailed.load(std::memory_order_relaxed))
        return ret;
    bool isAi = false;
    if (!GovAdjustTradCatSeh(cat, outWeight, country, &isAi)) {
        if (!g_govTradFailed.exchange(true))
            Log(LogLevel::Error, "ai_governor", "fault adjusting tradition category weight; off");
        g_govTradActiveForAi = false;
        return ret;
    }
    if (isAi)
        g_govTradActiveForAi = true;
    return ret;
}

int __fastcall GovTradPickHook(int count, int64_t* weights, int seed, int fallback) {
    const bool active = g_govTradActiveForAi;
    g_govTradActiveForAi = false;
    if (active && !g_govTradFailed.load(std::memory_order_relaxed) && count > 0 && weights) {
        g_govTradPicks.fetch_add(1, std::memory_order_relaxed);
        return aigovernor::PickBestTechIndex(weights, count, seed);
    }
    return reinterpret_cast<GovTechPickFn>(g_gov.tradPickFn)(count, weights, seed, fallback);
}

// Phase 4b: Deterministic ROI ascension perk picker (CAIInteriorMinister::HandleAscensionPerks).
bool GovAdjustPerkSeh(uint8_t* perk, int64_t* outWeight, uint8_t* country, bool* isAi) {
    __try {
        *isAi = false;
        if (!GovIsDefaultAiCountry(country))
            return true;
        *isAi = true;
        if (perk && outWeight && *outWeight > 0) {
            const auto* key = reinterpret_cast<const game::String*>(perk + aigovernor::kDatabaseObjectKey);
            if (key->size > 0 && key->size < 128) {
                *outWeight = aigovernor::AdjustAscensionPerkWeight(std::string_view(key->data(), key->size), *outWeight);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int64_t* __fastcall GovPerkWeightHook(uint8_t* perk, int64_t* outWeight, uint8_t* country) {
    int64_t* ret = reinterpret_cast<GovTradWeightFn>(g_gov.perkWeightFn)(perk, outWeight, country);
    if (g_govPerkFailed.load(std::memory_order_relaxed))
        return ret;
    bool isAi = false;
    if (!GovAdjustPerkSeh(perk, outWeight, country, &isAi)) {
        if (!g_govPerkFailed.exchange(true))
            Log(LogLevel::Error, "ai_governor", "fault adjusting ascension perk weight; off");
        g_govPerkActiveForAi = false;
        return ret;
    }
    if (isAi)
        g_govPerkActiveForAi = true;
    return ret;
}

int __fastcall GovPerkPickHook(int count, int64_t* weights, int seed, int fallback) {
    const bool active = g_govPerkActiveForAi;
    g_govPerkActiveForAi = false;
    if (active && !g_govPerkFailed.load(std::memory_order_relaxed) && count > 0 && weights) {
        g_govPerkPicks.fetch_add(1, std::memory_order_relaxed);
        return aigovernor::PickBestTechIndex(weights, count, seed);
    }
    return reinterpret_cast<GovTechPickFn>(g_gov.perkPickFn)(count, weights, seed, fallback);
}

// Phase 5a: Building upgrade build-plan weight steering (EstimateUpgradesAndRepairs).
bool GovAdjustUpgradePlanSeh(void* strategy, uint8_t** scopedBuildable, int64_t* weight, bool* changed) {
    __try {
        *changed = false;
        if (!scopedBuildable || !*scopedBuildable || !weight || *weight <= 0)
            return true;
        const uint8_t* btype = *reinterpret_cast<uint8_t* const*>(*scopedBuildable + 0x08);
        if (!btype)
            return true;
        const auto* key = reinterpret_cast<const game::String*>(btype + aigovernor::kDatabaseObjectKey);
        if (key->size > 0 && key->size < 128) {
            const std::string_view bkey(key->data(), key->size);
            uint8_t* minister = strategy ? *reinterpret_cast<uint8_t**>(strategy) : nullptr;
            uint8_t* country = GovCountryFromMinister(minister);
            const auto pers = GovCountryPersonality(country);
            uint8_t* colony = nullptr;
            const int64_t openWf = GovBuildableOpenWorkforce(*scopedBuildable, &colony);
            const int64_t stability = GovColonyStability(colony);
            const int navalVal = GovCountrySoldierNavalVal(country);
            const int64_t before = *weight;
            int64_t after = aigovernor::AdjustUpgradePlanWeight(bkey, before, pers, stability, navalVal);
            const bool amenityRecovery = aigovernor::IsAmenityBuilding(bkey) && GovColonyNeedsAmenities(colony);
            if (amenityRecovery)
                after = aigovernor::ScaleFixed(after, 4, 1);
            else
                after = aigovernor::ApplyOpenJobGate(after, openWf, aigovernor::IsAlwaysUsefulBuilding(bkey));
            if (after != before) {
                *weight = after;
                *changed = true;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall GovUpgradePlanAppendHook(void* strategy, uint8_t** scopedBuildable, int64_t weight, void* reason) {
    if (!g_govUpgradePlanFailed.load(std::memory_order_relaxed)) {
        bool changed = false;
        if (!GovAdjustUpgradePlanSeh(strategy, scopedBuildable, &weight, &changed)) {
            if (!g_govUpgradePlanFailed.exchange(true))
                Log(LogLevel::Error, "ai_governor", "fault in building upgrade build-plan hook; off");
        } else if (changed) {
            g_govUpgradeAdjusts.fetch_add(1, std::memory_order_relaxed);
        }
    }
    reinterpret_cast<GovBuildAppendFn>(g_gov.upgradeAppendFn)(strategy, scopedBuildable, weight, reason);
}

// Phase 5b + 7: District build-plan weight steering + overbuilding gate.
bool GovAdjustDistrictPlanSeh(void* strategy, uint8_t** scopedBuildable, int64_t* weight, bool* changed) {
    __try {
        *changed = false;
        if (!scopedBuildable || !*scopedBuildable || !weight || *weight <= 0)
            return true;
        const uint8_t* dtype = *reinterpret_cast<uint8_t* const*>(*scopedBuildable + 0x08);
        if (!dtype)
            return true;
        const auto* key = reinterpret_cast<const game::String*>(dtype + aigovernor::kDatabaseObjectKey);
        if (key->size > 0 && key->size < 128) {
            const std::string_view dkey(key->data(), key->size);
            uint8_t* minister = strategy ? *reinterpret_cast<uint8_t**>(strategy) : nullptr;
            uint8_t* country = GovCountryFromMinister(minister);
            const bool excessFood = (GovResourceRunway(country, g_govFood) == aigovernor::Runway::Surplus);
            const int64_t openWf = GovBuildableOpenWorkforce(*scopedBuildable);
            if (aigovernor::ShouldSkipDistrict(dkey, openWf, excessFood)) {
                *weight = 0; // AppendToBuildPlan rejects weight <= 1.0 and frees scopedBuildable cleanly
                *changed = true;
                return true;
            }
            const auto pers = GovCountryPersonality(country);
            const int64_t before = *weight;
            int64_t after = aigovernor::AdjustDistrictPlanWeight(dkey, before, pers);
            after = aigovernor::ApplyOpenJobGate(after, openWf, false);
            if (after != before) {
                *weight = after;
                *changed = true;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall GovDistrictPlanAppendHook(void* strategy, uint8_t** scopedBuildable, int64_t weight, void* reason) {
    if (!g_govDistrictPlanFailed.load(std::memory_order_relaxed)) {
        bool changed = false;
        if (!GovAdjustDistrictPlanSeh(strategy, scopedBuildable, &weight, &changed)) {
            if (!g_govDistrictPlanFailed.exchange(true))
                Log(LogLevel::Error, "ai_governor", "fault in district build-plan hook; off");
        } else if (changed) {
            g_govDistrictAdjusts.fetch_add(1, std::memory_order_relaxed);
        }
    }
    reinterpret_cast<GovBuildAppendFn>(g_gov.estDistrictAppendFn)(strategy, scopedBuildable, weight, reason);
}

// Phase 12: Skip planetary ascension until the AI empire has both an Ascension Path perk AND
// an appropriate world-density perk (Ecumenopolis / Hive / Machine / Voidborn), saving unity for traditions.
bool GovAllowPlanetaryAscensionSeh(uint8_t* minister, bool* allow) {
    __try {
        *allow = true;
        uint8_t* country = GovCountryFromMinister(minister);
        if (!GovIsDefaultAiCountry(country))
            return true;
        const int32_t count = *reinterpret_cast<const int32_t*>(country + g_gov.ascensionPerksSizeOff);
        auto** data = *reinterpret_cast<uint8_t***>(country + g_gov.ascensionPerksSizeOff - 0xC);
        if (count <= 0 || count > 32 || !data) {
            *allow = false;
            return true;
        }
        bool hasPath = false;
        bool hasWorld = false;
        for (int i = 0; i < count; ++i) {
            const uint8_t* perk = data[i];
            if (!perk)
                continue;
            const auto* key = reinterpret_cast<const game::String*>(perk + aigovernor::kDatabaseObjectKey);
            if (key->size <= 0 || key->size >= 128)
                continue;
            const std::string_view sv(key->data(), key->size);
            if (aigovernor::IsAscensionPathPerk(sv))
                hasPath = true;
            if (aigovernor::IsWorldAscensionPerk(sv))
                hasWorld = true;
        }
        *allow = (hasPath && hasWorld);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall GovPlanetaryAscensionHook(uint8_t* minister) {
    if (!g_govPlanetaryAscFailed.load(std::memory_order_relaxed)) {
        bool allow = true;
        if (!GovAllowPlanetaryAscensionSeh(minister, &allow)) {
            if (!g_govPlanetaryAscFailed.exchange(true))
                Log(LogLevel::Error, "ai_governor", "fault in planetary ascension gate; off");
        } else if (!allow) {
            return;
        }
    }
    reinterpret_cast<GovUpkeepCacheFn>(g_gov.planetaryAscensionFn)(minister);
}

// The registry restores all calls together. Restore only inline branches changed
// for the governor, leaving separately enabled build-plan settings in place.
bool g_govPatchedMulti = false, g_govPatchedSkip = false;

void GovCommitted(bool ok, const char*, void*) {
    if (!ok) {
        auto restore = [](uint8_t* at, size_t size) {
            uint8_t bytes[4];
            locate::OriginalBytes(at, size, bytes);
            if (!WriteCode(at, bytes, size))
                Log(LogLevel::Error, "ai_governor", "failed to restore build plan branch +%llX", Rva(at));
        };
        if (g_govPatchedMulti)
            restore(g_ai.planMultiBuildJump, 2);
        if (g_govPatchedSkip)
            restore(g_ai.planStopJump + 2, 4);
        g_govPatchedMulti = g_govPatchedSkip = false;
        Log(LogLevel::Error, "ai_governor", "hook installation failed; off");
        return;
    }
    if (g_govPatchedMulti)
        g_planMulti = true;
    Log(LogLevel::Info, "ai_governor", "on (tech +%llX, trad +%llX, perk +%llX, planetary ascension +%llX)",
        Rva(g_gov.techPickCall), Rva(g_gov.tradPickCall), Rva(g_gov.perkPickCall), Rva(g_gov.planetaryAscensionCall));
}

void InstallEconomicGovernor(const locate::Image& img, bool addMulti, bool addSkip) {
    std::string error;
    aiplanetautomation::Locations pa;
    if (!aiplanetautomation::Locate(img, pa, error) ||
        !aihousingneed::Locate(img, g_govJobs, error) ||
        !fleetautomation::LocateCountryType(img, g_govCountryTypeOff, error) ||
        !aigovernor::Locate(img, pa.function, g_gov, error)) {
        Log(LogLevel::Error, "ai_governor", "%s; off", error.c_str());
        return;
    }
    g_govHumansOff = pa.humans;
    if (g_ai.countryPersonality == 0) {
        std::string persErr;
        locate::LocateOpportunist(img, g_ai, persErr);
    }
    g_govPersonalityOff = g_ai.countryPersonality;
    {
        std::string sdErr;
        g_govSdOk = stockpiledecay::Locate(img, g_govSd, sdErr);
    }

    // Stub for designation score: pass lambda_3* (rsi) in rcx (has strategy at +0, lambda_1 at +8)
    // and CColonyType* (r15) in r9 to GovDesigScoreHook.
    Code desigStub;
    desigStub.Put({0x48, 0x8B, 0xCE}); // mov rcx, rsi
    desigStub.Put({0x4D, 0x8B, 0xCF}); // mov r9, r15
    desigStub.JumpTo(reinterpret_cast<void*>(&GovDesigScoreHook));
    uint8_t* stubMem = PlaceStub(desigStub, g_gov.desigScoreCall);
    const uint32_t group = g_hooks.BeginGroup("ai_governor", &GovCommitted);
    auto stage = [group](uint8_t* call, auto hook) {
        return RegisterCallHook("ai_governor", call, reinterpret_cast<void*>(hook), nullptr,
                                hooks::Role::Replace, hooks::kFlagDirectOriginal, 0, group);
    };
    if (!stubMem || !stage(g_gov.desigScoreCall, stubMem) ||
        !stage(g_gov.techWeightCall, &GovTechWeightHook) || !stage(g_gov.techPickCall, &GovTechPickHook) ||
        !stage(g_gov.upkeepCacheCall, &GovUpkeepCacheHook) || !stage(g_gov.jobMicroCall, &GovJobMicroHook) ||
        !stage(g_gov.estBuildingAppendCall, &GovBuildPlanAppendHook) ||
        !stage(g_gov.tradCatWeightCall, &GovTradCatWeightHook) || !stage(g_gov.tradPickCall, &GovTradPickHook) ||
        !stage(g_gov.perkWeightCall, &GovPerkWeightHook) || !stage(g_gov.perkPickCall, &GovPerkPickHook) ||
        !stage(g_gov.upgradeAppendCall, &GovUpgradePlanAppendHook) ||
        !stage(g_gov.estDistrictAppendCall, &GovDistrictPlanAppendHook) ||
        !stage(g_gov.planetaryAscensionCall, &GovPlanetaryAscensionHook) ||
        (addMulti && !g_planKeep && !stage(g_ai.planClearCall, &PlanClearHook)) ||
        (addMulti && !stage(g_ai.planCheckCall, &PlanCheckHook))) {
        g_hooks.AbortGroup(group);
        return;
    }
    if (addMulti) {
        const uint8_t fallthrough[] = {0x90, 0x90};
        g_govPatchedMulti = WriteCode(g_ai.planMultiBuildJump, fallthrough, sizeof(fallthrough));
        if (!g_govPatchedMulti) {
            g_hooks.AbortGroup(group);
            return;
        }
    }
    if (addSkip) {
        g_govPatchedSkip = InstallPlanSkipFix();
        if (!g_govPatchedSkip)
            g_hooks.AbortGroup(group);
    }
}
