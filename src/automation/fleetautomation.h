// Fleet automation settings (re/fleet_automation.md): what the new toggles in the game's
// automation settings change, without touching the game. fleetautomation_runtime.inl reads the
// game into the types below and applies the answers.
//   - The toggles' keys, which the game saves in the order with its own checked toggles.
//   - ReorderSurveyTargets: anomaly systems inside our borders first, and easier anomalies first.
//   - DangerousSites: dig-site types the science ships skip, from the ini and from mods.
//   - PowerAllows: whether a fleet is strong enough to attack a system's hostiles.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace fleetautomation {

// The toggles' keys. The game localises a toggle's key for its label, stores the keys of the
// checked toggles in the automation order (saved, sent in multiplayer, kept as the group default)
// and ignores the ones it doesn't know. They must never change: saves and defaults hold them.
constexpr std::string_view kAnomaliesInBorders = "sef_automation_anomalies_in_borders";
constexpr std::string_view kAnomaliesEasiest = "sef_automation_anomalies_easiest";
constexpr std::string_view kSkipDangerousSites = "sef_automation_skip_dangerous_dig_sites";
constexpr std::string_view kReclaimOccupied = "sef_automation_reclaim_occupied";
constexpr std::string_view kArmyReclaimPlanets = "sef_automation_army_reclaim_planets";
constexpr std::string_view kArmyAttackPlanets = "sef_automation_army_attack_planets";
constexpr std::string_view kArmySplit = "sef_automation_army_split";
// Military fleets clear hostiles in our systems only with this key; the category keys pick which
// (none picked: all of them).
constexpr std::string_view kClearInBorders = "sef_automation_clear_in_borders";

// An army fleet that splits keeps one ship, the anchor, which never lands: it keeps the automation
// order, and the order keeps one key per planet of the group (its id in 8 hex digits; 15
// characters, so the game's string stays inline). The parts land; when no part is landing and no
// ground combat goes on there any more, the armies on those planets embark and merge into the
// anchor, and the keys go. The menu shows no toggle for them, so changing the anchor's settings
// drops them, and the parts then stay where they landed.
constexpr std::string_view kGroupPrefix = "sef_ag_";

inline std::string GroupKey(uint32_t planet) {
    static const char hex[] = "0123456789abcdef";
    std::string key(kGroupPrefix);
    for (int shift = 28; shift >= 0; shift -= 4)
        key += hex[(planet >> shift) & 0xF];
    return key;
}

// The planet id in a group key; false for any other key.
inline bool ParseGroupKey(std::string_view key, uint32_t& planet) {
    if (key.size() != kGroupPrefix.size() + 8 || key.substr(0, kGroupPrefix.size()) != kGroupPrefix)
        return false;
    uint32_t v = 0;
    for (char c : key.substr(kGroupPrefix.size())) {
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (d < 0)
            return false;
        v = v << 4 | static_cast<uint32_t>(d);
    }
    planet = v;
    return true;
}

// What a military fleet may clear inside our borders. A hostile fleet belongs to the category its
// country's type is listed under (TypeTable); countries of no listed type that we are at war with
// or that are hostile to us are Empires.
enum Category : int {
    kAmoebas,
    kCrystals,
    kDrones,
    kTiyanki,
    kClouds,
    kOtherFauna,
    kLeviathans,
    kPirates,
    kMarauders,
    kEmpires,
    kCategoryCount
};

// A category: its name (ini key types_<name>, mod files), its toggle's key, and the vanilla
// country types (common/country_types) it holds by default.
struct CategoryInfo {
    std::string_view name;
    std::string_view key;
    const char* defaultTypes;
};

