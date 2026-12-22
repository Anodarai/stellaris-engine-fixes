#pragma once

// Pure C++ decision logic for [ai_fixes] economic_governor (re/ai_governor_design.md).
// No game-memory access, so every rule is unit-tested offline in locate_test / validate_builds.

#include "../numeric/numericmath.h"
#include <algorithm>
#include <cstdint>
#include <string_view>

namespace aigovernor {

constexpr int64_t kFixedScale = 100000; // CFixedPoint 1.0
constexpr int64_t kMaxSafeFixed = 0x00003FFFFFFFFFFFLL;

inline int64_t ScaleFixed(int64_t value, int64_t num, int64_t den) {
    if (den <= 0 || value == 0)
        return 0;
    // Stockpile shares can overflow even the remainder product before division.
    return (std::clamp)(numeric::MulDiv(value, num, den), -kMaxSafeFixed, kMaxSafeFixed);
}

// Multiplier (numerator / 4) applied to vanilla CTechnologyStatus::GetAIWeight for default AI empires.
// Preserves personality/ethic modifiers while prioritizing compounding economic, pop-growth, orbital,
// and building-tier technologies.
inline int TechWeightNum4(std::string_view key) {
    // Tier S (x64 = 256/4): Pop growth & assembly — compounds from 2200 onward.
    static constexpr std::string_view kTierS[] = {
        "tech_robotic_workers",       "tech_droid_workers",         "tech_synthetic_workers",
        "tech_cloning",               "tech_gene_tailoring",        "tech_gene_expressions",
        "tech_epigenetic_triggers",   "tech_machine_template_system", "tech_robomodding",
        "tech_robot_assembly_complex", "tech_mega_assembly",        "tech_gene_crops",
        "tech_nano_vitality_purifiers", "tech_frontier_health",     "tech_frontier_hospital",
    };
    for (std::string_view t : kTierS) {
        if (key == t)
            return 256;
    }

    // Tier A (x32 = 128/4): Orbital megastructures, habitats, arkship tiers.
    static constexpr std::string_view kTierA[] = {
        "tech_orbital_arc_furnace", "tech_dyson_swarm",       "tech_orbital_ring_tier_1",
        "tech_orbital_ring_tier_2", "tech_orbital_ring_tier_3", "tech_habitat_1",
        "tech_habitat_2",           "tech_habitat_3",         "tech_mega_engineering",
        "tech_arkship_tier_2",      "tech_arkship_tier_3",    "tech_nomads_mechanized_mining",
    };
    for (std::string_view t : kTierA) {
        if (key == t)
            return 128;
    }

    // Tier B (x16 = 64/4): Building tiers, output multipliers, build speed, capitals, refineries, ascension gates.
    static constexpr std::string_view kTierB[] = {
        "tech_alloys_1",                 "tech_alloys_2",                 "tech_luxuries_1",
        "tech_luxuries_2",               "tech_basic_science_lab_2",      "tech_basic_science_lab_3",
        "tech_global_research_initiative", "tech_mineral_purification_1", "tech_mineral_purification_2",
        "tech_power_hub_1",              "tech_power_hub_2",              "tech_food_processing_1",
        "tech_food_processing_2",        "tech_colonial_centralization",  "tech_galactic_administration",
        "tech_administrative_ai",        "tech_self_aware_logic",         "tech_sapient_ai",
        "tech_positronic_implants",      "tech_assembly_pattern",         "tech_construction_templates",
        "tech_planetary_infrastructure_1", "tech_planetary_infrastructure_2",
        "tech_mine_volatile_motes",      "tech_mine_exotic_gases",        "tech_mine_rare_crystals",
        "tech_volatile_motes",           "tech_exotic_gases",             "tech_rare_crystals",
        "tech_powered_exoskeletons",     "tech_mining_1",                 "tech_mining_2",
        "tech_mining_3",                 "tech_power_plant_1",            "tech_power_plant_2",
        "tech_power_plant_3",            "tech_power_plant_4",            "tech_eco_simulation",
        "tech_hydroponics",              "tech_space_mining_1",           "tech_space_mining_2",
        "tech_space_mining_3",           "tech_space_mining_4",           "tech_space_mining_5",
        "tech_space_science_1",          "tech_space_science_2",          "tech_space_science_3",
        "tech_space_science_4",          "tech_space_science_5",          "tech_integrated_cybernetics",
        "tech_psionic_theory",           "tech_ascension_theory",         "tech_terrestrial_sculpting",
        "tech_climate_restoration",      "tech_housing_2",                "tech_global_production_strategy",
    };
    for (std::string_view t : kTierB) {
        if (key == t)
            return 64;
    }

    // Tier D (x0.25 = 1/4): Low-ROI filler techs that stall early/mid snowball.
    static constexpr std::string_view kTierD[] = {
        "tech_ground_defense_planning", "tech_global_defense_grid",
        "tech_embassy_complex",         "tech_subdermal_stimulation",
        "tech_tracking_implants",
    };
    for (std::string_view t : kTierD) {
        if (key == t)
            return 1;
    }
    return 4; // 1.0x neutral
}

inline int64_t AdjustTechWeight(std::string_view key, int64_t nativeWeight) {
    if (nativeWeight <= 0)
        return nativeWeight;
    return ScaleFixed(nativeWeight, TechWeightNum4(key), 4);
}

// Deterministic argmax over tech alternative weights (ties broken by seed).
inline int PickBestTechIndex(const int64_t* weights, int count, int seed) {
    if (!weights || count <= 0)
        return 0;
    int best = 0;
    int64_t bestW = weights[0];
    int ties = 1;
    for (int i = 1; i < count; ++i) {
        if (weights[i] > bestW) {
            bestW = weights[i];
            best = i;
            ties = 1;
        } else if (weights[i] == bestW) {
            ++ties;
            const uint32_t h = static_cast<uint32_t>(seed) ^ (static_cast<uint32_t>(i) * 2654435761u);
            if ((h % static_cast<uint32_t>(ties)) == 0)
                best = i;
        }
    }
    return best;
}

enum class Personality : uint8_t {
    Balanced = 0,
    Trade,
    Science,
    Militarist,
    Spiritual,
    Gestalt,
};

// Phase 9: Resource runway state ("am I likely to run out of this resource soon?").
// Uses both stockpile and net monthly balance so we only trim/suppress when runway is genuinely safe,
// and actively reopen jobs / boost designations when runway is short.
enum class Runway : uint8_t {
    Short = 0,   // net < 0 with < 18 months runway at current drain
    Normal = 1,  // 18-36 months runway, unused (0/0), or building up stockpile
    Surplus = 2, // net >= 0 with >= 2,500 stock (or >= 1,500 with >= 25/mo), or >= 36 months runway with >= 4,000 stock
};

inline Runway ClassifyRunway(int64_t stock, int64_t netMonthly) {
    if (netMonthly < 0) {
        const uint64_t drain = uint64_t{0} - static_cast<uint64_t>(netMonthly);
        const uint64_t months = stock > 0 ? static_cast<uint64_t>(stock) / drain : 0;
        if (months < 18)
            return Runway::Short;
        if (stock >= 4000LL * kFixedScale && months >= 36)
            return Runway::Surplus;
        return Runway::Normal;
    }
    if (netMonthly == 0)
        return stock >= 3000LL * kFixedScale ? Runway::Surplus : Runway::Normal;
    if (stock >= 2500LL * kFixedScale || (stock >= 1500LL * kFixedScale && netMonthly >= 25LL * kFixedScale))
        return Runway::Surplus;
    return Runway::Normal;
}

inline Personality ClassifyPersonality(std::string_view key) {
    if (key == "peaceful_traders" || key == "ruthless_capitalists" || key == "decadent_capitalists")
        return Personality::Trade;
    if (key == "erudite_explorers")
        return Personality::Science;
    if (key == "fanatic_purifiers" || key == "devouring_swarm" || key == "exterminators" ||
        key == "honorbound_warriors" || key == "hegemonic_imperialists" || key == "metalhead" ||
        key == "democratic_crusaders" || key == "slaving_despots") {
        return Personality::Militarist;
    }
    if (key == "evangelising_zealots" || key == "spiritual_seekers" || key == "utopian_missionaries")
        return Personality::Spiritual;
    if (key == "hive_mind" || key == "hive_mind_friend" || key == "machine_intelligence" ||
        key == "assimilators" || key == "servitors") {
        return Personality::Gestalt;
    }
    return Personality::Balanced;
}

// Designation score adjustment inside CAIEconomicStrategy::UpdatePlanetDesignations.
// Suppresses peacetime fortress/trade spam for non-trade empires, steers factory/farming/generator
// designations using live resource runway, and boosts research/foundry worlds by personality.
inline int64_t AdjustDesignationScore(std::string_view key, int64_t score,
                                      Personality pers = Personality::Balanced,
                                      Runway cgRunway = Runway::Normal,
                                      Runway foodRunway = Runway::Normal,
                                      Runway energyRunway = Runway::Normal,
                                      Runway mineralRunway = Runway::Normal,
                                      Runway alloyRunway = Runway::Normal) {
    const bool essentialsShort = cgRunway == Runway::Short || foodRunway == Runway::Short ||
                                 energyRunway == Runway::Short || mineralRunway == Runway::Short;
    if (key == "col_city" || key == "col_urban" || key == "col_hab_trade" || key == "col_ecu_trade" ||
        key == "col_ring_trade") {
        if (pers == Personality::Trade)
            return score > 0 ? ScaleFixed(score, 3, 2) : score + 3 * kFixedScale;
        if (score > 0)
            return score / 16;
        return score - 10 * kFixedScale;
    }
    if (key == "col_fortress" || key == "col_nomad_fortress" || key == "col_habitat_fortress" ||
        key == "col_resort" || key == "col_penal") {
        if (score > 0)
            return score / 16;
        return score - 10 * kFixedScale;
    }
    if (key == "col_factory" || key == "col_ecu_factory" || key == "col_habitat_factory" ||
        key == "col_nomad_factory") {
        if (cgRunway == Runway::Surplus)
            return score > 0 ? std::max<int64_t>(1, score / 32) : score - 12 * kFixedScale;
        if (cgRunway == Runway::Short)
            return score > 0 ? ScaleFixed(score, 3, 1) : score + 5 * kFixedScale;
    }
    if (key == "col_farming" || key == "col_ring_farming" || key == "col_habitat_farming" ||
        key == "col_habitat_gestalt_farming" || key == "col_nomad_farming" || key == "col_wilderness_farming") {
        if (foodRunway == Runway::Surplus)
            return score > 0 ? std::max<int64_t>(1, score / 8) : score - 6 * kFixedScale;
        if (foodRunway == Runway::Short)
            return score > 0 ? ScaleFixed(score, 3, 1) : score + 5 * kFixedScale;
    }
    if (((key == "col_generator" || key == "col_habitat_energy" || key == "col_ring_generator" ||
          key == "col_nomad_generator" || key == "col_wilderness_generator") &&
         energyRunway == Runway::Short) ||
        ((key == "col_mining" || key == "col_habitat_mining" || key == "col_wilderness_mining") &&
         mineralRunway == Runway::Short)) {
        return score > 0 ? ScaleFixed(score, 4, 1) : score + 5 * kFixedScale;
    }
    if (key == "col_research" || key == "col_habitat_research" || key == "col_nomad_research" ||
        key == "col_ring_research" || key == "col_ecu_research") {
        if (essentialsShort || alloyRunway == Runway::Short)
            return score;
        if (score > 0)
            return ScaleFixed(score, pers == Personality::Science ? 4 : 3, 1);
        return score + 5 * kFixedScale;
    }
    if (key == "col_foundry" || key == "col_mac_foundry" || key == "col_hiv_foundry" ||
        key == "col_habitat_foundry" || key == "col_nomad_foundry" || key == "col_ecu_foundry") {
        if (essentialsShort)
            return score;
        if (score > 0)
            return ScaleFixed(score, pers == Personality::Militarist ? 5 : 4, 1);
        return score + 6 * kFixedScale;
    }
    if (!essentialsShort && alloyRunway != Runway::Short && pers == Personality::Spiritual &&
        (key == "col_bureau_spiritualist" || key == "col_bureau" || key == "col_ecu_spiritualist")) {
        if (score > 0)
            return ScaleFixed(score, 2, 1);
        return score + 3 * kFixedScale;
    }
    return score;
}

// Spread up to stockpile[r] / horizonMonths into active upkeep budget categories. Permanent
// upkeep needs a recurring surplus, so the bonus can use at most half the current net income.
inline int DistributeStockpileUpkeep(int64_t* const* categoryBudgets, int numCategories, int numResources,
                                     const int64_t* stockpiles, const int64_t* monthlyBalance,
                                     int horizonMonths = 120) {
    if (!categoryBudgets || !stockpiles || !monthlyBalance ||
        numCategories <= 0 || numResources <= 0 || horizonMonths <= 0)
        return 0;
    int boostedResources = 0;
    for (int r = 0; r < numResources; ++r) {
        const int64_t stock = stockpiles[r];
        if (stock <= 0 || monthlyBalance[r] <= 0)
            continue;
        const int64_t bonus = (std::min)(stock / horizonMonths, monthlyBalance[r] / 2);
        if (bonus <= 0)
            continue;
        int64_t total = 0;
        for (int c = 0; c < numCategories; ++c) {
            if (!categoryBudgets[c])
                continue;
            const int64_t v = categoryBudgets[c][r];
            if (v > 0) {
                if (total <= kMaxSafeFixed - v)
                    total += v;
                else
                    total = kMaxSafeFixed;
            }
        }
        if (total > 0) {
            for (int c = 0; c < numCategories; ++c) {
                if (!categoryBudgets[c])
                    continue;
                const int64_t v = categoryBudgets[c][r];
                if (v > 0) {
                    const int64_t add = ScaleFixed(bonus, v, total);
                    if (categoryBudgets[c][r] <= kMaxSafeFixed - add)
                        categoryBudgets[c][r] += add;
                }
            }
            ++boostedResources;
        }
    }
    return boostedResources;
}

// Phase 8: Evaluates whether 100 soldier workforce (+4 naval cap) saves more in fleet over-cap upkeep
// than its opportunity cost + soldier upkeep (~12 energy-equivalent/month).
// Over-cap fleet upkeep scales as used/max; raising max -> max + 4 saves roughly:
//   saved ≈ (2.5 * used) * (used/max - used/(max+4)) = 10 * used^2 / (max * (max + 4)).
// Returns: +1 (strongly worth reopening soldiers), 0 (keep existing soldiers), -1 (close if stable).
inline int SoldierNavalCapValue(int64_t usedNavalCap, int64_t maxNavalCap) {
    if (usedNavalCap <= 0 || maxNavalCap <= 0 || usedNavalCap <= maxNavalCap)
        return -1;
    const int64_t u = usedNavalCap / kFixedScale;
    const int64_t m = maxNavalCap / kFixedScale;
    if (u <= m || m <= 0)
        return -1;
    const int64_t denom = m * (m + 4);
    if (denom <= 0)
        return -1;
    const int64_t saved = (10 * u * u) / denom;
    if (saved >= 15)
        return 1;
    if (saved >= 11)
        return 0;
    return -1;
}

// Phase 2 + 7 + 8 + 9: Job-slot micro for default AI empires.
// Returns the desired CFixedPoint _WorkforceLimit (>= 0) if this job should be changed, or -1 to leave unchanged.
// Prefer native job commands. Keep amenities jobs available when needed and reopen the
// jobs producing a resource with a short runway before enforcing discretionary cuts.
inline int64_t TargetJobWorkforceLimit(std::string_view jobKey, int64_t currentLimit,
                                       Personality pers = Personality::Balanced,
                                       Runway foodRunway = Runway::Normal,
                                       int64_t colonyStability = 60 * kFixedScale, int soldierNavalVal = -1,
                                       int64_t maxWorkforce = 0, bool amenitiesShort = false,
                                       Runway energyRunway = Runway::Normal, Runway cgRunway = Runway::Normal,
                                       Runway mineralRunway = Runway::Normal, Runway alloyRunway = Runway::Normal) {
    constexpr int64_t kStep = 200 * kFixedScale;
    const bool trader = jobKey == "trader" || jobKey == "logistics_drone";
    const bool amenityJob = trader || jobKey == "clerk" || jobKey == "entertainer" ||
                            jobKey == "duelist" || jobKey == "maintenance_drone" ||
                            jobKey == "wilderness_maintenance_drone";
    if ((amenitiesShort && amenityJob) ||
        (energyRunway == Runway::Short && (trader || jobKey == "technician" || jobKey == "technician_drone")) ||
        (cgRunway == Runway::Short && (jobKey == "artisan" || jobKey == "artisan_drone" || jobKey == "artificer")) ||
        (mineralRunway == Runway::Short && (jobKey == "miner" || jobKey == "mining_drone")) ||
        (alloyRunway == Runway::Short && (jobKey == "metallurgist" || jobKey == "fabricator" || jobKey == "alloy_drone") &&
         foodRunway != Runway::Short && mineralRunway != Runway::Short)) {
        return maxWorkforce > currentLimit ? (std::min)(maxWorkforce, currentLimit + kStep) : -1;
    }
    if (jobKey == "soldier" || jobKey == "warrior_drone") {
        if (soldierNavalVal > 0 && !amenitiesShort && colonyStability >= 40 * kFixedScale) {
            if (maxWorkforce > currentLimit)
                return std::min<int64_t>(maxWorkforce, currentLimit + kStep);
            return -1;
        }
        if (soldierNavalVal >= 0 || colonyStability < 40 * kFixedScale)
            return -1; // Preserve native garrison decisions, including revolt crackdowns.
        return currentLimit > 0 ? 0 : -1;
    }
    if (jobKey == "farmer" || jobKey == "agri_drone") {
        if (foodRunway == Runway::Short) {
            if (maxWorkforce > currentLimit)
                return std::min<int64_t>(maxWorkforce, currentLimit + kStep);
            return -1;
        }
        if (foodRunway == Runway::Surplus && currentLimit > 0)
            return currentLimit > kStep ? (currentLimit - kStep) : 0;
        return -1;
    }
    if (currentLimit <= 0)
        return -1;
    if (jobKey == "clerk")
        return 0;
    if (pers == Personality::Trade && jobKey == "trader")
        return -1;
    if (trader && currentLimit > kStep)
        return kStep;
    return -1;
}

inline bool IsAmenityBuilding(std::string_view key) {
    return key == "building_holo_theatres" || key == "building_hyper_entertainment_forum" ||
           key == "building_drone_storage" || key == "building_hive_warren" ||
           key == "building_expanded_warren" || key == "building_drone_megastorage" ||
           key == "building_maintenance_depot" || key == "building_luxury_residence" ||
           key == "building_paradise_dome" || key == "building_communal_housing" ||
           key == "building_communal_housing_large";
}

// Phase 7: Buildings that are always worth building even when a colony already has open jobs
// (pop assembly, capitals, and % output-multiplier buildings).
inline bool IsAlwaysUsefulBuilding(std::string_view buildingKey) {
    static constexpr std::string_view kExempt[] = {
        "building_robot_assembly_plant",      "building_robot_assembly_complex",
        "building_clone_vats",                "building_spawning_pool",
        "building_offspring_nest",            "building_machine_assembly_plant",
        "building_machine_assembly_complex",  "building_genomic_facility",
        "building_clinic",                    "building_hospital",
        "building_research_institute",        "building_ministry_production",
        "building_production_center",         "building_foundry_efficiency_1",
        "building_mineral_purification_plant","building_mineral_purification_hub",
        "building_energy_grid",               "building_energy_nexus",
        "building_food_processing_facility",  "building_food_processing_center",
        "building_galactic_stock_exchange",   "building_capital",
        "building_major_capital",             "building_system_capital",
        "building_imperial_capital",          "building_research_lab_1",
        "building_research_lab_2",            "building_research_lab_3",
        "building_research_institute",        "building_foundry_1",
        "building_foundry_2",                 "building_foundry_3",
        "building_ministry_production",
    };
    for (std::string_view b : kExempt) {
        if (buildingKey == b)
            return true;
    }
    return false;
}

// Phase 10: Idle-pop jobs whose presence means a colony has pops waiting for real jobs (never gate it).
inline bool IsIdleJob(std::string_view jobKey) {
    return jobKey == "civilian" || jobKey == "unemployed" || jobKey == "unemployed_slave" ||
           jobKey == "unemployed_drone" || jobKey == "unemployed_robot" || jobKey == "servant";
}

// Phase 10: Jobs vanilla intentionally leaves unfilled when crime/amenities are fine (e.g. capital enforcers).
inline bool IsIgnoredOpenJob(std::string_view jobKey) {
    return jobKey == "enforcer" || jobKey == "patrol_drone" || jobKey == "telepath" ||
           jobKey == "maintenance_drone" || jobKey == "colonist" || jobKey == "criminal" ||
           jobKey == "deviant_drone" || jobKey == "corrupt_drone";
}

// Phase 7 + 10: Penalizes non-exempt building/upgrade weights only when a colony has many empty productive jobs.
inline int64_t ApplyOpenJobGate(int64_t weight, int64_t openWorkforce, bool exempt) {
    if (exempt || weight <= 0 || openWorkforce < 500 * kFixedScale)
        return weight;
    if (openWorkforce >= 1000 * kFixedScale)
        return std::max<int64_t>(1, weight / 16);
    return std::max<int64_t>(1, weight / 4);
}

// Phase 7 + 10: Skip adding non-harvest districts only when 600+ productive job slots are empty (and no idle pops),
// or skip farming districts altogether when food runway is already in surplus.
inline bool ShouldSkipDistrict(std::string_view districtKey, int64_t openWorkforce, bool excessFood = false) {
    if (excessFood && (districtKey == "district_farming" || districtKey == "district_farming_uncapped" ||
                       districtKey == "district_rw_farming" || districtKey == "district_hab_food")) {
        return true;
    }
    return openWorkforce >= 600 * kFixedScale && districtKey != "district_ark_harvest";
}

// Phase 3 + 8: Building build-plan weight adjustment (CAIEconomicStrategy::EstimateAndAppendToBuildPlan<CBuildableBuilding>).
// Prioritizes pop assembly #1 from year 2200, boosts core research/alloy/efficiency/capital buildings,
// lets trade personalities build commercial/stock-exchange buildings, keeps strongholds when unstable
// or over naval cap, and suppresses peacetime spam.
inline int64_t AdjustBuildingPlanWeight(std::string_view buildingKey, int64_t weight,
                                        Personality pers = Personality::Balanced,
                                        int64_t colonyStability = 60 * kFixedScale, int soldierNavalVal = -1) {
    if (weight <= 0)
        return weight;
    static constexpr std::string_view kPopAssembly[] = {
        "building_robot_assembly_plant",  "building_robot_assembly_complex",
        "building_clone_vats",            "building_spawning_pool",
        "building_offspring_nest",        "building_machine_assembly_plant",
        "building_machine_assembly_complex", "building_genomic_facility",
        "building_clinic",                "building_hospital",
    };
    for (std::string_view b : kPopAssembly) {
        if (buildingKey == b)
            return ScaleFixed(weight, 20, 1);
    }

    if ((buildingKey == "building_stronghold" || buildingKey == "building_fortress") &&
        (colonyStability < 40 * kFixedScale || soldierNavalVal >= 0)) {
        return weight; // keep strongholds on unstable worlds or when over naval cap
    }

    if (pers == Personality::Trade) {
        if (buildingKey == "building_galactic_stock_exchange")
            return ScaleFixed(weight, 6, 1);
        if (buildingKey == "building_commercial_zone" || buildingKey == "building_commercial_megaplex")
            return ScaleFixed(weight, 3, 1);
    }

    if (pers == Personality::Science &&
        (buildingKey == "building_research_lab_1" || buildingKey == "building_research_lab_2" ||
         buildingKey == "building_research_lab_3" || buildingKey == "building_research_institute")) {
        return ScaleFixed(weight, 5, 1);
    }
    if (pers == Personality::Militarist &&
        (buildingKey == "building_foundry_1" || buildingKey == "building_foundry_2" ||
         buildingKey == "building_foundry_3" || buildingKey == "building_ministry_production")) {
        return ScaleFixed(weight, 5, 1);
    }

    static constexpr std::string_view kCoreProd[] = {
        "building_research_lab_1",         "building_research_lab_2",
        "building_research_lab_3",         "building_research_institute",
        "building_foundry_1",              "building_foundry_2",
        "building_foundry_3",              "building_ministry_production",
        "building_production_center",      "building_foundry_efficiency_1",
        "building_mineral_purification_plant", "building_mineral_purification_hub",
        "building_energy_grid",            "building_energy_nexus",
        "building_food_processing_facility", "building_food_processing_center",
        "building_capital",                "building_major_capital",
        "building_system_capital",         "building_imperial_capital",
    };
    for (std::string_view b : kCoreProd) {
        if (buildingKey == b)
            return ScaleFixed(weight, 3, 1);
    }

    static constexpr std::string_view kSpam[] = {
        "building_stronghold",          "building_fortress",
        "building_luxury_residence",    "building_paradise_dome",
        "building_commercial_zone",     "building_commercial_megaplex",
    };
    for (std::string_view b : kSpam) {
        if (buildingKey == b)
            return std::max<int64_t>(1, weight / 8);
    }
    return weight;
}

// Phase 4a: Tradition category weight adjustment (CAIInteriorMinister::HandleTraditions).
// Prioritizes ascension-path tradition trees first, then personality-matched economic trees.
inline int64_t AdjustTraditionCategoryWeight(std::string_view catKey, int64_t weight,
                                             Personality pers = Personality::Balanced) {
    if (weight <= 0)
        return weight;
    static constexpr std::string_view kAscensionTrees[] = {
        "tradition_genetics",                "tradition_cybernetics",
        "tradition_cybernetics_assimilator", "tradition_synthetics",
        "tradition_psionics",                "tradition_psionics_shroud",
        "tradition_modularity",              "tradition_nanotech",
        "tradition_virtuality",              "tradition_purity",
        "tradition_cloning",                 "tradition_mutation",
    };
    for (std::string_view t : kAscensionTrees) {
        if (catKey == t)
            return ScaleFixed(weight, 50, 1);
    }
    if (pers == Personality::Trade && catKey == "tradition_mercantile")
        return ScaleFixed(weight, 15, 1);
    if (pers == Personality::Science && catKey == "tradition_discovery")
        return ScaleFixed(weight, 15, 1);
    if (pers == Personality::Militarist && catKey == "tradition_supremacy")
        return ScaleFixed(weight, 10, 1);
    if (pers == Personality::Spiritual && catKey == "tradition_harmony")
        return ScaleFixed(weight, 10, 1);
    if (catKey == "tradition_prosperity" || catKey == "tradition_discovery" || catKey == "tradition_expansion")
        return ScaleFixed(weight, 10, 1);
    if (catKey == "tradition_statecraft" || catKey == "tradition_supremacy" || catKey == "tradition_harmony" ||
        catKey == "tradition_synchronicity" || catKey == "tradition_mercantile") {
        return ScaleFixed(weight, 5, 1);
    }
    static constexpr std::string_view kLowRoiTrees[] = {
        "tradition_subterfuge", "tradition_enmity",     "tradition_adaptability",
        "tradition_unyielding", "tradition_politics",   "tradition_aptitude",
        "tradition_domination", "tradition_archivism",  "tradition_domestication",
    };
    for (std::string_view t : kLowRoiTrees) {
        if (catKey == t)
            return std::max<int64_t>(1, weight / 4);
    }
    return weight;
}

// Phase 4b: Ascension perk weight adjustment (CAIInteriorMinister::HandleAscensionPerks).
// Strongly prioritizes ascension paths first, then high-ROI economic/megastructure/world perks.
inline int64_t AdjustAscensionPerkWeight(std::string_view perkKey, int64_t weight) {
    if (weight <= 0)
        return weight;
    static constexpr std::string_view kAscensionPaths[] = {
        "ap_engineered_evolution",
        "ap_the_flesh_is_weak",
        "ap_synthetic_evolution",
        "ap_mind_over_matter",
        "ap_synthetic_age",
        "ap_organo_machine_interfacing",
        "ap_organo_machine_interfacing_assimilator",
    };
    for (std::string_view p : kAscensionPaths) {
        if (perkKey == p)
            return ScaleFixed(weight, 50, 1);
    }
    static constexpr std::string_view kWorldMegastructurePerks[] = {
        "ap_arcology_project",
        "ap_machine_worlds",
        "ap_hive_worlds",
        "ap_galactic_wonders",
        "ap_galactic_wonders_megacorp",
        "ap_galactic_wonders_utopia",
        "ap_galactic_wonders_utopia_and_megacorp",
        "ap_master_builders",
        "ap_voidborn",
        "ap_world_shaper",
        "ap_cosmogenesis",
    };
    for (std::string_view p : kWorldMegastructurePerks) {
        if (perkKey == p)
            return ScaleFixed(weight, 30, 1);
    }
    if (perkKey == "ap_technological_ascendancy")
        return ScaleFixed(weight, 12, 1);
    if (perkKey == "ap_one_vision" || perkKey == "ap_transcendent_learning" ||
        perkKey == "ap_universal_transactions") {
        return ScaleFixed(weight, 4, 1);
    }
    static constexpr std::string_view kLowRoiPerks[] = {
        "ap_mastery_of_nature",       "ap_interstellar_dominion",
        "ap_eternal_vigilance",       "ap_eternal_vigilance_nomads",
        "ap_grasp_the_void",          "ap_enigmatic_engineering",
        "ap_shared_destiny",          "ap_xeno_compatibility",
        "ap_consecrated_worlds",      "ap_detox",
        "ap_weather_control",         "ap_imperial_prerogative",
    };
    for (std::string_view p : kLowRoiPerks) {
        if (perkKey == p)
            return std::max<int64_t>(1, weight / 6);
    }
    return weight;
}

// Phase 12: Gate planetary ascension (and unity-funded edicts) until the empire has unlocked both
// an Ascension Path perk AND an appropriate world-density perk (Ecumenopolis / Hive / Machine / Voidborn).
inline bool IsAscensionPathPerk(std::string_view perkKey) {
    return perkKey == "ap_engineered_evolution" || perkKey == "ap_the_flesh_is_weak" ||
           perkKey == "ap_synthetic_evolution" || perkKey == "ap_mind_over_matter" ||
           perkKey == "ap_synthetic_age" || perkKey == "ap_organo_machine_interfacing" ||
           perkKey == "ap_organo_machine_interfacing_assimilator";
}

inline bool IsWorldAscensionPerk(std::string_view perkKey) {
    return perkKey == "ap_arcology_project" || perkKey == "ap_hive_worlds" ||
           perkKey == "ap_machine_worlds" || perkKey == "ap_voidborn";
}

// Phase 5a + 8: Building upgrade weight adjustment (CAIEconomicStrategy::EstimateUpgradesAndRepairs).
// Upgrades add jobs without consuming district slots; boost all productive upgrades and suppress spam upgrades.
inline int64_t AdjustUpgradePlanWeight(std::string_view buildingKey, int64_t weight,
                                       Personality pers = Personality::Balanced,
                                       int64_t colonyStability = 60 * kFixedScale, int soldierNavalVal = -1) {
    if (weight <= 0)
        return weight;
    const int64_t base = AdjustBuildingPlanWeight(buildingKey, weight, pers, colonyStability, soldierNavalVal);
    if (base < weight)
        return base; // keep spam suppression (/8)
    if (base > weight)
        return ScaleFixed(weight, 10, 1); // pop assembly / core prod / capital upgrades x10
    return ScaleFixed(weight, 4, 1);      // all other valid building upgrades x4
}

inline bool StartsWith(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

inline bool EndsWith(std::string_view s, std::string_view suffix) {
    return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

// Phase 5b: District build-plan weight adjustment (CAIEconomicStrategy::EstimateAndAppendToBuildPlan<CBuildableDistrict>).
// Boosts high-output specialist/orbital/nomad harvest districts and suppresses empty nomad housing & leisure spam.
inline int64_t AdjustDistrictPlanWeight(std::string_view districtKey, int64_t weight,
                                        Personality pers = Personality::Balanced) {
    if (weight <= 0)
        return weight;
    if (pers == Personality::Trade && EndsWith(districtKey, "_commercial"))
        return ScaleFixed(weight, 2, 1);
    if (districtKey == "district_ark_harvest" || districtKey == "district_hab_science" ||
        districtKey == "district_hab_industrial" || districtKey == "district_rw_science" ||
        districtKey == "district_rw_industrial" || StartsWith(districtKey, "district_arcology_")) {
        return ScaleFixed(weight, 4, 1);
    }
    if (districtKey == "district_ark_city" || EndsWith(districtKey, "_leisure") ||
        EndsWith(districtKey, "_commercial")) {
        return std::max<int64_t>(1, weight / 4);
    }
    return weight;
}

} // namespace aigovernor
