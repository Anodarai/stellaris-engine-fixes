// spawn_system: the new system's hyperlane ([galaxy] spawn_lane_clearance), the time it costs
// ([diagnostics] spawn_trace) and the console command sef_spawn, which measures it. See
// re/spawn_system.md; the code and data are found by spawnsystem_patterns.h, the lane is chosen by
// hyperlanechoice.h. Included by dllmain.cpp inside its anonymous namespace, after
// scriptstorage_runtime.inl (FreeGameStringGuarded) and bench_runtime.inl (the console and tick
// hooks, RunOwnCommand, ReadInt).
//
// The lane: CSystemPlacementUtil::FindFinalPosition picks the new system's position, then the
// nearest of the possible systems as the one its hyperlane goes to, whatever lies between them.
// With spawn_lane_clearance=N the hook keeps that pick when the lane crosses no other lane and
// passes no other system within N map units, and otherwise takes the nearest possible system whose
// lane does; with none, the game's pick stays. The position and every random draw stay the game's.
// It changes results, so it is in the multiplayer checksum ([galaxy] in mpchecksum_runtime.inl).
// move_system uses the same function but keeps its own lane: its possible list can hold the moving
// system itself, at its old place.
//
// The time: hooks on ExecuteActual and the functions under it add up where each spawn's time goes:
// placement, SpawnSystem, GenerateGalacticMap (its UpdateDatabaseArrays and pixel table),
// InitializeSystem, and every BuildHyperlaneDistances (the all-pairs distance rebuild).

spawnsystem::Locations g_spawnAt{};
bool g_spawnHooked = false;
bool g_spawnTrace = false;                          // [diagnostics] spawn_trace: one log line per spawned system
int64_t g_laneClearance = 0;                        // raw fixed point (100000 = 1 map unit); 0: the game's lanes
constexpr int64_t kLaneCheckClearance = 3 * 100000; // for reports while the fix is off
uint8_t* g_spawnEffectCommand = nullptr;

using SpawnExecuteFn = void(__fastcall*)(uint8_t* effect, uint8_t* scope);
using FindPositionFn = uint8_t*(__fastcall*)(uint8_t* util, uint8_t* out, uint8_t* coordinate, uint8_t* scope,
                                             uint8_t* nearby, uint8_t* possible, uint8_t** target, int64_t* distance,
                                             void* name);
using SpawnSystemFn = uint8_t*(__fastcall*)(uint8_t* effect, uint8_t* coordinate, uint8_t* scope, void* initializer,
                                            void* counter);
using InitSystemFn = void(__fastcall*)(uint8_t* system, void* initializer, void* random, void* context, void* out,
                                       void* counter);
using StateFn = void(__fastcall*)(uint8_t* state);
using PixelTableFn = void(__fastcall*)(void* systems);
using PixelTableWithSizeFn = void(__fastcall*)(void* systems, int gridSize);
using DistancesFn = void(__fastcall*)(void* cache, void* systems);
using LengthSquaredFn = int64_t*(__fastcall*)(const int64_t* vector, int64_t* out);
using PositionFn = const uint8_t*(__fastcall*)(const uint8_t* positioned);

SpawnExecuteFn g_origSpawnExecute = nullptr;
FindPositionFn g_origFindPosition = nullptr;
SpawnSystemFn g_origSpawnSystem = nullptr;
InitSystemFn g_origInitSystem = nullptr;
StateFn g_origGenerateMap = nullptr;
StateFn g_origDatabaseArrays = nullptr;
PixelTableFn g_origPixelTable = nullptr;
PixelTableWithSizeFn g_origPixelTableWithSize = nullptr;
DistancesFn g_origDistances = nullptr;

// Where one spawn's time went, in QPC ticks; the nested parts are inside the ones above them.
struct SpawnTiming {
    LONGLONG total = 0, placement = 0, spawn = 0, init = 0, generate = 0, arrays = 0, pixel = 0, distances = 0;
    int generateCalls = 0, distanceCalls = 0;
};

// What FindFinalPosition's lane looked like.
struct LaneOutcome {
    bool checked = false; // a lane was chosen and read
    bool gameClean = false;
    bool moved = false;        // connected to another system than the game's pick
    size_t crossed = 0;        // lanes the game's pick crossed
    bool passesSystem = false; // the game's pick passed another system
    uint32_t nearSystem = 0, from = 0, to = 0;
    int candidates = 0;
};

struct SpawnRecord {
    SpawnTiming t;
    LaneOutcome lane;
    int32_t date = 0;
    int systemsBefore = 0, systemsAfter = 0;
    bool batch = false;
    uint32_t system = 0; // the new system's id
};

thread_local SpawnRecord* t_spawn = nullptr; // the spawn this thread is running, if any
thread_local int t_mapDepth = 0;             // map rebuilds in progress outside a spawn
thread_local SpawnTiming t_outside;          // the outermost of those

// Lane counters for the summary of sef_spawn.
struct LaneCounts {
    uint64_t checked = 0, clean = 0, moved = 0, kept = 0;
};
struct LaneCounters { // effects may run on other threads
    std::atomic<uint64_t> checked{0}, clean{0}, moved{0}, kept{0};
    LaneCounts Load() const { return {checked.load(), clean.load(), moved.load(), kept.load()}; }
};
LaneCounters g_laneCounts;

