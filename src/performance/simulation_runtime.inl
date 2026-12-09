// [speed] savings inside the simulation: fleet automation's intel lookup (fast_intel_lookup), the
// empty combat participant entries (skip_empty_combat_entries) and the AI's megastructure placement
// (mega_afford_cache). None changes what the game computes; each has a *_verify setting or an A/B
// switch in sef_bench. Included by dllmain.cpp inside its anonymous namespace, after the hooking
// helpers and the ini settings. See re/performance_candidates.md.

// ===========================================================================
// Fleet automation's intel lookup
//
// Fleet automation finds its targets with a shortest-path search over every system. For each
// system it expands, the game walks the fleets there and asks, for each, the searching country's
// intel on the fleet's owner in that system (`lookup`). That function scans the country's
// relations for the owner and then, without shared intel, the country's per-system list for the
// system: two linear scans per call, a large part of automation's time.
//
// While a search runs nothing changes the game state (it only reads), so during one search
// call, on its thread, the answers are computed once:
//   - per (country, owner): the relation's verdict on shared intel (the same virtual check and
//     flag the game reads);
//   - per country: whether it has intel of its own (the same field and function);
//   - per (country, system): the largest value of the system's entry, from one pass over the list
//     (the first entry for a system wins, as in the game's scan).
// Shared intel is still read through the game's own hash lookup. The caches are dropped when the
// search returns. Outside a search the game's function runs unchanged.
//
// [speed] fast_intel_lookup=0 turns this off; fast_intel_verify=1 also runs the game's function
// for every lookup, returns the game's answer, and logs any difference.

locate::IntelLocations g_intel;
game::IntelFn g_origIntel = nullptr;
game::SearchFn g_origSearch = nullptr;
std::atomic<bool> g_intelOn{false};
bool g_intelVerify = false;
devstats::Counter g_intelSearches{0}, g_intelFast{0}, g_intelCompared{0};
std::atomic<uint64_t> g_intelMismatches{0}; // limits the verify log
std::atomic<bool> g_intelFailed{false};

struct IntelCache {
    uint8_t* country = nullptr;
    std::unordered_map<uint32_t, bool> shared; // owner id -> shared intel
    int ownIntel = -1;                         // -1 not known yet; 0 none (the game returns 0); 1 has some
    bool systemsBuilt = false;
    std::unordered_map<int32_t, int32_t> systems; // system id -> largest sub-entry value (at least 0)
};
thread_local int t_searchDepth = 0;
thread_local std::vector<IntelCache> t_intelCaches; // one per country seen in the current search
thread_local size_t t_intelUsed = 0;

IntelCache& IntelCacheFor(uint8_t* country) {
    for (size_t i = 0; i < t_intelUsed; ++i) {
        if (t_intelCaches[i].country == country)
            return t_intelCaches[i];
    }
    if (t_intelUsed == t_intelCaches.size())
        t_intelCaches.emplace_back();
    IntelCache& c = t_intelCaches[t_intelUsed++];
    c.country = country;
    c.shared.clear();
    c.ownIntel = -1;
    c.systemsBuilt = false;
    c.systems.clear();
    return c;
}

// The game's lookup, from the caches. Reads only what the game's function reads.
int32_t FastIntel(uint8_t* country, int32_t system, uint32_t owner) {
    const locate::IntelLocations& L = g_intel;
    IntelCache& c = IntelCacheFor(country);
    bool shared;
    auto known = c.shared.find(owner);
    if (known != c.shared.end()) {
        shared = known->second;
    } else {
        uint8_t* relation;
        if (owner == At<uint32_t>(At<uint8_t*>(country, L.selfObject), L.selfId)) {
            relation = L.selfRelation;
        } else {
            relation = *L.defaultRelation;
            uint8_t* entry = At<uint8_t*>(country, L.relData);
            int count = At<int32_t>(country, L.relCount);
            for (int i = 0; i < count; ++i, entry += 0x70) {
                if (At<uint32_t>(entry, 0) == owner) {
                    relation = entry + L.relObject;
                    break;
                }
            }
        }
        auto check = At<game::RelationCheckFn>(At<uint8_t*>(relation, 0), L.relVirtual);
        shared = check(relation) && ((At<uint32_t>(relation, L.relFlags) >> L.relSharedBit) & 1) != 0;
        c.shared.emplace(owner, shared);
    }
    if (shared) {
        uint8_t* ownerCountry = ResolveRef(*L.countryDb, owner, L.countryId);
        if (!ownerCountry)
            ownerCountry = *L.nullCountry;
        return static_cast<int32_t>(
            reinterpret_cast<game::HashFindFn>(L.hashFind)(ownerCountry + L.ownerIntel, system));
    }
    if (c.ownIntel < 0) {
        c.ownIntel = At<int32_t>(country, L.noOwnIntel) == 0 &&
                             !reinterpret_cast<game::CountryCheckFn>(L.ownIntelExpired)(country)
                         ? 1
                         : 0;
    }
    if (c.ownIntel == 0)
        return 0;
    if (!c.systemsBuilt) {
        uint8_t* entry = At<uint8_t*>(country, L.sysData);
        int count = At<int32_t>(country, L.sysCount);
        c.systems.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i, entry += 0x28) {
            int32_t key = At<int32_t>(entry, L.sysKey);
            if (c.systems.count(key))
                continue; // the game's scan stops at the first
            int32_t best = 0;
            uint8_t* sub = At<uint8_t*>(entry, L.subData);
            int subs = At<int32_t>(entry, L.subCount);
            for (int j = 0; j < subs; ++j, sub += 0x18)
                best = (std::max)(best, At<int32_t>(sub, L.subValue));
            c.systems.emplace(key, best);
        }
        c.systemsBuilt = true;
    }
    auto found = c.systems.find(system);
    return found == c.systems.end() ? 0 : found->second;
}