constexpr CategoryInfo kCategories[kCategoryCount] = {
    {"amoebas", "sef_automation_clear_amoebas", "amoeba, amoeba_borderless, amoeba_garrison"},
    {"crystals", "sef_automation_clear_crystals", "crystal"},
    {"drones", "sef_automation_clear_drones", "drone"},
    {"tiyanki", "sef_automation_clear_tiyanki", "tiyanki, tiyanki_garrison"},
    {"clouds", "sef_automation_clear_clouds", "cloud"},
    {"other_fauna", "sef_automation_clear_other_fauna",
     "voidworms, frenzied_voidworms, cutholoids, feral_prethoryn, feral_prethoryn_infighting, vluur, "
     "voidspawn_boss, behemoth_hatchling, shroud_spirits"},
    {"leviathans", "sef_automation_clear_leviathans",
     "guardian, guardian_dragon, guardian_toxic_god, guardian_stellarite, guardian_wraith, guardian_hiver, "
     "guardian_horror, guardian_fortress, guardian_dreadnought, guardian_scavenger_bot, guardian_sphere, "
     "guardian_elderly_tiyanki, guardian_hatchling, guardian_opus_sentinel, ldragon_country, grave_guardian"},
    {"pirates", "sef_automation_clear_pirates", "pirate"},
    {"marauders", "sef_automation_clear_marauders", "dormant_marauders, marauder_raiders, awakened_marauders"},
    {"empires", "sef_automation_clear_empires", ""},
};

// A toggle: its key, the English text shown when the key has no localisation, and its tooltip.
struct Toggle {
    std::string_view key;
    const char* label;
    const char* tooltip;
};

// Science ships' toggles, then military fleets' (one per category, in Category order, then
// reclaim), then army fleets'.
constexpr size_t kScienceToggles = 3;
constexpr size_t kFirstClearToggle = kScienceToggles;
constexpr size_t kReclaimToggle = kFirstClearToggle + kCategoryCount;
constexpr size_t kArmyReclaimToggle = kReclaimToggle + 1;
constexpr size_t kArmyAttackToggle = kArmyReclaimToggle + 1;
constexpr size_t kArmySplitToggle = kArmyAttackToggle + 1;
constexpr size_t kClearInBordersToggle = kArmySplitToggle + 1;

#define SEF_CLEAR_TIP(what)                                                                                  \
    "Attack " what " in systems we own when this fleet is strong enough, avoiding systems on the way "      \
    "with enemies it could not beat."
constexpr Toggle kToggles[] = {
    {kAnomaliesInBorders, "Anomalies inside our borders first",
     "Research anomalies in systems we own before anomalies elsewhere."},
    {kAnomaliesEasiest, "Easier anomalies first",
     "Among the anomalies to research, take the lowest level first."},
    {kSkipDangerousSites, "Skip dangerous dig sites",
     "Do not excavate the dig sites listed as dangerous in stellaris-engine-fixes.ini "
     "([fleet_automation] dangerous_dig_sites) or by enabled mods (sef/dangerous_dig_sites.txt)."},
    {kCategories[kAmoebas].key, "Clear amoebas", SEF_CLEAR_TIP("space amoebas")},
    {kCategories[kCrystals].key, "Clear crystals", SEF_CLEAR_TIP("crystalline entities")},
    {kCategories[kDrones].key, "Clear mining drones", SEF_CLEAR_TIP("mining drones")},
    {kCategories[kTiyanki].key, "Clear tiyanki", SEF_CLEAR_TIP("tiyanki, which do not attack first,")},
    {kCategories[kClouds].key, "Clear void clouds", SEF_CLEAR_TIP("void clouds")},
    {kCategories[kOtherFauna].key, "Clear other space fauna",
     SEF_CLEAR_TIP("other space fauna (voidworms, cutholoids and the types listed in stellaris-engine-fixes.ini)")},
    {kCategories[kLeviathans].key, "Clear leviathans", SEF_CLEAR_TIP("leviathans and other guardians")},
    {kCategories[kPirates].key, "Clear pirates", SEF_CLEAR_TIP("pirates")},
    {kCategories[kMarauders].key, "Clear marauders", SEF_CLEAR_TIP("marauder fleets")},
    {kCategories[kEmpires].key, "Clear hostile empires",
     SEF_CLEAR_TIP("fleets of empires we are at war with, and of other hostile countries,")},
    {kReclaimOccupied, "Reclaim occupied systems",
     "Go to systems we own whose starbase another country occupies, and take them back, when this fleet "
     "is strong enough for what is there and no enemy it could not beat is on the way."},
    {kArmyReclaimPlanets, "Reclaim our planets",
     "Land on our planets that a country we are at war with or that is hostile occupies, when the armies "
     "can win, in systems whose starbase is not held by an enemy and without enemy fleets, and with no "
     "enemy fleet on the way."},
    {kArmyAttackPlanets, "Invade enemy planets",
     "Land on planets that a country we are at war with or that is hostile controls, when the armies can "
     "win (the game's own check, as the aggressive stance invades), in systems whose starbase is not held "
     "by an enemy and without enemy fleets, and with no enemy fleet on the way."},
    {kArmySplit, "Split between planets",
     "When the system this fleet goes to has several planets it can take, split into one fleet per "
     "planet, each strong enough for its planet. One transport stays as the automated fleet; when every "
     "planet is taken, the armies there embark and merge back into it."},
    {kClearInBorders, "Clear hostiles in owned systems",
     "Attack hostile fleets in systems we own when this fleet is strong enough, avoiding systems on the way "
     "with enemies it could not beat. The options (the cog) pick which hostiles; with none picked, all of them."},
};
#undef SEF_CLEAR_TIP
static_assert(std::size(kToggles) == kClearInBordersToggle + 1, "one toggle per category");