// ---------------------------------------------------------------------------
// Reading the galaxy

int32_t SpawnStateInt(size_t offset, int32_t fallback) {
    uint8_t* state = g_spawnAt.gameState ? *g_spawnAt.gameState : nullptr;
    int32_t value = fallback;
    if (!state || !ReadInt(state + offset, &value))
        return fallback;
    return value;
}

int SystemCount() {
    return SpawnStateInt(g_spawnAt.stateSystems + 0xC, -1);
}

bool SpawnBatchOpen() {
    return (SpawnStateInt(g_spawnAt.stateFlags, 0) & 1) != 0;
}

int32_t SpawnDate() {
    return g_bench.turnTick ? SpawnStateInt(g_bench.stateDate, 0) : 0;
}

// A system's position and id, through the virtual call the game makes. No C++ objects, for __try.
bool ReadSystem(const uint8_t* system, hyperlanechoice::System* out) {
    __try {
        const uint8_t* positioned = system + g_spawnAt.positionBase;
        auto vtable = *reinterpret_cast<const uintptr_t* const*>(positioned);
        auto position = reinterpret_cast<PositionFn>(vtable[g_spawnAt.positionSlot / 8])(positioned);
        out->id = *reinterpret_cast<const uint32_t*>(system + g_spawnAt.objectId);
        out->position = {*reinterpret_cast<const int64_t*>(position + 8),
                         *reinterpret_cast<const int64_t*>(position + 0x10)};
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct LaneInput {
    hyperlanechoice::Point p{};
    std::vector<hyperlanechoice::System> candidates, systems;
    std::vector<uint8_t*> candidateObjects;
    std::vector<hyperlanechoice::Lane> lanes;
    int game = -1; // the game's pick among the candidates
};

// hyperlanechoice.h's range for raw coordinates; galaxies are within about +-1e8.
constexpr int64_t kMaxCoordinate = 1000000000;
bool InRange(hyperlanechoice::Point p) {
    return p.x >= -kMaxCoordinate && p.x <= kMaxCoordinate && p.y >= -kMaxCoordinate && p.y <= kMaxCoordinate;
}

// The game skips a possible system less than 0.1 map units away on both axes.
bool TooClose(hyperlanechoice::Point a, hyperlanechoice::Point b) {
    return _abs64(a.x - b.x) < 10000 && _abs64(a.y - b.y) < 10000;
}

// The candidates (the game's possible list), every system and every lane. Only references to C++
// objects here, for __try. False on a fault, or when a system can't be read or lies outside the
// range the geometry takes: then the lane stays the game's.
bool CollectLaneInput(const uint8_t* possible, const uint8_t* gameTarget, LaneInput& in) {
    const auto& at = g_spawnAt;
    __try {
        const uint8_t* nullSystem = *at.nullSystem;
        auto objects = *reinterpret_cast<uint8_t* const* const*>(possible + 8);
        const int count = *reinterpret_cast<const int*>(possible + 0x14);
        for (int i = 0; i < count; ++i) {
            uint8_t* object = objects[i];
            hyperlanechoice::System s;
            if (!object || object == nullSystem)
                continue;
            if (!ReadSystem(object, &s) || !InRange(s.position))
                return false;
            if (TooClose(in.p, s.position))
                continue;
            if (object == gameTarget)
                in.game = static_cast<int>(in.candidates.size());
            in.candidates.push_back(s);
            in.candidateObjects.push_back(object);
        }
        const uint8_t* state = *at.gameState;
        const uint8_t* db = *at.systemDb;
        if (!state || !db)
            return false;
        auto ids = *reinterpret_cast<const uint32_t* const*>(state + at.stateSystems);
        const int systems = *reinterpret_cast<const int*>(state + at.stateSystems + 0xC);
        auto entries = *reinterpret_cast<const uint8_t* const*>(db + 0x18);
        const uint32_t slots = *reinterpret_cast<const uint32_t*>(db + 0x20);
        in.systems.reserve(systems);
        for (int i = 0; i < systems; ++i) {
            const uint32_t id = ids[i], slot = id & 0xFFFFFF;
            if (slot >= slots)
                continue;
            auto object = *reinterpret_cast<const uint8_t* const*>(entries + 8 + size_t(slot) * 16);
            if (!object || *reinterpret_cast<const uint32_t*>(object + at.objectId) != id)
                continue;
            hyperlanechoice::System s;
            if (!ReadSystem(object, &s) || !InRange(s.position))
                return false;
            in.systems.push_back(s);
            auto lanes = *reinterpret_cast<const uint8_t* const*>(object + at.lanes);
            const int laneCount = *reinterpret_cast<const int*>(object + at.laneCount);
            for (int j = 0; j < laneCount; ++j) {
                const uint32_t to = *reinterpret_cast<const uint32_t*>(lanes + size_t(j) * at.laneSize + at.laneTo);
                if (id < to) // every lane is stored both ways
                    in.lanes.push_back({id, to});
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The new position, if it is a galactic one (no origin object). No C++ objects, for __try.
bool ReadNewPosition(const uint8_t* coordinate, hyperlanechoice::Point* p) {
    __try {
        if (*reinterpret_cast<const int32_t*>(coordinate + 0x20) != -1)
            return false;
        *p = {*reinterpret_cast<const int64_t*>(coordinate + 8), *reinterpret_cast<const int64_t*>(coordinate + 0x10)};
        return InRange(*p);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Points the lane at `object`, its squared distance from the game's own function. The game takes
// only a distance above 0 and below its starting best, 0xFFFFFFFFFFFF.
bool SetLaneTarget(hyperlanechoice::Point p, hyperlanechoice::Point to, uint8_t* object, uint8_t** target,
                   int64_t* distance) {
    __try {
        const int64_t delta[2] = {p.x - to.x, p.y - to.y};
        int64_t squared = 0;
        const int64_t* result = reinterpret_cast<LengthSquaredFn>(g_spawnAt.lengthSquared)(delta, &squared);
        if (*result <= 0 || *result >= 0xFFFFFFFFFFFF)
            return false;
        *distance = *result;
        *target = object;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool g_laneFaulted = false; // a fault reading the galaxy: the lane check is off from the next spawn

// After FindFinalPosition: checks the lane it chose and, with spawn_lane_clearance, moves it.
void CheckLane(uint8_t* coordinate, uint8_t* possible, uint8_t** target, int64_t* distance, LaneOutcome* outcome) {
    const bool fix = g_laneClearance > 0;
    if (g_laneFaulted || (!fix && !outcome))
        return;
    uint8_t* gameTarget = *target;
    if (!gameTarget || gameTarget == *g_spawnAt.nullSystem)
        return; // hyperlane = no, or no position: nothing to connect
    LaneInput in;
    if (!ReadNewPosition(coordinate, &in.p))
        return;
    if (!CollectLaneInput(possible, gameTarget, in)) {
        g_laneFaulted = true;
        Log(LogLevel::Error, "spawn_system",
            "could not read the galaxy (a fault, or a position out of range); the hyperlane check is off");
        return;
    }
    if (in.game < 0)
        return;
    hyperlanechoice::Options options;
    options.clearance = fix ? g_laneClearance : kLaneCheckClearance;
    hyperlanechoice::ChoiceReport report;
    int chosen =
        hyperlanechoice::ChooseTargetFrom(in.game, in.p, in.candidates, in.systems, in.lanes, options, &report);
    if (!fix)
        chosen = in.game;
    LaneOutcome o;
    o.checked = true;
    o.gameClean = report.gameClean;
    o.crossed = report.crossedLanes;
    o.passesSystem = report.nearSystem.has_value();
    o.nearSystem = report.nearSystem.value_or(0);
    o.from = in.candidates[in.game].id;
    o.to = o.from;
    o.candidates = static_cast<int>(in.candidates.size());
    if (chosen >= 0 && chosen != in.game) {
        if (SetLaneTarget(in.p, in.candidates[chosen].position, in.candidateObjects[chosen], target, distance)) {
            o.moved = true;
            o.to = in.candidates[chosen].id;
        }
    }
    ++g_laneCounts.checked;
    g_laneCounts.clean += o.gameClean;
    g_laneCounts.moved += o.moved;
    g_laneCounts.kept += !o.gameClean && !o.moved;
    if (fix && !o.gameClean) {
        char why[96];
        if (o.crossed && o.passesSystem) {
            sprintf_s(why, "crossed %zu lanes and passed system %u", o.crossed, o.nearSystem);
        } else if (o.crossed) {
            sprintf_s(why, "crossed %zu lanes", o.crossed);
        } else {
            sprintf_s(why, "passed system %u", o.nearSystem);
        }
        if (o.moved) {
            Log(LogLevel::Info, "spawn_system", "the lane to system %u %s; it goes to system %u instead (%d possible)",
                o.from, why, o.to, o.candidates);
        } else {
            Log(LogLevel::Info, "spawn_system", "the lane to system %u %s; no possible system is clear of others (%d)",
                o.from, why, o.candidates);
        }
    }
    if (outcome)
        *outcome = o;
}

// ---------------------------------------------------------------------------
// The hooks

struct SpawnTimer {
    LONGLONG* slot;
    LONGLONG start;
    explicit SpawnTimer(LONGLONG* s) : slot(s), start(s ? Now() : 0) {}
    ~SpawnTimer() {
        if (slot)
            *slot += Now() - start;
    }
};

std::mutex g_spawnTestLock; // the test's records; spawns may run on other threads
void SpawnTestRecord(const SpawnRecord& r);
bool SpawnTestActive();

double Ms(LONGLONG t) {
    return 1e3 * static_cast<double>(t) / g_qpcFreq.QuadPart;
}

std::string LaneText(const LaneOutcome& o) {
    if (!o.checked)
        return "none";
    char buf[160];
    if (o.gameClean) {
        sprintf_s(buf, "%u clear", o.from);
        return buf;
    }
    sprintf_s(buf, "%u crossed=%zu", o.from, o.crossed);
    std::string text = buf;
    if (o.passesSystem)
        text += " near=" + std::to_string(o.nearSystem);
    if (o.moved) {
        text += " moved_to=" + std::to_string(o.to);
    } else if (g_laneClearance > 0) {
        text += " kept";
    }
    return text;
}

void LogSpawn(const SpawnRecord& r) {
    const SpawnTiming& t = r.t;
    Log(LogLevel::Info, "spawn_trace",
        "%s system=%u systems=%d->%d batch=%d total=%.1fms placement=%.1f spawn_system=%.1f (generate_map=%.1f x%d: "
        "database_arrays=%.1f pixel_table=%.1f; init_system=%.1f) distances=%.1f x%d other=%.1f lane=%s",
        FormatDate(r.date).c_str(), r.system, r.systemsBefore, r.systemsAfter, r.batch, Ms(t.total), Ms(t.placement),
        Ms(t.spawn), Ms(t.generate), t.generateCalls, Ms(t.arrays), Ms(t.pixel), Ms(t.init), Ms(t.distances),
        t.distanceCalls, Ms((std::max)(LONGLONG(0), t.total - t.placement - t.spawn)), LaneText(r.lane).c_str());
}

void __fastcall SpawnExecuteHook(uint8_t* effect, uint8_t* scope) {
    if (t_spawn) { // a spawn inside an initializer's effect counts in the outer one
        g_origSpawnExecute(effect, scope);
        return;
    }
    SpawnRecord r;
    r.date = SpawnDate();
    r.systemsBefore = SystemCount();
    r.batch = SpawnBatchOpen();
    struct Current {
        explicit Current(SpawnRecord* r) { t_spawn = r; }
        ~Current() { t_spawn = nullptr; }
    } current(&r);
    const LONGLONG t0 = Now();
    g_origSpawnExecute(effect, scope);
    r.t.total = Now() - t0;
    r.systemsAfter = SystemCount();
    if (g_spawnTrace)
        LogSpawn(r);
    SpawnTestRecord(r);
}

uint8_t* __fastcall FindPositionHook(uint8_t* util, uint8_t* out, uint8_t* coordinate, uint8_t* scope, uint8_t* nearby,
                                     uint8_t* possible, uint8_t** target, int64_t* distance, void* name) {
    SpawnRecord* r = t_spawn;
    SpawnTimer timer(r ? &r->t.placement : nullptr);
    uint8_t* result = g_origFindPosition(util, out, coordinate, scope, nearby, possible, target, distance, name);
    // Only spawn_system's lanes: move_system's possible list can hold the moving system itself, at
    // its old place, and a lane to itself is never added.
    if (!r)
        return result;
    // With the fix off the lane is only read for a trace or a test; a spawn inside an initializer's
    // effect leaves the outer spawn's report alone.
    const bool report = (g_spawnTrace || SpawnTestActive()) && !r->lane.checked;
    CheckLane(out, possible, target, distance, report ? &r->lane : nullptr);
    return result;
}

uint8_t* __fastcall SpawnSystemHook(uint8_t* effect, uint8_t* coordinate, uint8_t* scope, void* initializer,
                                    void* counter) {
    SpawnRecord* r = t_spawn;
    SpawnTimer timer(r ? &r->t.spawn : nullptr);
    uint8_t* system = g_origSpawnSystem(effect, coordinate, scope, initializer, counter);
    hyperlanechoice::System s;
    if (r && system && ReadSystem(system, &s))
        r->system = s.id;
    return system;
}

void __fastcall InitSystemHook(uint8_t* system, void* initializer, void* random, void* context, void* out,
                               void* counter) {
    SpawnTimer timer(t_spawn ? &t_spawn->t.init : nullptr);
    g_origInitSystem(system, initializer, random, context, out, counter);
}

// The timing of a map rebuild: the spawn's, or, outside a spawn, the outermost rebuild's, which is
// logged with spawn_trace when it took a noticeable time.
SpawnTiming* MapTiming() {
    return t_spawn ? &t_spawn->t : (g_spawnTrace ? &t_outside : nullptr);
}

struct OutsideRebuild {
    const char* what;
    bool outermost;
    LONGLONG start;
    explicit OutsideRebuild(const char* w) : what(w), outermost(!t_spawn && g_spawnTrace && t_mapDepth++ == 0) {
        if (outermost)
            t_outside = SpawnTiming{};
        start = outermost ? Now() : 0;
    }
    ~OutsideRebuild() {
        if (t_spawn || !g_spawnTrace)
            return;
        --t_mapDepth;
        if (!outermost)
            return;
        const LONGLONG t = Now() - start;
        if (Ms(t) >= 0.5) {
            Log(LogLevel::Info, "spawn_trace",
                "%s outside spawn_system: %.1fms systems=%d batch=%d (generate_map=%.1f x%d database_arrays=%.1f "
                "pixel_table=%.1f distances=%.1f x%d)",
                what, Ms(t), SystemCount(), SpawnBatchOpen(), Ms(t_outside.generate), t_outside.generateCalls,
                Ms(t_outside.arrays), Ms(t_outside.pixel), Ms(t_outside.distances), t_outside.distanceCalls);
        }
    }
};

void __fastcall GenerateMapHook(uint8_t* state) {
    OutsideRebuild outside("generate_map");
    SpawnTiming* t = MapTiming();
    if (t)
        ++t->generateCalls;
    SpawnTimer timer(t ? &t->generate : nullptr);
    g_origGenerateMap(state);
}

void __fastcall DatabaseArraysHook(uint8_t* state) {
    // Called for many other reasons; counted only inside a map rebuild or a spawn.
    SpawnTiming* t = t_spawn ? &t_spawn->t : (t_mapDepth > 0 ? &t_outside : nullptr);
    SpawnTimer timer(t ? &t->arrays : nullptr);
    g_origDatabaseArrays(state);
}

void __fastcall PixelTableHook(void* systems) {
    SpawnTiming* t = MapTiming();
    SpawnTimer timer(t ? &t->pixel : nullptr);
    g_origPixelTable(systems);
}

void __fastcall PixelTableWithSizeHook(void* systems, int gridSize) {
    SpawnTiming* t = MapTiming();
    SpawnTimer timer(t ? &t->pixel : nullptr);
    g_origPixelTableWithSize(systems, gridSize);
}

void __fastcall DistancesHook(void* cache, void* systems) {
    OutsideRebuild outside("distances");
    SpawnTiming* t = MapTiming();
    if (t)
        ++t->distanceCalls;
    SpawnTimer timer(t ? &t->distances : nullptr);
    g_origDistances(cache, systems);
}

// ---------------------------------------------------------------------------
// sef_spawn: spawns systems near the player's capital and measures them
//
//   sef_spawn test [count] [initializer]   count systems (default 5, at most 50) three ways: one at a
//                                          time with a hyperlane, one at a time with hyperlane = no, and
//                                          all in one set_spawn_system_batch; one effect per frame
//   sef_spawn show                         the last results
//   sef_spawn stop                         ends a test early
// The systems stay in the game: run it on a copy of a save.

enum SpawnMode { kSpawnLane, kSpawnNoLane, kSpawnBatch, kSpawnModes };
const char* const kSpawnModeNames[kSpawnModes] = {"one at a time", "one at a time, hyperlane = no", "in one batch"};

struct SpawnTest {
    bool active = false;
    int count = 0;
    std::string initializer;
    int mode = 0, done = 0, failures = 0;
    int refused[kSpawnModes] = {}; // effects the game refused (see error.log)
    uint8_t* state = nullptr;      // the game the test runs in
    bool running = false;          // an effect of the test is running: its spawns are recorded
    std::vector<SpawnRecord> records[kSpawnModes];
    LONGLONG effectTime[kSpawnModes] = {}, longestEffect[kSpawnModes] = {};
    int effects[kSpawnModes] = {};
    int systemsAtStart = 0;
    int32_t date = 0;
    LaneCounts lanesAtStart;
};
SpawnTest g_spawnTest;
std::string g_spawnReport;
bool g_spawnPrintPending = false;

bool SpawnTestActive() {
    std::lock_guard<std::mutex> lock(g_spawnTestLock);
    return g_spawnTest.active;
}

void SpawnTestRecord(const SpawnRecord& r) {
    std::lock_guard<std::mutex> lock(g_spawnTestLock);
    if (g_spawnTest.active && g_spawnTest.running && g_spawnTest.mode < kSpawnModes)
        g_spawnTest.records[g_spawnTest.mode].push_back(r);
}

std::string SpawnEffectText(int mode, int count, const std::string& initializer) {
    std::string one = "spawn_system = { min_distance >= 20 max_distance <= 60 initializer = " + initializer +
                      (mode == kSpawnNoLane ? " hyperlane = no" : "") + " } ";
    std::string body;
    for (int i = 0; i < (mode == kSpawnBatch ? count : 1); ++i)
        body += one;
    std::string text = "capital_scope = { solar_system = { " + body + "} }";
    if (mode == kSpawnBatch)
        text = "set_spawn_system_batch = begin " + text + " set_spawn_system_batch = end";
    return text;
}

// Runs effect text with the console's effect command. A fault is not caught: it can happen half-way
// through changing the galaxy (an open batch, a half-made system), which the game must not go on with.
void RunSpawnEffect(const char* text, game::ConsoleResult* result) {
    game::String line = game::Borrow(text);
    uint8_t args[0x18]{};
    game::String* items = &line;
    memcpy(args + game::kArrayDataOffset, &items, sizeof(items));
    *reinterpret_cast<int*>(args + game::kArrayCountOffset) = 1;
    reinterpret_cast<game::EffectCommandFn>(g_spawnEffectCommand)(result, args);
}

void AddSpawnSummary(std::string& out, int mode) {
    const auto& t = g_spawnTest;
    std::vector<SpawnRecord> rs; // the spawns that made a system
    for (const auto& r : t.records[mode]) {
        if (r.system)
            rs.push_back(r);
    }
    const size_t missed = t.records[mode].size() - rs.size();
    if (rs.empty()) {
        AddLine(out,
                "%s: no system was spawned (%d effects, %d refused, %zu spawn_system without a system); see "
                "error.log",
                kSpawnModeNames[mode], t.effects[mode], t.refused[mode], missed);
        return;
    }
    if (missed || t.refused[mode]) {
        AddLine(out, "%s: %zu spawn_system made no system, %d effects were refused; see error.log",
                kSpawnModeNames[mode], missed, t.refused[mode]);
    }
    SpawnTiming sum;
    LONGLONG longest = 0;
    for (const auto& r : rs) {
        sum.total += r.t.total;
        sum.placement += r.t.placement;
        sum.spawn += r.t.spawn;
        sum.generate += r.t.generate;
        sum.arrays += r.t.arrays;
        sum.pixel += r.t.pixel;
        sum.init += r.t.init;
        sum.distances += r.t.distances;
        sum.distanceCalls += r.t.distanceCalls;
        sum.generateCalls += r.t.generateCalls;
        longest = (std::max)(longest, r.t.total);
    }
    const double n = static_cast<double>(rs.size());
    AddLine(out, "%s: %zu systems, %.1f ms each (longest %.1f ms); the effects took %.1f ms in all",
            kSpawnModeNames[mode], rs.size(), Ms(sum.total) / n, Ms(longest), Ms(t.effectTime[mode]));
    AddLine(
        out,
        "  per system: placement %.1f, spawn_system %.1f (generate_map %.1f: database arrays %.1f, pixel table %.1f; "
        "init_system %.1f), distance rebuilds %.1f ms in %.1f calls",
        Ms(sum.placement) / n, Ms(sum.spawn) / n, Ms(sum.generate) / n, Ms(sum.arrays) / n, Ms(sum.pixel) / n,
        Ms(sum.init) / n, Ms(sum.distances) / n, sum.distanceCalls / n);
    if (mode == kSpawnBatch) {
        const LONGLONG outside = t.effectTime[mode] - sum.total;
        AddLine(out, "  the batch's end (one map rebuild for all): %.1f ms", Ms((std::max)(LONGLONG(0), outside)));
    }
}

void FinishSpawnTest(const char* why) {
    auto& t = g_spawnTest;
    {
        std::lock_guard<std::mutex> lock(g_spawnTestLock);
        t.active = false;
    }
    std::string out;
    AddLine(out, "sef_spawn: %d systems each way with %s near the capital, %s, %d systems before%s%s", t.count,
            t.initializer.c_str(), FormatDate(t.date).c_str(), t.systemsAtStart, why ? "; " : "", why ? why : "");
    for (int mode = 0; mode < kSpawnModes; ++mode)
        AddSpawnSummary(out, mode);
    const LaneCounts& a = t.lanesAtStart;
    const LaneCounts b = g_laneCounts.Load();
    if (g_laneClearance > 0) {
        AddLine(out,
                "lanes (spawn_lane_clearance=%lld): %llu checked, %llu clear as the game chose, %llu moved, "
                "%llu kept for want of a clear system",
                g_laneClearance / 100000, b.checked - a.checked, b.clean - a.clean, b.moved - a.moved, b.kept - a.kept);
    } else {
        AddLine(out,
                "lanes (the game's own; spawn_lane_clearance=0): %llu checked, %llu cross another lane or pass "
                "within 3 units of a system",
                b.checked - a.checked, (b.checked - a.checked) - (b.clean - a.clean));
    }
    AddLine(out, "now %d systems; the spawned systems stay in this game", SystemCount());
    g_spawnReport = out;
    for (size_t start = 0; start < out.size();) {
        size_t end = out.find('\n', start);
        if (end == std::string::npos)
            end = out.size();
        Log(LogLevel::Stats, "sef_spawn", "%.*s", static_cast<int>(end - start), out.c_str() + start);
        start = end + 1;
    }
    g_spawnPrintPending = true;
}

// One step per normal frame: one effect.
void SpawnTestFrame() {
    if (g_spawnPrintPending) {
        g_spawnPrintPending = false;
        RunOwnCommand("sef_spawn show");
    }
    auto& t = g_spawnTest;
    if (!SpawnTestActive())
        return;
    if (*g_bench.gameState != t.state) {
        FinishSpawnTest("the game ended or another was loaded");
        return;
    }
    if (SpawnBatchOpen()) {
        FinishSpawnTest("a set_spawn_system_batch of another script is open");
        return;
    }
    const int runs = t.mode == kSpawnBatch ? 1 : t.count;
    if (t.done >= runs) {
        t.done = 0;
        if (++t.mode >= kSpawnModes) {
            FinishSpawnTest(nullptr);
            return;
        }
    }
    const std::string text = SpawnEffectText(t.mode, t.count, t.initializer);
    const size_t before = t.records[t.mode].size();
    game::ConsoleResult result{};
    {
        std::lock_guard<std::mutex> lock(g_spawnTestLock);
        t.running = true;
    }
    const LONGLONG t0 = Now();
    RunSpawnEffect(text.c_str(), &result);
    const LONGLONG took = Now() - t0;
    {
        std::lock_guard<std::mutex> lock(g_spawnTestLock);
        t.running = false;
    }
    const bool ok = result.ok;
    FreeGameStringGuarded(&result.text);
    t.refused[t.mode] += !ok;
    ++t.done;
    ++t.effects[t.mode];
    t.effectTime[t.mode] += took;
    t.longestEffect[t.mode] = (std::max)(t.longestEffect[t.mode], took);
    bool made = false;
    for (size_t i = before; i < t.records[t.mode].size(); ++i)
        made = made || t.records[t.mode][i].system != 0;
    if (!made && ++t.failures >= 3) {
        FinishSpawnTest("three effects spawned nothing: is there a capital, and does the initializer exist?");
        return;
    }
}

// The reply to `sef_spawn <arg>`; false makes the console draw it in red.
bool SpawnCommand(const std::string& arg, std::string& reply) {
    if (!g_spawnHooked) {
        reply = "sef_spawn: spawn_system was not found in this stellaris.exe (see stellaris-engine-fixes.log)";
        return false;
    }
    if (_stricmp(arg.c_str(), "show") == 0) {
        reply = g_spawnReport.empty() ? "sef_spawn: no results yet" : g_spawnReport;
        return !g_spawnReport.empty();
    }
    if (_stricmp(arg.c_str(), "stop") == 0) {
        if (!SpawnTestActive()) {
            reply = "sef_spawn: no test is running";
            return false;
        }
        FinishSpawnTest("stopped");
        g_spawnPrintPending = false;
        reply = g_spawnReport;
        return true;
    }
    if (_strnicmp(arg.c_str(), "test", 4) != 0 || (arg.size() > 4 && arg[4] != ' ')) {
        reply = "usage: sef_spawn test [count, 1 to 50, default 5] [initializer, default basic_init_01] | "
                "sef_spawn show | sef_spawn stop. The test spawns 3 x count systems near your capital, which stay "
                "in the game: use a copy of a save.";
        return arg.empty();
    }
    if (SpawnTestActive()) {
        reply = "sef_spawn: a test is running (sef_spawn stop ends it)";
        return false;
    }
    if (!g_spawnEffectCommand) {
        reply = "sef_spawn: the console's effect command was not found";
        return false;
    }
    if (!*g_bench.gameState) {
        reply = "sef_spawn: no game is running";
        return false;
    }
    std::vector<std::string> words;
    for (size_t at = 4; at < arg.size();) {
        if (arg[at] == ' ') {
            ++at;
            continue;
        }
        size_t end = arg.find(' ', at);
        if (end == std::string::npos)
            end = arg.size();
        words.push_back(arg.substr(at, end - at));
        at = end;
    }
    if (words.size() > 2) {
        reply = "sef_spawn test: at most two arguments, the count and the initializer";
        return false;
    }
    int count = 5;
    std::string initializer = "basic_init_01";
    if (words.size() >= 1) {
        char* end = nullptr;
        long n = strtol(words[0].c_str(), &end, 10);
        if (*end != '\0' || n < 1 || n > 50) {
            reply = "sef_spawn test: count must be 1 to 50";
            return false;
        }
        count = static_cast<int>(n);
    }
    if (words.size() >= 2) {
        if (words[1].size() > 100) {
            reply = "sef_spawn test: the initializer name is too long";
            return false;
        }
        for (char c : words[1]) {
            if (!isalnum(static_cast<unsigned char>(c)) && c != '_') {
                reply = "sef_spawn test: an initializer name has letters, digits and _ only";
                return false;
            }
        }
        initializer = words[1];
    }
    if (SpawnBatchOpen()) {
        reply = "sef_spawn: a set_spawn_system_batch of another script is open";
        return false;
    }
    auto& t = g_spawnTest;
    {
        std::lock_guard<std::mutex> lock(g_spawnTestLock);
        t = SpawnTest{};
        t.active = true;
    }
    t.count = count;
    t.initializer = initializer;
    t.state = *g_bench.gameState;
    t.systemsAtStart = SystemCount();
    t.date = SpawnDate();
    t.lanesAtStart = g_laneCounts.Load();
    Log(LogLevel::Info, "sef_spawn", "test started: %d systems each way, initializer %s, %d systems", count,
        initializer.c_str(), t.systemsAtStart);
    char buf[200];
    sprintf_s(buf, "sef_spawn: spawning %d systems three ways, one effect per frame; the results are printed here",
              count);
    reply = buf;
    return true;
}

bool SpawnCommandCb(const char* arg, hubs::ConsoleReply reply, void*) {
    std::string out;
    const bool ok = SpawnCommand(arg ? arg : "", out);
    if (reply.set)
        reply.set(reply.ctx, out.data(), out.size());
    return ok;
}

void SpawnTestFrameCb(uint8_t*, void*) {
    SpawnTestFrame();
}

// ---------------------------------------------------------------------------
// Installation

void InstallSpawnSystem(HMODULE self, const locate::Image& img) {
    const int clearance = IniInt(self, "galaxy", "spawn_lane_clearance", 0);
    g_spawnTrace = IniOn(self, "diagnostics", "spawn_trace", false);
    std::string error;
    if (!spawnsystem::Locate(img, g_spawnAt, error)) {
        Log(LogLevel::Error, "spawn_system", "%s; spawn_lane_clearance, spawn_trace and sef_spawn are off",
            error.c_str());
        return;
    }
    const uint32_t gid = g_hooks.BeginGroup("spawn_system");
    const bool ok =
        RegisterJumpHook("spawn_system", g_spawnAt.execute, spawnsystem::kExecuteStolen,
                         reinterpret_cast<void*>(&SpawnExecuteHook), reinterpret_cast<void**>(&g_origSpawnExecute),
                         hooks::Role::Around, hooks::kFlagNone, 0, gid) &&
        RegisterJumpHook("spawn_system", g_spawnAt.findPosition, spawnsystem::kFindPositionStolen,
                         reinterpret_cast<void*>(&FindPositionHook), reinterpret_cast<void**>(&g_origFindPosition),
                         hooks::Role::Around, hooks::kFlagNone, 0, gid) &&
        RegisterJumpHook("spawn_system", g_spawnAt.spawn, spawnsystem::kSpawnStolen,
                         reinterpret_cast<void*>(&SpawnSystemHook), reinterpret_cast<void**>(&g_origSpawnSystem),
                         hooks::Role::Around, hooks::kFlagNone, 0, gid) &&
        RegisterJumpHook("spawn_system", g_spawnAt.initSystem, spawnsystem::kInitSystemStolen,
                         reinterpret_cast<void*>(&InitSystemHook), reinterpret_cast<void**>(&g_origInitSystem),
                         hooks::Role::Around, hooks::kFlagNone, 0, gid) &&
        RegisterJumpHook("spawn_system", g_spawnAt.generateMap, spawnsystem::kGenerateMapStolen,
                         reinterpret_cast<void*>(&GenerateMapHook), reinterpret_cast<void**>(&g_origGenerateMap),
                         hooks::Role::Around, hooks::kFlagNone, 0, gid) &&
        RegisterJumpHook("spawn_system", g_spawnAt.databaseArrays, spawnsystem::kDatabaseArraysStolen,
                         reinterpret_cast<void*>(&DatabaseArraysHook),
                         reinterpret_cast<void**>(&g_origDatabaseArrays), hooks::Role::Around, hooks::kFlagNone, 0,
                         gid) &&
        RegisterJumpHook(
            "spawn_system", g_spawnAt.pixelTable,
            g_spawnAt.pixelTableHasSize ? spawnsystem::kPixelTableStolen460 : spawnsystem::kPixelTableStolen,
            g_spawnAt.pixelTableHasSize ? reinterpret_cast<void*>(&PixelTableWithSizeHook)
                                        : reinterpret_cast<void*>(&PixelTableHook),
            g_spawnAt.pixelTableHasSize ? reinterpret_cast<void**>(&g_origPixelTableWithSize)
                                        : reinterpret_cast<void**>(&g_origPixelTable),
            hooks::Role::Around, hooks::kFlagNone, 0, gid) &&
        RegisterJumpHook("spawn_system", g_spawnAt.distances, spawnsystem::kDistancesStolen,
                         reinterpret_cast<void*>(&DistancesHook), reinterpret_cast<void**>(&g_origDistances),
                         hooks::Role::Probe, hooks::kFlagNone, 0, gid);
    if (!ok) {
        g_hooks.AbortGroup(gid);
        Log(LogLevel::Error, "spawn_system",
            "failed to hook spawn_system; spawn_lane_clearance, spawn_trace and "
            "sef_spawn are off");
        return;
    }
    g_spawnHooked = true;
    g_hubs.RegisterConsoleCommand("sef_spawn", "spawn_system", &SpawnCommandCb, nullptr, false);
    g_hubs.SubscribeFrame("spawn_system", &SpawnTestFrameCb);
    g_laneClearance = clearance > 0 ? static_cast<int64_t>((std::min)(clearance, 1000)) * 100000 : 0;
    uint8_t* readExecute = nullptr;
    if (!g_bench.gameState ||
        !locate::LocateEffectCommand(img, g_bench.gameState, &g_spawnEffectCommand, &readExecute, error)) {
        g_spawnEffectCommand = nullptr;
        Log(LogLevel::Warn, "spawn_system", "the console's effect command was not found; sef_spawn test is off");
    }
    Log(LogLevel::Info, "spawn_system",
        "hooked ExecuteActual +%llX, FindFinalPosition +%llX, BuildHyperlaneDistances +%llX; spawned systems' lanes: %s; "
        "spawn_trace %s; console command sef_spawn",
        Rva(g_spawnAt.execute), Rva(g_spawnAt.findPosition), Rva(g_spawnAt.distances),
        g_laneClearance ? ("clear of lanes and of systems within " + std::to_string(g_laneClearance / 100000) +
                           " units (spawn_lane_clearance)")
                              .c_str()
                        : "the game's own (spawn_lane_clearance=0)",
        g_spawnTrace ? "on" : "off");
}