// FastIntel behind SEH: false on a fault.
bool FastIntelGuarded(uint8_t* country, int32_t system, uint32_t owner, int32_t* out) {
    __try {
        *out = FastIntel(country, system, owner);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint64_t __fastcall IntelHook(uint8_t* country, int32_t system, uint32_t owner) {
    if (t_searchDepth == 0 || !g_intelOn)
        return g_origIntel(country, system, owner);
    int32_t fast = 0;
    if (!FastIntelGuarded(country, system, owner, &fast)) {
        if (!g_intelFailed.exchange(true))
            Log(LogLevel::Error, "fleet_intel", "fault in the fast lookup; it is off from now on");
        g_intelOn = false;
        return g_origIntel(country, system, owner);
    }
    g_intelFast.fetch_add(1, std::memory_order_relaxed);
    if (!g_intelVerify)
        return static_cast<uint32_t>(fast);
    uint64_t game = g_origIntel(country, system, owner);
    g_intelCompared.fetch_add(1, std::memory_order_relaxed);
    if (static_cast<int32_t>(game) != fast && g_intelMismatches.fetch_add(1) < 20) {
        Log(LogLevel::Error, "fleet_intel", "MISMATCH: country %p system %d owner %08X: game %d, fast %d", country,
            system, owner, static_cast<int32_t>(game), fast);
    }
    return game;
}

// Scope for the caches: one search call on this thread.
struct SearchScope {
    SearchScope() { ++t_searchDepth; }
    ~SearchScope() {
        if (--t_searchDepth == 0)
            t_intelUsed = 0;
    }
};

uint64_t __fastcall SearchHook(void* a, void* b, void* c, void* d, void* e, void* f) {
    if (!g_intelOn)
        return g_origSearch(a, b, c, d, e, f);
    g_intelSearches.fetch_add(1, std::memory_order_relaxed);
    SearchScope scope;
    return g_origSearch(a, b, c, d, e, f);
}

void InstallIntel(HMODULE self, const locate::Image& img) {
    bool enabled = IniOn(self, "speed", "fast_intel_lookup", true);
    g_intelVerify = IniOn(self, "speed", "fast_intel_verify", false);
    if (!enabled) {
        Log(LogLevel::Info, "fleet_intel", "off (fast_intel_lookup=0)");
        return;
    }
    std::string error;
    if (!locate::LocateIntel(img, g_intel, error)) {
        Log(LogLevel::Error, "fleet_intel", "%s; the fast lookup is off", error.c_str());
        return;
    }
    Log(LogLevel::Debug, "fleet_intel",
        "lookup +%llX, search +%llX; relations +0x%zx/+0x%zx, systems +0x%zx/+0x%zx, owner intel +0x%zx",
        Rva(g_intel.lookup), Rva(g_intel.search), g_intel.relData, g_intel.relCount, g_intel.sysData, g_intel.sysCount,
        g_intel.ownerIntel);
    auto lookup = InstallJumpHook(g_intel.lookup, locate::kIntelLookupStolenBytes, reinterpret_cast<void*>(&IntelHook));
    if (!lookup) {
        Log(LogLevel::Error, "fleet_intel", "failed to hook the lookup; the fast lookup is off");
        return;
    }
    g_origIntel = reinterpret_cast<game::IntelFn>(lookup); // passes through until g_intelOn
    auto search = InstallJumpHook(g_intel.search, locate::kSearchStolenBytes, reinterpret_cast<void*>(&SearchHook));
    if (!search) {
        Log(LogLevel::Error, "fleet_intel", "failed to hook the search; the fast lookup is off");
        return;
    }
    g_origSearch = reinterpret_cast<game::SearchFn>(search);
    g_intelOn = true;
    Log(LogLevel::Info, "fleet_intel", "hooks installed; fast lookup on%s",
        g_intelVerify ? ", verifying every lookup against the game's" : "");
}

#ifdef SEF_DEV_STATS
void LogIntelStats() {
    if (!g_origSearch)
        return;
    Log(LogLevel::Stats, "fleet_intel",
        "searches=%llu fast_lookups=%llu faulted=%d verify=%d compared=%llu mismatches=%llu", g_intelSearches.load(),
        g_intelFast.load(), g_intelFailed.load(), g_intelVerify, g_intelCompared.load(), g_intelMismatches.load());
}
#endif

// ---- Combat participants map ----
//
// Every tick, CGameState::MicroUpdate empties a static map of fleet id -> SCombatParticipants and
// inserts an entry for every fleet, including the many not in combat, whose entry is empty (seven
// empty arrays and a zero 16-bit field). Both readers, MicroUpdate's second fleet loop and the
// parallel ship update, look a fleet up and use an empty SCombatParticipants when it is missing.
// So an empty entry and no entry give the same result, and the hook skips inserting empty ones:
// fewer entries to insert, destroy, copy and probe, every tick.
//
// The caller only reads the result's `inserted` flag (if false it moves the value into the entry
// found), so a skipped insert reports inserted = true. An id already inserted since the map was
// last empty goes to the game's insert, so a repeated id behaves exactly as before.
//
// [speed] skip_empty_combat_entries=0 turns this off. With it on, `sef_bench combat off|on` switches
// the skipping at run time, for A/B runs of one save; the switch takes effect when the map is next
// empty (the next tick).

locate::CombatLocations g_combat;
game::CombatInsertFn g_origCombatInsert = nullptr;
devstats::MainCounter g_combatInserts = 0, g_combatSkipped = 0;
std::vector<uint32_t> g_combatIds; // ids passed to the game's insert since the map was last empty
bool g_combatWanted = true;        // set by `sef_bench combat`
bool g_combatSkipping = true;      // g_combatWanted, taken when the map is empty

bool IsEmptyParticipants(const uint8_t* value) {
    for (size_t at = g_combat.countFirst; at <= g_combat.countLast; at += 0x18) {
        if (At<int32_t>(value, at) != 0)
            return false;
    }
    return At<uint16_t>(value, g_combat.tail) == 0;
}

game::InsertResult* __fastcall CombatInsertHook(void* unused, game::InsertResult* out, uint32_t hash,
                                                const uint32_t* id, uint8_t* value) {
    ++g_combatInserts; // MicroUpdate's serial part: main thread only
    if (*g_combat.count == 0) {
        g_combatIds.clear();
        g_combatSkipping = g_combatWanted;
    }
    if (!g_combatSkipping)
        return g_origCombatInsert(unused, out, hash, id, value);
    if (IsEmptyParticipants(value) && std::find(g_combatIds.begin(), g_combatIds.end(), *id) == g_combatIds.end()) {
        ++g_combatSkipped;
        out->entry = nullptr;
        out->inserted = true;
        return out;
    }
    g_combatIds.push_back(*id);
    return g_origCombatInsert(unused, out, hash, id, value);
}

void InstallCombat(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "skip_empty_combat_entries", true)) {
        Log(LogLevel::Info, "combat_map", "off (skip_empty_combat_entries=0)");
        return;
    }
    std::string error;
    if (!locate::LocateCombat(img, g_combat, error)) {
        Log(LogLevel::Error, "combat_map", "%s; off", error.c_str());
        return;
    }
    Log(LogLevel::Debug, "combat_map", "insert +%llX, count +%llX; entry counts +0x%zx..+0x%zx, field +0x%zx",
        Rva(g_combat.insert), Rva(g_combat.count), g_combat.countFirst, g_combat.countLast, g_combat.tail);
    g_combatIds.reserve(256);
    auto tramp =
        InstallJumpHook(g_combat.insert, locate::kCombatInsertStolenBytes, reinterpret_cast<void*>(&CombatInsertHook));
    if (!tramp) {
        Log(LogLevel::Error, "combat_map", "failed to hook the insert; off");
        return;
    }
    g_origCombatInsert = reinterpret_cast<game::CombatInsertFn>(tramp);
    Log(LogLevel::Info, "combat_map", "hook installed; empty entries are not inserted");
}

