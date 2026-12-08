// fast_hyperlane_distances: the all-pairs hyperlane distance rebuild without its A* searches when
// the galaxy has only grown (hyperlanedistances.h; spawnsystem_patterns.h LocateDistances;
// re/spawn_system.md). Included by dllmain.cpp after spawnsystem_runtime.inl, whose DistancesHook
// calls RebuildDistances and whose InstallSpawnSystem calls InstallFastDistances.
//
// Each rebuild reads the systems and their lanes and compares them with those of the last rebuild:
//   - only grown (new systems, new lanes): the kept table is brought up to date (one pass over the
//     pairs per new lane), then the game's rebuild runs with its A* answering every pair from it, so
//     the table's size, its layout and the bypass distances stay the game's own;
//   - anything else (a lane removed, another game): the game's rebuild, with its own A*, whose
//     result is copied to be kept.
// [diagnostics] hyperlane_distances_verify=1 runs the game's own rebuild every time and compares.
// The A* can differ from the kept table where two paths are within a few millionths of a map unit
// of each other, so the setting is in [galaxy] and in the multiplayer checksum.

spawnsystem::DistanceLocations g_distAt{};
bool g_fastDistances = false;   // [galaxy] fast_hyperlane_distances
bool g_distancesVerify = false; // [diagnostics] hyperlane_distances_verify

using FindPathFn = int64_t*(__fastcall*)(int64_t* result, const uint8_t* from, const uint8_t* to, int64_t* distance,
                                         uint8_t* distances, void* scratch, uint8_t* jumps);
FindPathFn g_origFindPath = nullptr;
DistancesFn g_origFastDistances = nullptr;

lanedist::Graph g_distGraph; // the galaxy at the last rebuild
lanedist::Table g_distTable; // its table, equal to the game's while g_distValid
bool g_distValid = false;

// While a rebuild is served: the table the A* answers from. The A* runs on worker threads.
std::atomic<const lanedist::Table*> g_distServe{nullptr};
std::atomic<uint8_t*> g_distTables[2] = {}; // the game's distance and jump tables, as the A* last saw them
std::atomic<uint64_t> g_distMisses{0};      // A* calls the kept table could not answer
std::atomic<bool> g_distFaulted{false};     // a fault: the fast rebuild is off from the next one

struct DistanceCounts {
    uint64_t served = 0, full = 0, verified = 0, verifyMismatches = 0;
    int fullLogged = 0;
};
DistanceCounts g_distCounts;

// One pair from the kept table: the distance, and the jump count written to the game's jump table.
// False (the game's A* runs) for a pair the table does not hold. No C++ objects, for __try.
bool ServePair(const lanedist::Table& t, const uint8_t* from, const uint8_t* to, int64_t* distance, uint8_t* jumps,
               int64_t* result) {
    __try {
        const uint32_t a = *reinterpret_cast<const uint32_t*>(from + g_spawnAt.objectId) & 0xFFFFFF;
        const uint32_t b = *reinterpret_cast<const uint32_t*>(to + g_spawnAt.objectId) & 0xFFFFFF;
        if (a == b || a >= t.n || b >= t.n)
            return false;
        const uint64_t i = lanedist::Table::Index(a, b);
        const int64_t d = t.dist.data()[i];
        if (d != lanedist::kUnknown) {
            const uint32_t lo = a < b ? a : b, hi = a < b ? b : a;
            auto rows = *reinterpret_cast<const uint32_t* const*>(jumps + g_distAt.tableRows);
            const uint32_t rowCount = *reinterpret_cast<const uint32_t*>(jumps + g_distAt.tableRows + 0xC);
            if (hi >= rowCount)
                return false;
            auto data = *reinterpret_cast<uint16_t* const*>(jumps + g_distAt.tableData);
            data[size_t(rows[lo]) + (hi - lo - 1)] = t.jumps.data()[i];
        }
        *distance = d;
        *result = d;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_distFaulted.store(true, std::memory_order_relaxed);
        return false;
    }
}