// The option set of one automation order, read from its checked keys.
struct Options {
    bool anomaliesInBorders = false;
    bool anomaliesEasiest = false;
    bool skipDangerousSites = false;
    bool reclaim = false;
    bool clearInBorders = false; // kClearInBorders: clear the picked categories, or all of them
    uint32_t clear = 0;          // the picked categories, 1 << Category
    bool armyReclaim = false;
    bool armyAttack = false;
    bool armySplit = false;
    int groupPlanets = 0; // group keys (kGroupPrefix): the anchor of a split fleet

    // The categories cleared: none without kClearInBorders, else the picked ones, or all of them.
    uint32_t Clearing() const {
        return !clearInBorders ? 0 : clear ? clear : (1u << kCategoryCount) - 1;
    }
    bool Military() const { return Clearing() != 0 || reclaim; }
    bool Army() const { return armyReclaim || armyAttack; }
    bool Clears(int category) const { return category >= 0 && (Clearing() >> category) & 1; }
    void Set(std::string_view key) {
        anomaliesInBorders |= key == kAnomaliesInBorders;
        anomaliesEasiest |= key == kAnomaliesEasiest;
        skipDangerousSites |= key == kSkipDangerousSites;
        reclaim |= key == kReclaimOccupied;
        clearInBorders |= key == kClearInBorders;
        armyReclaim |= key == kArmyReclaimPlanets;
        armyAttack |= key == kArmyAttackPlanets;
        armySplit |= key == kArmySplit;
        uint32_t planet;
        groupPlanets += ParseGroupKey(key, planet);
        for (int c = 0; c < kCategoryCount; ++c) {
            if (key == kCategories[c].key)
                clear |= 1u << c;
        }
    }
};

// A fleet's class byte (CFleet +0x1280).
constexpr uint8_t kMilitaryClass = 0;       // CFleet's class byte
constexpr uint8_t kScienceClass = 3;
constexpr uint8_t kArmyClass = 4;           // transports (CFleet::IsTransportFleet's ship class)

// --- The menu --------------------------------------------------------------------------------

// A toggle of a fleet class's menu; `detail` ones go in the options panel behind the cog when the
// UI mod gives one, else in the main list after the others.
struct MenuToggle {
    size_t index; // into kToggles
    bool detail;
};