#ifdef SEF_DEV_STATS
void LogCombatStats() {
    if (!g_origCombatInsert)
        return;
    Log(LogLevel::Stats, "combat_map", "inserts=%llu empty_skipped=%llu skipped_pct=%.1f", g_combatInserts,
        g_combatSkipped, g_combatInserts ? 100.0 * g_combatSkipped / g_combatInserts : 0.0);
}
#endif

// ---- AI megastructure placement ----
//
// In a country's weekly AI update, CAIInteriorMinister::BuildMegaStructure calls
// FindBestPositionForMegaStructure for a megastructure type and a construction ship. That scores
// every system the ship can reach, and each score calls CMegaStructureType::CanQueue, which ends in
// CanAfford(type, country): the type's cost for the country, from its modifiers, checked against
// the country's resources. The system plays no part in it, and nothing in the scoring loop changes
// the country (the AI only posts commands, and runs with the game state read-only). So within one
// FindBestPosition call, on its thread, the answer for a (type, country) is computed once.
// Calls that ask for the reason text (a CString*) always run the game's function.
//
// The weekly update of the largest AI empire is what the main thread waits for at the end of the
// parallel AI update; this placement search is a large part of it (re/simulation_speed.md).
//
// [speed] mega_afford_cache=0 turns this off; mega_afford_verify=1 also runs the game's function
// on every cached answer and logs any difference.

locate::MegaAffordLocations g_afford;
game::CanAffordFn g_origCanAfford = nullptr;
game::FindBestPositionFn g_origFindBest = nullptr;
bool g_affordVerify = false;
devstats::Counter g_affordScopes{0}, g_affordCalls{0}, g_affordCached{0};
std::atomic<uint64_t> g_affordMismatches{0}; // limits the verify log

struct AffordEntry {
    const uint8_t* type;
    const uint8_t* country;
    bool result;
};
thread_local int t_affordDepth = 0;
thread_local std::vector<AffordEntry> t_affordCache;

bool __fastcall CanAffordHook(const uint8_t* type, const uint8_t* country, void* why) {
    if (t_affordDepth == 0 || why != nullptr)
        return g_origCanAfford(type, country, why);
    g_affordCalls.fetch_add(1, std::memory_order_relaxed);
    for (const AffordEntry& e : t_affordCache) {
        if (e.type != type || e.country != country)
            continue;
        g_affordCached.fetch_add(1, std::memory_order_relaxed);
        if (g_affordVerify) {
            bool game = g_origCanAfford(type, country, why);
            if (game != e.result && g_affordMismatches.fetch_add(1) < 20) {
                Log(LogLevel::Error, "mega_afford", "CanAfford MISMATCH: type %p country %p: game %d, cached %d", type,
                    country, game, e.result);
            }
            return game;
        }
        return e.result;
    }
    bool result = g_origCanAfford(type, country, why);
    t_affordCache.push_back({type, country, result});
    return result;
}