int64_t* __fastcall FindPathHook(int64_t* result, const uint8_t* from, const uint8_t* to, int64_t* distance,
                                 uint8_t* distances, void* scratch, uint8_t* jumps) {
    g_distTables[0].store(distances, std::memory_order_relaxed);
    g_distTables[1].store(jumps, std::memory_order_relaxed);
    if (const lanedist::Table* t = g_distServe.load(std::memory_order_acquire)) {
        if (ServePair(*t, from, to, distance, jumps, result))
            return result;
        g_distMisses.fetch_add(1, std::memory_order_relaxed);
    }
    return g_origFindPath(result, from, to, distance, distances, scratch, jumps);
}

// The systems the rebuild is given (CPdxArray<TPdxRef<CGalacticObject>>: data +8, count +0x14) and
// their lanes. Only references to C++ objects here, for __try. False on a fault or a galaxy beyond
// the A*'s 16-bit node indices.
bool ReadDistanceGraph(const uint8_t* systems, lanedist::Graph& g) {
    const auto& at = g_spawnAt;
    __try {
        const uint8_t* db = *at.systemDb;
        if (!db)
            return false;
        auto ids = *reinterpret_cast<const uint32_t* const*>(systems + 8);
        const int count = *reinterpret_cast<const int*>(systems + 0x14);
        auto entries = *reinterpret_cast<const uint8_t* const*>(db + 0x18);
        const uint32_t slots = *reinterpret_cast<const uint32_t*>(db + 0x20);
        for (int i = 0; i < count; ++i) {
            const uint32_t id = ids[i], slot = id & 0xFFFFFF;
            if (slot >= slots)
                continue;
            auto object = *reinterpret_cast<const uint8_t* const*>(entries + 8 + size_t(slot) * 16);
            if (!object || *reinterpret_cast<const uint32_t*>(object + at.objectId) != id)
                continue;
            if (slot >= 0x7FFF)
                return false;
            if (slot >= g.Size()) {
                g.ids.resize(slot + 1, 0);
                g.lanes.resize(slot + 1);
            }
            g.ids[slot] = id;
            auto lanes = *reinterpret_cast<const uint8_t* const*>(object + at.lanes);
            const int laneCount = *reinterpret_cast<const int*>(object + at.laneCount);
            auto& out = g.lanes[slot];
            out.clear();
            for (int j = 0; j < laneCount; ++j) {
                const uint8_t* lane = lanes + size_t(j) * at.laneSize;
                // The other system's id for now; made an index once every system is in.
                out.push_back({*reinterpret_cast<const uint32_t*>(lane + at.laneTo),
                               *reinterpret_cast<const int64_t*>(lane + g_distAt.laneLength)});
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Lane ids to indices; a lane to a system the rebuild was not given makes the graph incomplete.
void FinishDistanceGraph(lanedist::Graph& g) {
    for (auto& lanes : g.lanes) {
        size_t kept = 0;
        for (const lanedist::Lane& lane : lanes) {
            const uint32_t index = lane.to & 0xFFFFFF;
            if (index < g.Size() && g.ids[index] == lane.to)
                lanes[kept++] = {index, lane.length};
            else
                g.complete = false;
        }
        lanes.resize(kept);
    }
    g.Finish();
}

// The game's tables (pair (a, b), a < b, at data[rows[a] + b - a - 1]) copied into `t` for `n`
// systems. No C++ objects, for __try.
bool CopyGameTables(const uint8_t* dist, const uint8_t* jumps, uint32_t n, int64_t* outDist, uint16_t* outJumps) {
    __try {
        const auto& at = g_distAt;
        auto dRows = *reinterpret_cast<const uint32_t* const*>(dist + at.tableRows);
        auto jRows = *reinterpret_cast<const uint32_t* const*>(jumps + at.tableRows);
        const uint32_t dCount = *reinterpret_cast<const uint32_t*>(dist + at.tableRows + 0xC);
        const uint32_t jCount = *reinterpret_cast<const uint32_t*>(jumps + at.tableRows + 0xC);
        if (n > dCount || n > jCount)
            return false;
        auto dData = *reinterpret_cast<const int64_t* const*>(dist + at.tableData);
        auto jData = *reinterpret_cast<const uint16_t* const*>(jumps + at.tableData);
        for (uint32_t a = 0; a + 1 < n; ++a) {
            const size_t dBase = dRows[a], jBase = jRows[a];
            for (uint32_t b = a + 1; b < n; ++b) {
                const uint64_t i = lanedist::Table::Index(a, b);
                outDist[i] = dData[dBase + (b - a - 1)];
                outJumps[i] = jData[jBase + (b - a - 1)];
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// After the game's own rebuild: its table for `n` systems. Without an A* call yet no pair is known.
bool CaptureGameTable(uint32_t n, lanedist::Table& t) {
    t.Reset(n);
    uint8_t* dist = g_distTables[0].load(std::memory_order_relaxed);
    uint8_t* jumps = g_distTables[1].load(std::memory_order_relaxed);
    if (!dist || !jumps)
        return true;
    return CopyGameTables(dist, jumps, n, t.dist.data(), t.jumps.data());
}

void LogFullRebuild(const char* why, double ms, int systems) {
    ++g_distCounts.full;
    // A load makes a few; a script that removes lanes may make many.
    if (g_distCounts.fullLogged < 20 || g_distCounts.full % 100 == 0) {
        ++g_distCounts.fullLogged;
        Log(LogLevel::Info, "hyperlane_distances",
            "full rebuild (%s): %.1f ms, %d systems; %llu full, %llu fast so far", why, ms, systems, g_distCounts.full,
            g_distCounts.served);
    }
}

// Hooked as Role::Filter on BuildHyperlaneDistances(cache, systems).
void RebuildDistances(void* cache, void* systems) {
    if (!g_fastDistances || g_distFaulted.load(std::memory_order_relaxed)) {
        g_origFastDistances(cache, systems);
        g_distValid = false;
        return;
    }
    const LONGLONG start = Now();
    lanedist::Graph now;
    if (!ReadDistanceGraph(static_cast<const uint8_t*>(systems), now)) {
        g_origFastDistances(cache, systems);
        g_distValid = false;
        LogFullRebuild("the galaxy could not be read", Ms(Now() - start), -1);
        return;
    }
    FinishDistanceGraph(now);
    std::vector<lanedist::Edge> added;
    const char* why = "no table kept yet";
    const lanedist::Change change =
        g_distValid ? lanedist::Compare(g_distGraph, now, &added, &why) : lanedist::Change::Other;
    const int systemCount = static_cast<int>(now.Size());

    if (change == lanedist::Change::Other) {
        g_origFastDistances(cache, systems);
        g_distValid = CaptureGameTable(now.Size(), g_distTable);
        if (g_distValid)
            g_distGraph = std::move(now);
        LogFullRebuild(g_distValid ? why : "its result could not be read", Ms(Now() - start), systemCount);
        return;
    }

    lanedist::Update(g_distTable, now, added);
    if (g_distancesVerify) {
        const LONGLONG updated = Now();
        g_origFastDistances(cache, systems);
        const LONGLONG game = Now();
        lanedist::Table theirs;
        g_distValid = CaptureGameTable(now.Size(), theirs);
        if (!g_distValid) {
            Log(LogLevel::Warn, "hyperlane_distances", "verify: the game's table could not be read");
            return;
        }
        const lanedist::Difference d = lanedist::Diff(g_distTable, theirs);
        ++g_distCounts.verified;
        if (d.any) {
            ++g_distCounts.verifyMismatches;
            Log(LogLevel::Warn, "hyperlane_distances",
                "verify: %llu of %llu pairs differ in distance (%llu unknown on one side, largest %lld raw), "
                "%llu more in jumps only; first %u-%u: kept %lld/%u, game %lld/%u; %zu new lanes, %d systems",
                d.distances, d.pairs, d.unknownOnOneSide, d.largest, d.jumps, d.firstA, d.firstB,
                g_distTable.Distance(d.firstA, d.firstB), g_distTable.Jumps(d.firstA, d.firstB),
                theirs.Distance(d.firstA, d.firstB), theirs.Jumps(d.firstA, d.firstB), added.size(), systemCount);
        } else {
            Log(LogLevel::Info, "hyperlane_distances",
                "verify: all %llu pairs equal; %zu new lanes, %d systems; update %.1f ms, the game's rebuild %.1f ms",
                d.pairs, added.size(), systemCount, Ms(updated - start), Ms(game - updated));
        }
        g_distTable = std::move(theirs);
        g_distGraph = std::move(now);
        return;
    }

    g_distMisses.store(0, std::memory_order_relaxed);
    g_distServe.store(&g_distTable, std::memory_order_release);
    g_origFastDistances(cache, systems);
    g_distServe.store(nullptr, std::memory_order_release);
    ++g_distCounts.served;
    g_distGraph = std::move(now);
    const uint64_t misses = g_distMisses.load(std::memory_order_relaxed);
    if (misses || g_distFaulted.load(std::memory_order_relaxed)) {
        // The game searched those pairs itself and wrote its own paths: the kept table may differ.
        g_distValid = false;
        Log(LogLevel::Warn, "hyperlane_distances", "%llu pairs were searched by the game%s; the next rebuild is full",
            misses, g_distFaulted.load() ? " after a fault (the fast rebuild is now off)" : "");
    }
}

void __fastcall FastDistancesHook(void* cache, void* systems) {
    RebuildDistances(cache, systems);
}

void InstallFastDistances(HMODULE self, const locate::Image& img) {
    g_distancesVerify = IniOn(self, "diagnostics", "hyperlane_distances_verify", false);
    if (!IniOn(self, "galaxy", "fast_hyperlane_distances", false)) {
        Log(LogLevel::Info, "hyperlane_distances", "off (fast_hyperlane_distances=0)");
        return;
    }
    if (!g_spawnAt.distances) {
        Log(LogLevel::Error, "hyperlane_distances", "BuildHyperlaneDistances not located; fast_hyperlane_distances is off");
        return;
    }
    std::string error;
    if (!spawnsystem::LocateDistances(img, g_spawnAt, g_distAt, error)) {
        Log(LogLevel::Error, "hyperlane_distances", "%s; fast_hyperlane_distances is off", error.c_str());
        return;
    }
    const uint32_t gid = g_hooks.BeginGroup("hyperlane_distances");
    if (!RegisterJumpHook("hyperlane_distances", g_spawnAt.distances, spawnsystem::kDistancesStolen,
                          reinterpret_cast<void*>(&FastDistancesHook), reinterpret_cast<void**>(&g_origFastDistances),
                          hooks::Role::Filter, hooks::kFlagNone, 0, gid) ||
        !RegisterJumpHook("hyperlane_distances", g_distAt.findPath, spawnsystem::kFindPathStolen,
                          reinterpret_cast<void*>(&FindPathHook), reinterpret_cast<void**>(&g_origFindPath),
                          hooks::Role::Filter, hooks::kFlagNone, 0, gid)) {
        g_hooks.AbortGroup(gid);
        Log(LogLevel::Error, "hyperlane_distances", "failed to hook BuildHyperlaneDistances or A*; fast_hyperlane_distances is off");
        return;
    }
    g_fastDistances = true;
    Log(LogLevel::Info, "hyperlane_distances",
        "on; A* +%llX answered from the kept table while the galaxy only grows; tables data +0x%zx rows +0x%zx, "
        "lane length +0x%zx%s",
        Rva(g_distAt.findPath), g_distAt.tableData, g_distAt.tableRows, g_distAt.laneLength,
        g_distancesVerify ? "; verify: the game's rebuild runs every time and is compared" : "");
}