// The toggles of a fleet class (0 military, 3 science, 4 army), in order, for what is on.
// Military fleets first get the game's special projects toggle (not listed here).
inline std::vector<MenuToggle> MenuToggles(uint8_t fleetClass, bool science, bool military, bool army, bool split) {
    std::vector<MenuToggle> out;
    if (fleetClass == kScienceClass && science) {
        for (size_t i = 0; i < kScienceToggles; ++i)
            out.push_back({i, true}); // anomalies in borders, easier anomalies, dangerous dig sites
    } else if (fleetClass == kMilitaryClass && military) {
        out.push_back({kClearInBordersToggle, false});
        out.push_back({kReclaimToggle, false});
        for (size_t i = kFirstClearToggle; i < kReclaimToggle; ++i)
            out.push_back({i, true}); // which hostiles
    } else if (fleetClass == kArmyClass && army) {
        out.push_back({kArmyReclaimToggle, false});
        out.push_back({kArmyAttackToggle, false});
        if (split)
            out.push_back({kArmySplitToggle, true});
    }
    return out;
}

// --- Survey and anomaly targets -----------------------------------------------------------------

// One entry of the game's survey target list, which is already sorted (nearest and most useful
// first) and holds systems to survey and systems with anomalies alike.
struct SurveyTarget {
    bool anomaly = false;   // the system has an anomaly the country can research
    bool inBorders = false; // the country owns the system
    int level = 0;          // the lowest level of its anomalies (0: no level)
};

// The new order of `targets` as indices into it. With `inBorders`, anomaly systems inside our
// borders move to the front, keeping their order. With `easiest`, anomaly systems are sorted by
// level (stable): those at the front among themselves, and the rest within the places anomaly
// systems held, so systems to survey keep their places.
inline std::vector<size_t> ReorderSurveyTargets(const std::vector<SurveyTarget>& targets, bool inBorders,
                                                bool easiest) {
    std::vector<size_t> order;
    order.reserve(targets.size());
    for (size_t i = 0; i < targets.size(); ++i)
        order.push_back(i);
    if (!inBorders && !easiest)
        return order;
    auto byLevel = [&](size_t a, size_t b) { return targets[a].level < targets[b].level; };
    std::vector<size_t> front, rest;
    for (size_t i : order)
        (inBorders && targets[i].anomaly && targets[i].inBorders ? front : rest).push_back(i);
    if (easiest) {
        std::stable_sort(front.begin(), front.end(), byLevel);
        std::vector<size_t> anomalies;
        for (size_t i : rest) {
            if (targets[i].anomaly)
                anomalies.push_back(i);
        }
        std::stable_sort(anomalies.begin(), anomalies.end(), byLevel);
        size_t next = 0;
        for (size_t& i : rest) {
            if (targets[i].anomaly)
                i = anomalies[next++];
        }
    }
    order = front;
    order.insert(order.end(), rest.begin(), rest.end());
    return order;
}

// --- Dangerous dig sites ------------------------------------------------------------------------

// The default list: The Rubricator's site, whose "Kleptomaniac Rats" stage can cost the ship, and
// "The Broken Gates". Players and mods add more (re/fleet_automation.md).
constexpr const char* kDefaultDangerousSites = "rubricator_digsite, broken_world_digsite";