// Scope for the cache: one FindBestPosition call on this thread.
struct AffordScope {
    AffordScope() { ++t_affordDepth; }
    ~AffordScope() {
        if (--t_affordDepth == 0)
            t_affordCache.clear();
    }
};

void* __fastcall FindBestHook(void* a, void* b, void* c, void* d, void* e, void* f, void* g) {
    g_affordScopes.fetch_add(1, std::memory_order_relaxed);
    AffordScope scope;
    return g_origFindBest(a, b, c, d, e, f, g);
}

void InstallMegaAfford(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "mega_afford_cache", true)) {
        Log(LogLevel::Info, "mega_afford", "off (mega_afford_cache=0)");
        return;
    }
    g_affordVerify = IniOn(self, "speed", "mega_afford_verify", false);
    std::string error;
    if (!locate::LocateMegaAfford(img, g_afford, error)) {
        Log(LogLevel::Error, "mega_afford", "%s; off", error.c_str());
        return;
    }
    Log(LogLevel::Debug, "mega_afford", "CanAfford +%llX, FindBestPositionForMegaStructure +%llX",
        Rva(g_afford.canAfford), Rva(g_afford.findBest));
    // CanAfford first: until FindBestPosition is hooked, t_affordDepth stays 0 and it passes through.
    auto afford =
        InstallJumpHook(g_afford.canAfford, locate::kCanAffordStolenBytes, reinterpret_cast<void*>(&CanAffordHook));
    if (!afford) {
        Log(LogLevel::Error, "mega_afford", "failed to hook CanAfford; off");
        return;
    }
    g_origCanAfford = reinterpret_cast<game::CanAffordFn>(afford);
    auto find = InstallJumpHook(g_afford.findBest, locate::kFindBestPositionStolenBytes,
                                reinterpret_cast<void*>(&FindBestHook));
    if (!find) {
        Log(LogLevel::Error, "mega_afford", "failed to hook FindBestPositionForMegaStructure; off");
        return;
    }
    g_origFindBest = reinterpret_cast<game::FindBestPositionFn>(find);
    Log(LogLevel::Info, "mega_afford", "hooks installed; CanAfford cached per search%s",
        g_affordVerify ? ", verifying every cached answer against the game's" : "");
}

// ---- AI fleet assignment distances ----
//
// CAIMilitaryMinister::TryAssignMilitaryFleetsToGroup sorts the country's available fleets by their
// distance to the group's target. Its comparator calls CGalacticMapCache::GetDistance for both
// fleets on every comparison: a bypass-aware path search each time, so a sort of F fleets runs
// about 2·F·log F searches for only F distinct answers (re/late_game_461.md section 2). The sort
// runs inside the country's AI update, with the game state read-only, and the distance depends only
// on (country, from, to); so within one sort call, on its thread, each answer is computed once.
// Outside the two sort calls GetDistance runs unchanged.
//
// [speed] ai_distance_cache=0 turns this off; ai_distance_verify=1 also runs the game's function
// on every cached answer, returns the game's and logs any difference.

locate::AiDistanceLocations g_aiDist;
using GetDistanceFn = int64_t*(__fastcall*)(int64_t* out, const void* country, const void* from, const void* to);
using InsertionSortFn = void*(__fastcall*)(void* first, void* last, void* pred);
using StableSortFn = void*(__fastcall*)(void* first, void* last, int64_t count, void* buffer, int64_t size,
                                        void* pred);
GetDistanceFn g_origGetDistance = nullptr;
InsertionSortFn g_origInsertionSort = nullptr;
StableSortFn g_origStableSort = nullptr;
bool g_aiDistVerify = false;
devstats::Counter g_aiDistScopes{0}, g_aiDistCalls{0}, g_aiDistCached{0};
std::atomic<uint64_t> g_aiDistMismatches{0}; // limits the verify log

struct AiDistKey {
    const void* country;
    const void* from;
    const void* to;
    bool operator==(const AiDistKey& o) const { return country == o.country && from == o.from && to == o.to; }
};
struct AiDistHash {
    size_t operator()(const AiDistKey& k) const {
        auto h = reinterpret_cast<uintptr_t>(k.country) * 0x9E3779B97F4A7C15ull;
        h ^= reinterpret_cast<uintptr_t>(k.from) + 0x7F4A7C159E3779B9ull + (h << 6) + (h >> 2);
        h ^= reinterpret_cast<uintptr_t>(k.to) + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
        return static_cast<size_t>(h);
    }
};
thread_local int t_aiDistDepth = 0;
thread_local std::unordered_map<AiDistKey, int64_t, AiDistHash> t_aiDistCache;

int64_t* __fastcall GetDistanceHook(int64_t* out, const void* country, const void* from, const void* to) {
    if (t_aiDistDepth == 0)
        return g_origGetDistance(out, country, from, to);
    g_aiDistCalls.fetch_add(1, std::memory_order_relaxed);
    AiDistKey key{country, from, to};
    auto it = t_aiDistCache.find(key);
    if (it == t_aiDistCache.end()) {
        int64_t* r = g_origGetDistance(out, country, from, to);
        t_aiDistCache.emplace(key, *out);
        return r;
    }
    g_aiDistCached.fetch_add(1, std::memory_order_relaxed);
    if (g_aiDistVerify) {
        int64_t* r = g_origGetDistance(out, country, from, to);
        if (*out != it->second && g_aiDistMismatches.fetch_add(1) < 20) {
            Log(LogLevel::Error, "ai_distance", "GetDistance MISMATCH: country %p %p -> %p: game %lld, cached %lld",
                country, from, to, static_cast<long long>(*out), static_cast<long long>(it->second));
        }
        return r;
    }
    *out = it->second;
    return out;
}

// Scope for the cache: one sort call on this thread.
struct AiDistScope {
    AiDistScope() {
        g_aiDistScopes.fetch_add(1, std::memory_order_relaxed);
        ++t_aiDistDepth;
    }
    ~AiDistScope() {
        if (--t_aiDistDepth == 0)
            t_aiDistCache.clear();
    }
};

void* __fastcall InsertionSortHook(void* first, void* last, void* pred) {
    AiDistScope scope;
    return g_origInsertionSort(first, last, pred);
}

void* __fastcall StableSortHook(void* first, void* last, int64_t count, void* buffer, int64_t size, void* pred) {
    AiDistScope scope;
    return g_origStableSort(first, last, count, buffer, size, pred);
}

void InstallAiDistance(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "ai_distance_cache", true)) {
        Log(LogLevel::Info, "ai_distance", "off (ai_distance_cache=0)");
        return;
    }
    g_aiDistVerify = IniOn(self, "speed", "ai_distance_verify", false);
    std::string error;
    if (!locate::LocateAiDistance(img, g_aiDist, error)) {
        Log(LogLevel::Error, "ai_distance", "%s; off", error.c_str());
        return;
    }
    Log(LogLevel::Debug, "ai_distance", "GetDistance +%llX, sort calls +%llX and +%llX", Rva(g_aiDist.getDistance),
        Rva(g_aiDist.insertionCall), Rva(g_aiDist.stableCall));
    // GetDistance first: until a sort call is redirected, t_aiDistDepth stays 0 and it passes through.
    auto dist = InstallJumpHook(g_aiDist.getDistance, locate::kGetDistanceStolenBytes,
                                reinterpret_cast<void*>(&GetDistanceHook));
    if (!dist) {
        Log(LogLevel::Error, "ai_distance", "failed to hook GetDistance; off");
        return;
    }
    g_origGetDistance = reinterpret_cast<GetDistanceFn>(dist);
    g_origInsertionSort = reinterpret_cast<InsertionSortFn>(g_aiDist.insertionSort);
    g_origStableSort = reinterpret_cast<StableSortFn>(g_aiDist.stableSort);
    if (!RedirectCall(g_aiDist.insertionCall, reinterpret_cast<const void*>(&InsertionSortHook)) ||
        !RedirectCall(g_aiDist.stableCall, reinterpret_cast<const void*>(&StableSortHook))) {
        // A redirected call alone is harmless: it only opens a scope the cache answers exactly.
        Log(LogLevel::Error, "ai_distance", "failed to redirect the sort calls; caching where redirected");
        return;
    }
    Log(LogLevel::Info, "ai_distance", "hooks installed; GetDistance cached per fleet sort%s",
        g_aiDistVerify ? ", verifying every cached answer against the game's" : "");
}

#ifdef SEF_DEV_STATS
void LogAiDistanceStats() {
    if (!g_origGetDistance)
        return;
    uint64_t calls = g_aiDistCalls.load(), cached = g_aiDistCached.load();
    Log(LogLevel::Stats, "ai_distance", "sorts=%llu calls=%llu cached=%llu cached_pct=%.1f verify=%d mismatches=%llu",
        g_aiDistScopes.load(), calls, cached, calls ? 100.0 * cached / calls : 0.0, g_aiDistVerify,
        g_aiDistMismatches.load());
}
#endif

// ---- Ship modifier lookups ----
//
// CShipSize::GetModifierValue answers every ship stat (regen, evasion, hit points, armor, shields,
// damage, ranges, combat targeting): it searches the ship's modifier type array from the start for
// the type, then again for its hull-size variant (GetModifierType), and adds both values, clamped
// for flagged types. Lists hold about 40 entries and both searches usually find nothing, so a call
// compares about 80 ints (re/late_game_461.md section 3). This replaces the function with the same
// steps, the two searches done in one SIMD pass (shipmodifier.h): the same first indices, values and
// clamping. The pattern matches the whole function, so it only installs on code that does exactly
// this.
//
// [speed] fast_ship_modifiers=0 turns this off; fast_ship_modifiers_verify=1 also runs the game's
// function on every call, returns the game's answer and logs any difference.

locate::ShipModifierLocations g_shipMod;
using ShipModifierValueFn = int64_t*(__fastcall*)(const uint8_t* size, int64_t* out, const uint8_t* mod, int32_t type);
using ShipModifierTypeFn = int32_t(__fastcall*)(const uint8_t* size, int32_t type);
ShipModifierValueFn g_origShipModValue = nullptr;
ShipModifierTypeFn g_shipModType = nullptr;
bool g_shipModAvx2 = false;
bool g_shipModVerify = false;
devstats::Counter g_shipModCalls{0};
std::atomic<uint64_t> g_shipModMismatches{0};

inline bool ShipModifierClamps(const uint8_t* table, int32_t type) {
    return (*reinterpret_cast<const uint32_t*>(table + static_cast<int64_t>(type) * 0xB0 + 0xA8) >> 5 & 1) != 0;
}