// Adds the keys in `text` to `out`: separated by commas, spaces or new lines; `#` starts a
// comment to the end of the line. Keys are lower-cased, as the game's keys are.
inline void ParseSiteList(std::string_view text, std::set<std::string>& out) {
    std::string key;
    bool comment = false;
    auto flush = [&] {
        if (!key.empty())
            out.insert(key);
        key.clear();
    };
    for (char c : text) {
        if (c == '\n' || c == '\r') {
            comment = false;
            flush();
        } else if (comment) {
        } else if (c == '#') {
            comment = true;
            flush();
        } else if (c == ',' || c == ';' || c == ' ' || c == '\t' || c == '"') {
            flush();
        } else {
            key += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    flush();
}

// The enabled mods' descriptors from dlc_load.json: {"enabled_mods":["mod/ugc_1.mod",...], ...}.
inline std::vector<std::string> ParseEnabledMods(std::string_view json) {
    std::vector<std::string> mods;
    size_t at = json.find("\"enabled_mods\"");
    if (at == std::string_view::npos)
        return mods;
    at = json.find('[', at);
    size_t end = at == std::string_view::npos ? at : json.find(']', at);
    if (end == std::string_view::npos)
        return mods;
    for (size_t i = at + 1; i < end;) {
        size_t open = json.find('"', i);
        if (open == std::string_view::npos || open >= end)
            break;
        size_t close = json.find('"', open + 1);
        if (close == std::string_view::npos || close > end)
            break;
        std::string name;
        for (size_t k = open + 1; k < close; ++k) {
            if (json[k] == '\\' && k + 1 < close && json[k + 1] == '/')
                continue; // "\/" is "/"
            name += json[k];
        }
        if (!name.empty())
            mods.push_back(name);
        i = close + 1;
    }
    return mods;
}

// A .mod descriptor's `path="..."`: the mod's folder, absolute or relative to the user
// directory. Empty if there is none (a zipped mod's `archive` has no folder to read).
inline std::string ParseModPath(std::string_view descriptor) {
    constexpr std::string_view key = "path";
    for (size_t at = 0; (at = descriptor.find(key, at)) != std::string_view::npos; at += key.size()) {
        const bool lineStart = at == 0 || descriptor[at - 1] == '\n' || descriptor[at - 1] == '\r' ||
                               descriptor[at - 1] == ' ' || descriptor[at - 1] == '\t';
        size_t p = at + key.size();
        while (p < descriptor.size() && (descriptor[p] == ' ' || descriptor[p] == '\t'))
            ++p;
        if (!lineStart || p >= descriptor.size() || descriptor[p] != '=')
            continue;
        const size_t open = descriptor.find('"', p);
        const size_t close = open == std::string_view::npos ? open : descriptor.find('"', open + 1);
        if (close != std::string_view::npos)
            return std::string(descriptor.substr(open + 1, close - open - 1));
    }
    return std::string();
}

// --- Hostiles -----------------------------------------------------------------------------------

// a * b as 128 bits (high, low), from 32-bit halves.
inline void WideMultiply(uint64_t a, uint64_t b, uint64_t& high, uint64_t& low) {
    const uint64_t aLow = a & 0xFFFFFFFFu, aHigh = a >> 32, bLow = b & 0xFFFFFFFFu, bHigh = b >> 32;
    const uint64_t ll = aLow * bLow, lh = aLow * bHigh, hl = aHigh * bLow, hh = aHigh * bHigh;
    const uint64_t middle = (ll >> 32) + (lh & 0xFFFFFFFFu) + (hl & 0xFFFFFFFFu);
    low = (middle << 32) | (ll & 0xFFFFFFFFu);
    high = hh + (lh >> 32) + (hl >> 32) + (middle >> 32);
}

// Whether a fleet of power `ours` may attack hostiles of power `theirs`:
// ours * 100 >= theirs * percent. Hostiles without power are no reason to go.
inline bool PowerAllows(int64_t ours, int64_t theirs, int percent) {
    if (theirs <= 0 || ours <= 0 || percent < 0)
        return false;
    uint64_t leftHigh, leftLow, rightHigh, rightLow;
    WideMultiply(static_cast<uint64_t>(ours), 100, leftHigh, leftLow);
    WideMultiply(static_cast<uint64_t>(theirs), static_cast<uint64_t>(percent), rightHigh, rightLow);
    return leftHigh != rightHigh ? leftHigh > rightHigh : leftLow >= rightLow;
}

// Whether a fleet of power `ours` would beat what holds `theirs` easily: nothing to fight, or
// PowerAllows. A fleet without power beats nothing.
inline bool CanBeat(int64_t ours, int64_t theirs, int percent) {
    return ours > 0 && (theirs <= 0 || PowerAllows(ours, theirs, percent));
}

// Country type keys to categories.
using TypeTable = std::map<std::string, int, std::less<>>;

// Index of the category called `name`, or -1.
inline int CategoryByName(std::string_view name) {
    for (int c = 0; c < kCategoryCount; ++c) {
        if (kCategories[c].name == name)
            return c;
    }
    return -1;
}

// Puts the types in `list` (as ParseSiteList reads it) under `category`; a type in two lists
// stays with the last.
inline void AddTypes(TypeTable& table, int category, std::string_view list) {
    std::set<std::string> types;
    ParseSiteList(list, types);
    for (const std::string& type : types)
        table[type] = category;
}

// A mod's sef/hostile_types.txt: lines `<category> = type, type ...` (or `:`), `#` comments.
// Returns how many lines named a category this build does not know.
inline int AddTypeLines(TypeTable& table, std::string_view text) {
    int unknown = 0;
    for (size_t start = 0; start < text.size();) {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos)
            end = text.size();
        std::string_view line = text.substr(start, end - start);
        start = end + 1;
        if (size_t hash = line.find('#'); hash != std::string_view::npos)
            line = line.substr(0, hash);
        const size_t sep = line.find_first_of("=:");
        if (sep == std::string_view::npos)
            continue;
        std::set<std::string> names;
        ParseSiteList(line.substr(0, sep), names);
        if (names.size() != 1)
            continue;
        const int category = CategoryByName(*names.begin());
        if (category < 0 || category == kEmpires) {
            ++unknown;
            continue;
        }
        AddTypes(table, category, line.substr(sep + 1));
    }
    return unknown;
}

// The category of a country whose type key is `type`: its list's, else Empires when we are at war
// with it or it is hostile to us, else none (-1).
inline int Classify(const TypeTable& table, std::string_view type, bool atWar, bool hostile) {
    if (auto it = table.find(type); it != table.end())
        return it->second;
    return atWar || hostile ? kEmpires : -1;
}

// Whether a system D lies on the way from S to T, given the travel distances S-D, D-T and S-T
// (negative: no route): a detour through D at most a tenth longer than the direct route.
inline bool OnTheWay(int64_t sd, int64_t dt, int64_t st) {
    if (sd < 0 || dt < 0 || st < 0)
        return false;
    return sd + dt - st <= st / 10;
}

// --- Armies -------------------------------------------------------------------------------------

// A planet as an army fleet's automation sees it. An enemy is a country we are at war with or one
// that is hostile to us; each war counts on its own, so the planets of every enemy are candidates
// and an ally's never are.
struct ArmyPlanet {
    bool ours = false;            // we own it
    bool enemyController = false; // an enemy controls it
    bool enemyStarbase = false;   // an enemy holds the system's starbase (occupies it, else owns it)
    bool enemyFleets = false;     // enemy fleets with military power are in the system
};

enum ArmyGoal { kArmyNone, kArmyReclaim, kArmyInvade };

// What an army fleet with `options` would do there: our planets back, others invaded; nothing
// while the system's starbase or fleets are an enemy's (ours, an ally's or nobody's starbase is
// fine).
inline ArmyGoal ArmyGoalFor(const Options& options, const ArmyPlanet& p) {
    if (!p.enemyController || p.enemyStarbase || p.enemyFleets)
        return kArmyNone;
    if (p.ours)
        return options.armyReclaim ? kArmyReclaim : kArmyNone;
    return options.armyAttack ? kArmyInvade : kArmyNone;
}

// The game's own invasion check (CAggressiveStanceFleetOrder::FindInvadeTarget): the armies' power
// at least the planet's defence times the define, shifted, in the game's 64-bit arithmetic.
inline bool ArmiesCanWin(int64_t power, int64_t defence, int64_t ratio, int shift) {
    const int64_t need = static_cast<int64_t>(static_cast<uint64_t>(defence) * static_cast<uint64_t>(ratio)) >> shift;
    return power > 0 && power >= need;
}

// The power the armies need against a defence (ArmiesCanWin's threshold).
inline int64_t ArmiesNeed(int64_t defence, int64_t ratio, int shift) {
    return static_cast<int64_t>(static_cast<uint64_t>(defence) * static_cast<uint64_t>(ratio)) >> shift;
}

// --- Splitting an army fleet between planets ----------------------------------------------------

// Which ships land where. `parts[k]` holds indexes into the ships for planet `planets[k]` (indexes
// into the planets given); `anchor` is the ship that stays. Empty parts: no split.
struct SplitPlan {
    int anchor = -1;
    std::vector<int> planets;
    std::vector<std::vector<int>> parts;
};

// Shares out the ships (their powers) between planets (the power each needs): the weakest ship
// stays as the anchor; the planets that need least are covered first, each by the smallest ship
// that covers what is left, else by the strongest one and on; a planet the rest cannot cover is
// left out. The ships left over strengthen the parts with the smallest margin. A split needs two
// planets covered. Ties go by index, so every client plans the same.
inline SplitPlan PlanSplit(const std::vector<int64_t>& ships, const std::vector<int64_t>& needs) {
    SplitPlan plan;
    if (ships.size() < 3 || needs.size() < 2)
        return plan;
    std::vector<int> pool(ships.size());
    for (size_t i = 0; i < ships.size(); ++i)
        pool[i] = static_cast<int>(i);
    // Strongest first.
    std::stable_sort(pool.begin(), pool.end(), [&](int a, int b) { return ships[a] > ships[b]; });
    plan.anchor = pool.back();
    pool.pop_back();
    std::vector<int> order(needs.size());
    for (size_t i = 0; i < needs.size(); ++i)
        order[i] = static_cast<int>(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return needs[a] < needs[b]; });

    std::vector<int64_t> power;
    for (int p : order) {
        if (needs[p] < 0)
            continue;
        std::vector<int> part;
        std::vector<int> rest = pool;
        int64_t sum = 0;
        while (sum < needs[p] && !rest.empty() && ships[rest.front()] > 0) {
            const int64_t left = needs[p] - sum;
            // The smallest ship that covers what is left (rest is strongest first), else the strongest.
            size_t pick = 0;
            for (size_t i = 0; i < rest.size(); ++i) {
                if (ships[rest[i]] >= left)
                    pick = i;
            }
            sum += ships[rest[pick]];
            part.push_back(rest[pick]);
            rest.erase(rest.begin() + static_cast<ptrdiff_t>(pick));
        }
        if (sum < needs[p] || part.empty() || sum <= 0)
            continue;
        pool = rest;
        plan.planets.push_back(p);
        plan.parts.push_back(part);
        power.push_back(sum);
    }
    if (plan.parts.size() < 2) {
        plan.planets.clear();
        plan.parts.clear();
        return plan;
    }
    // Leftovers, strongest first, to the part whose power is the smallest multiple of its need.
    for (int ship : pool) {
        size_t best = 0;
        for (size_t k = 1; k < plan.parts.size(); ++k) {
            // power[k] / need[k] < power[best] / need[best], in 128 bits (all of them are >= 0).
            uint64_t ah, al, bh, bl;
            WideMultiply(static_cast<uint64_t>(power[k]), static_cast<uint64_t>(needs[plan.planets[best]]), ah, al);
            WideMultiply(static_cast<uint64_t>(power[best]), static_cast<uint64_t>(needs[plan.planets[k]]), bh, bl);
            if (ah < bh || (ah == bh && al < bl))
                best = k;
        }
        plan.parts[best].push_back(ship);
        power[best] += ships[ship];
    }
    return plan;
}

} // namespace fleetautomation