int64_t ShipModifierValue(const uint8_t* size, const uint8_t* mod, int32_t type) {
    const int n = *reinterpret_cast<const int32_t*>(mod + 0x1C);
    const int32_t sizeType = g_shipModType(size, type);
    if (n <= 0)
        return 0;
    const int32_t* types = *reinterpret_cast<const int32_t* const*>(mod + 0x10);
    shipmod::Found f =
        g_shipModAvx2 ? shipmod::FindAvx2(types, n, type, sizeType) : shipmod::FindSse2(types, n, type, sizeType);
    if (f.first < 0 && f.second < 0)
        return 0;
    const uint8_t* values = *reinterpret_cast<const uint8_t* const*>(mod + 0x38);
    const uint8_t* table = *g_shipMod.typeTable;
    uint64_t sum = 0;
    if (f.first >= 0)
        sum += static_cast<uint64_t>(shipmod::Clamped(
            *reinterpret_cast<const int64_t*>(values + static_cast<int64_t>(f.first) * 16), ShipModifierClamps(table, type)));
    if (f.second >= 0)
        sum += static_cast<uint64_t>(
            shipmod::Clamped(*reinterpret_cast<const int64_t*>(values + static_cast<int64_t>(f.second) * 16),
                             ShipModifierClamps(table, sizeType)));
    return static_cast<int64_t>(sum);
}

int64_t* __fastcall ShipModifierValueHook(const uint8_t* size, int64_t* out, const uint8_t* mod, int32_t type) {
    g_shipModCalls.fetch_add(1, std::memory_order_relaxed);
    int64_t value = ShipModifierValue(size, mod, type);
    if (g_shipModVerify) {
        int64_t* r = g_origShipModValue(size, out, mod, type);
        if (*out != value && g_shipModMismatches.fetch_add(1) < 20) {
            Log(LogLevel::Error, "ship_modifiers", "GetModifierValue MISMATCH: modifier %p type %d: game %lld, ours %lld",
                mod, type, static_cast<long long>(*out), static_cast<long long>(value));
        }
        return r;
    }
    *out = value;
    return out;
}

void InstallShipModifiers(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "fast_ship_modifiers", true)) {
        Log(LogLevel::Info, "ship_modifiers", "off (fast_ship_modifiers=0)");
        return;
    }
    g_shipModVerify = IniOn(self, "speed", "fast_ship_modifiers_verify", false);
    std::string error;
    if (!locate::LocateShipModifiers(img, g_shipMod, error)) {
        Log(LogLevel::Error, "ship_modifiers", "%s; off", error.c_str());
        return;
    }
    g_shipModType = reinterpret_cast<ShipModifierTypeFn>(g_shipMod.getType);
    g_shipModAvx2 = IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) != 0;
    Log(LogLevel::Debug, "ship_modifiers", "GetModifierValue +%llX, GetModifierType +%llX", Rva(g_shipMod.getValue),
        Rva(g_shipMod.getType));
    auto orig = InstallJumpHook(g_shipMod.getValue, locate::kShipModifierValueStolenBytes,
                                reinterpret_cast<void*>(&ShipModifierValueHook));
    if (!orig) {
        Log(LogLevel::Error, "ship_modifiers", "failed to hook GetModifierValue; off");
        return;
    }
    g_origShipModValue = reinterpret_cast<ShipModifierValueFn>(orig);
    Log(LogLevel::Info, "ship_modifiers", "hooks installed; GetModifierValue searches with %s%s",
        g_shipModAvx2 ? "AVX2" : "SSE2", g_shipModVerify ? ", verifying every answer against the game's" : "");
}

#ifdef SEF_DEV_STATS
void LogShipModifierStats() {
    if (!g_origShipModValue)
        return;
    Log(LogLevel::Stats, "ship_modifiers", "calls=%llu verify=%d mismatches=%llu", g_shipModCalls.load(),
        g_shipModVerify, g_shipModMismatches.load());
}
#endif

// ---- Faction approval ----
//
// CPopFactionDemandType::CalcApprovalEffect (4.6.x) runs for every demand of every faction each time
// approval is evaluated, on the main thread and the workers: 3% of each on late-game saves. It copies
// the country's and the faction's modifiers into a new array to look up one modifier type, and 83%
// of its time is those copies (re/script_profile_461.md section 1). This replaces it with the same
// steps on the two modifiers where they are (factionapproval.h): IsFulfilled picks the approval and
// the type, the same country lookup, the same first entries, clamp, floor and fixed-point products.
//
// [speed] fast_faction_approval=0 turns this off; fast_faction_approval_verify=1 also runs the
// game's function on every call, returns the game's answer and logs any difference.

locate::FactionApprovalLocations g_faction;
using FactionApprovalFn = int64_t*(__fastcall*)(const uint8_t* demand, int64_t* out, const uint8_t* faction);
using FactionFulfilledFn = bool(__fastcall*)(const uint8_t* demand, const uint8_t* faction);
FactionApprovalFn g_origFactionApproval = nullptr;
FactionFulfilledFn g_factionFulfilled = nullptr;
bool g_factionVerify = false;
devstats::Counter g_factionCalls{0};
std::atomic<uint64_t> g_factionMismatches{0};
// In verify mode, both functions on the same calls: ours first (colder caches), then the game's.
devstats::Timer g_factionOurs, g_factionGame;

// A CModifier's value for `type`, as the game's multiplier reads each modifier it is given.
int64_t FactionModifierValue(const uint8_t* mod, int32_t type, bool clamp) {
    return factionapproval::ModifierValue(*reinterpret_cast<const int32_t* const*>(mod + 0x10),
                                          *reinterpret_cast<const int32_t*>(mod + 0x1C),
                                          *reinterpret_cast<const uint8_t* const*>(mod + 0x38), type, clamp);
}

int64_t FactionApproval(const uint8_t* demand, const uint8_t* faction) {
    const int which = g_factionFulfilled(demand, faction) ? 0 : 1;
    const int64_t approval = *reinterpret_cast<const int64_t*>(demand + g_faction.approval[which]);
    const int32_t type = g_faction.type[which];
    // The faction's country, or the null country, as the game looks it up.
    const uint32_t id = *reinterpret_cast<const uint32_t*>(faction + g_faction.factionCountry);
    const uint8_t* country = nullptr;
    if (const uint8_t* db = *g_faction.countryDb) {
        const uint32_t index = id & 0xFFFFFF;
        if (index < *reinterpret_cast<const uint32_t*>(db + 0x20)) {
            const uint8_t* entries = *reinterpret_cast<const uint8_t* const*>(db + 0x18);
            const uint8_t* obj = *reinterpret_cast<const uint8_t* const*>(entries + 8 + static_cast<size_t>(index) * 16);
            if (obj && *reinterpret_cast<const uint32_t*>(obj + g_faction.countryId) == id)
                country = obj;
        }
    }
    if (!country)
        country = *g_faction.nullCountry;
    const uint8_t* record = *g_faction.typeTable + static_cast<int64_t>(type) * 0xB0;
    const int64_t floor = *reinterpret_cast<const int64_t*>(record + 0xA0);
    const bool clamp = (*reinterpret_cast<const uint32_t*>(record + 0xA8) >> 5 & 1) != 0;
    const uint64_t sum = static_cast<uint64_t>(FactionModifierValue(country + g_faction.countryModifier, type, clamp)) +
                         static_cast<uint64_t>(FactionModifierValue(faction + g_faction.factionModifier, type, clamp));
    return factionapproval::Effect(approval, factionapproval::Multiplier(static_cast<int64_t>(sum), floor));
}

int64_t* __fastcall FactionApprovalHook(const uint8_t* demand, int64_t* out, const uint8_t* faction) {
    g_factionCalls.fetch_add(1, std::memory_order_relaxed);
    if (g_factionVerify) {
        LONGLONG start = devstats::Ticks();
        const int64_t value = FactionApproval(demand, faction);
        g_factionOurs.AddSince(start);
        start = devstats::Ticks();
        int64_t* r = g_origFactionApproval(demand, out, faction);
        g_factionGame.AddSince(start);
        if (*out != value && g_factionMismatches.fetch_add(1) < 20) {
            Log(LogLevel::Error, "faction_approval", "CalcApprovalEffect MISMATCH: demand %p faction %p: game %lld, ours %lld",
                demand, faction, static_cast<long long>(*out), static_cast<long long>(value));
        }
        return r;
    }
    *out = FactionApproval(demand, faction);
    return out;
}

void InstallFactionApproval(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "fast_faction_approval", true)) {
        Log(LogLevel::Info, "faction_approval", "off (fast_faction_approval=0)");
        return;
    }
    g_factionVerify = IniOn(self, "speed", "fast_faction_approval_verify", false);
    std::string error;
    if (!locate::LocateFactionApproval(img, g_faction, error)) {
        // 4.5.x has a different approval function; 4.6.0 and later must match.
        if (!locate::IsLoadRequestBuild(img))
            Log(LogLevel::Info, "faction_approval", "off: needs Stellaris 4.6.0 or later");
        else
            Log(LogLevel::Error, "faction_approval", "%s; off", error.c_str());
        return;
    }
    g_factionFulfilled = reinterpret_cast<FactionFulfilledFn>(g_faction.isFulfilled);
    Log(LogLevel::Debug, "faction_approval", "CalcApprovalEffect +%llX, IsFulfilled +%llX, types 0x%X/0x%X",
        Rva(g_faction.calcApproval), Rva(g_faction.isFulfilled), g_faction.type[0], g_faction.type[1]);
    auto orig = InstallJumpHook(g_faction.calcApproval, locate::kFactionApprovalStolenBytes,
                                reinterpret_cast<void*>(&FactionApprovalHook));
    if (!orig) {
        Log(LogLevel::Error, "faction_approval", "failed to hook CalcApprovalEffect; off");
        return;
    }
    g_origFactionApproval = reinterpret_cast<FactionApprovalFn>(orig);
    Log(LogLevel::Info, "faction_approval", "hooks installed; demands' approval read without copying modifiers%s",
        g_factionVerify ? ", verifying every answer against the game's" : "");
}

#ifdef SEF_DEV_STATS
void LogFactionApprovalStats() {
    if (!g_origFactionApproval)
        return;
    const auto ours = g_factionOurs.Total(), game = g_factionGame.Total();
    Log(LogLevel::Stats, "faction_approval", "calls=%llu verify=%d mismatches=%llu ours_ms=%.1f game_ms=%.1f",
        g_factionCalls.load(), g_factionVerify, g_factionMismatches.load(), ours.ms, game.ms);
}
#endif

// --- Army names (fast_army_names) ----------------------------------------------------------------
//
// Naming a new army hashes the name of every army the country owns, and each of those names is first
// serialized through a chain of temporary strings (re/monthly_update_461.md). On late-game saves this
// is most of the armies spawned with new pops at a month start. The two loops' Serialize calls get
// the same text from armynames::Append, written into one reused buffer and handed back as a kind-1
// CString, which the loop hashes and does not free (speed_patterns.h, LocateArmyNames).
//
// [speed] fast_army_names=0 turns this off; fast_army_names_verify=1 also runs the game's Serialize on
// every call, returns the game's text and logs any difference.

locate::ArmyNameLocations g_armyNames;
using NameSerializeFn = game::String*(__fastcall*)(const uint8_t* name, game::String* out);
NameSerializeFn g_nextArmyNameSerialize[2] = {};
bool g_armyNamesVerify = false;
bool g_armyNamesFault = false; // a fault reading a name: the game's function from then on
devstats::Counter g_armyNameCalls{0};
std::atomic<uint64_t> g_armyNameMismatches{0};
devstats::Counter g_armyNameFallbacks{0};
devstats::Timer g_armyNameOurs, g_armyNameGame;

// 1: `out` holds the text; 0: nested too deep; -1: a fault.
int AppendArmyName(const uint8_t* name, std::string& out) {
    __try {
        return armynames::Append(name, g_armyNames.layout, out) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

template <int N>
game::String* __fastcall ArmyNameSerializeHook(const uint8_t* name, game::String* out) {
    g_armyNameCalls.fetch_add(1, std::memory_order_relaxed);
    // The loop hashes the text before its next call, so one buffer per thread is enough.
    thread_local std::string text;
    text.clear();
    LONGLONG start = devstats::Ticks();
    const int ok = g_armyNamesFault ? 0 : AppendArmyName(name, text);
    g_armyNameOurs.AddSince(start);
    if (ok != 1) {
        if (ok < 0 && !g_armyNamesFault) {
            g_armyNamesFault = true;
            Log(LogLevel::Error, "army_names", "a fault reading army name %p; the game's own serializer from now on", name);
        }
        g_armyNameFallbacks.fetch_add(1, std::memory_order_relaxed);
        return g_nextArmyNameSerialize[N](name, out);
    }
    if (g_armyNamesVerify) {
        start = devstats::Ticks();
        game::String* r = g_nextArmyNameSerialize[N](name, out);
        g_armyNameGame.AddSince(start);
        if (std::string_view(r->data(), r->size) != text && g_armyNameMismatches.fetch_add(1) < 20)
            Log(LogLevel::Error, "army_names", "Serialize MISMATCH for %p: game \"%.*s\" (%zu), ours \"%s\" (%zu)", name,
                static_cast<int>((std::min)(r->size, size_t{200})), r->data(), r->size, text.c_str(), text.size());
        return r;
    }
    *out = game::Borrow(text);
    return out;
}

void InstallArmyNames(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "fast_army_names", true)) {
        Log(LogLevel::Info, "army_names", "off (fast_army_names=0)");
        return;
    }
    g_armyNamesVerify = IniOn(self, "speed", "fast_army_names_verify", false);
    std::string error;
    if (!locate::LocateArmyNames(img, g_armyNames, error)) {
        Log(LogLevel::Error, "army_names", "%s; off", error.c_str());
        return;
    }
    const uint32_t group = g_hooks.BeginGroup("fast_army_names");
    const bool ok =
        RegisterCallHook("fast_army_names", g_armyNames.sites[0], reinterpret_cast<void*>(&ArmyNameSerializeHook<0>),
                         reinterpret_cast<void**>(&g_nextArmyNameSerialize[0]), hooks::Role::Replace,
                         hooks::kFlagNone, 0, group) &&
        RegisterCallHook("fast_army_names", g_armyNames.sites[1], reinterpret_cast<void*>(&ArmyNameSerializeHook<1>),
                         reinterpret_cast<void**>(&g_nextArmyNameSerialize[1]), hooks::Role::Replace,
                         hooks::kFlagNone, 0, group);
    if (!ok) {
        g_hooks.AbortGroup(group);
        Log(LogLevel::Error, "army_names", "could not redirect the army name loops; off");
        return;
    }
    const auto& l = g_armyNames.layout;
    Log(LogLevel::Info, "army_names",
        "on: army name hashes from serialized text without temporary strings (calls +%llX, +%llX; Serialize +%llX, "
        "key +0x%X, variables +0x%X/+0x%X, value +0x%X)%s",
        Rva(g_armyNames.sites[0]), Rva(g_armyNames.sites[1]), Rva(g_armyNames.serialize), l.key, l.varsData,
        l.varsSize, l.varValue, g_armyNamesVerify ? ", verifying every text against the game's" : "");
}

#ifdef SEF_DEV_STATS
void LogArmyNameStats() {
    if (!g_nextArmyNameSerialize[0])
        return;
    const auto ours = g_armyNameOurs.Total(), game = g_armyNameGame.Total();
    Log(LogLevel::Stats, "army_names", "calls=%llu fallbacks=%llu verify=%d mismatches=%llu ours_ms=%.1f game_ms=%.1f",
        g_armyNameCalls.load(), g_armyNameFallbacks.load(), g_armyNamesVerify, g_armyNameMismatches.load(), ours.ms,
        game.ms);
}
#endif

#ifdef SEF_DEV_STATS
void LogAffordStats() {
    if (!g_origFindBest)
        return;
    uint64_t calls = g_affordCalls.load(), cached = g_affordCached.load();
    Log(LogLevel::Stats, "mega_afford",
        "searches=%llu calls=%llu cached=%llu cached_pct=%.1f verify=%d mismatches=%llu", g_affordScopes.load(), calls,
        cached, calls ? 100.0 * cached / calls : 0.0, g_affordVerify, g_affordMismatches.load());
}
#endif
