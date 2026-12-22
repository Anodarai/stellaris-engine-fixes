// Part of aifixes_runtime.inl: the fixes to what the AI builds and where its ships go (re/ai.md
// sections 2.1, 2.5, 2.15-2.18, 2.20, 2.27). The build plan, items the weekly walk can't order, the
// survey blacklist, unassigned military fleets, idle colony and construction ships, the expansion
// lists and the housing need of colonies with idle pops.

// ---- 2.1 The build plan --------------------------------------------------------------------
//
// The walk (BuildAndUpgradeDistrictsAndBuildings, weekly) orders items from the top of the plan
// until one can't be placed, then the game deletes the whole plan; it is made again only on the
// AI's month. With the fix:
// - before the walk, items whose colony is unusable or already builds a district or building go to
//   the end of the plan, in their order. The walk would stop at them; now it gets past them and
//   stops at them only at the end. They stay for later weeks.
// - after the walk, the items it ordered (moved out, so null) are dropped and the rest is kept,
//   instead of deleting it. The monthly CreateBuildPlan clears the plan before making a new one.
// The plan's weights are a month old at most, and every item is checked again before it is ordered.
// With the plan's debug log on, its explanation lines are numbered by the old order.

struct PlanItem {
    uint8_t* buildable;
    int64_t weight;
};
using PlanWalkFn = void(__fastcall*)(uint8_t* minister);
using PlanClearFn = void(__fastcall*)(uint8_t* array);
using PlanCheckFn = bool(__fastcall*)(void* context, PlanItem* item);
using ResolveColonyFn = uint8_t*(__fastcall*)(uint8_t* buildable);
using ColonyCheckFn = bool(__fastcall*)(uint8_t* sub);
using HasQueuedFn = bool(__fastcall*)(uint8_t* colony);

PlanWalkFn g_origPlanWalk = nullptr;
std::atomic<bool> g_planFailed{false}; // a fault: back to the game's behaviour from the next call
devstats::Counter g_planWalks{0}, g_planDeferred{0}, g_planOrdered{0}, g_planKept{0};
bool g_planKeep = false, g_planMulti = false;
std::atomic<bool> g_planResolveFailed{false};
devstats::Counter g_planExtra{0}, g_planDuplicates{0};

planorders::Pass& WeeklyOrders() {
    thread_local planorders::Pass pass;
    return pass;
}

uint8_t* CheckedPlanColony(PlanItem* item) {
    __try {
        return reinterpret_cast<ResolveColonyFn>(g_ai.resolveColony)(item->buildable);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// A passed check is followed by moving the item out of the plan and trying to post it.
// An unaffordable item never takes the colony's turn. Treat a duplicate like a busy colony.
bool __fastcall PlanCheckHook(void* context, PlanItem* item) {
    if (!reinterpret_cast<PlanCheckFn>(g_ai.planCheck)(context, item))
        return false;
    if (!g_planMulti)
        return true;
    auto& pass = WeeklyOrders();
    if (!g_planResolveFailed) {
        if (uint8_t* colony = CheckedPlanColony(item)) {
            if (pass.Admit(colony))
                return true;
            g_planDuplicates.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        if (!g_planResolveFailed.exchange(true))
            Log(LogLevel::Error, "ai_build_plan_multi", "cannot resolve a checked colony; limiting each walk to one order");
    }
    return !pass.Size() && pass.Admit(item);
}

bool PlanItemBlocked(uint8_t* buildable) {
    if (buildable == *g_ai.nullBuildable)
        return true;
    uint8_t* colony = reinterpret_cast<ResolveColonyFn>(g_ai.resolveColony)(buildable);
    if (!colony)
        return true;
    uint8_t* sub = colony + g_ai.colonyCheckObject;
    auto check = *reinterpret_cast<ColonyCheckFn*>(*reinterpret_cast<uint8_t**>(sub) + g_ai.colonyCheckSlot);
    if (!check(sub))
        return true;
    return reinterpret_cast<HasQueuedFn>(g_ai.hasQueued)(colony);
}

// Moves the blocked items to the end, keeping the order of both groups. `spill` holds `count`.
// Returns how many moved, or -1 on a fault.
int DeferBlockedItems(PlanItem* items, int count, PlanItem* spill) {
    __try {
        int kept = 0, spilled = 0;
        for (int i = 0; i < count; ++i) {
            PlanItem item = items[i];
            if (item.buildable && PlanItemBlocked(item.buildable)) {
                spill[spilled++] = item;
            } else {
                items[kept++] = item;
            }
        }
        memcpy(items + kept, spill, sizeof(PlanItem) * spilled);
        return spilled;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// The minister's plan and its size, or false on a fault.
bool ReadPlan(uint8_t* minister, uint8_t** array, int* count) {
    __try {
        *array = nullptr;
        *count = 0;
        uint8_t* strategy = *reinterpret_cast<uint8_t**>(minister + g_ai.ministerStrategy);
        if (strategy) {
            *array = strategy + g_ai.planArray;
            *count = *reinterpret_cast<int32_t*>(*array + g_ai.arrayCount);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall PlanWalkHook(uint8_t* minister) {
    thread_local std::vector<PlanItem> spill;
    uint8_t* array = nullptr;
    int count = 0;
    if (!g_planFailed && !ReadPlan(minister, &array, &count)) {
        g_planFailed = true;
        Log(LogLevel::Error, "ai_build_plan", "fault while reading a plan; the game's behaviour from now on");
    }
    if (!g_planFailed && array && count > 0) {
        if (spill.size() < static_cast<size_t>(count))
            spill.resize(count);
        auto items = *reinterpret_cast<PlanItem**>(array + g_ai.arrayData);
        int moved = DeferBlockedItems(items, count, spill.data());
        if (moved < 0) {
            g_planFailed = true;
            Log(LogLevel::Error, "ai_build_plan", "fault while sorting a plan; the game's behaviour from now on");
        } else {
            g_planWalks.fetch_add(1, std::memory_order_relaxed);
            g_planDeferred.fetch_add(moved, std::memory_order_relaxed);
        }
    }
    g_origPlanWalk(minister);
}

// Replaces the walk's Clear: drops what the walk ordered, keeps the rest.
bool KeepUnorderedItems(uint8_t* array) {
    __try {
        auto items = *reinterpret_cast<PlanItem**>(array + g_ai.arrayData);
        auto count = reinterpret_cast<int32_t*>(array + g_ai.arrayCount);
        uint8_t* null = *g_ai.nullBuildable;
        int kept = 0;
        for (int i = 0; i < *count; ++i) {
            if (items[i].buildable && items[i].buildable != null)
                items[kept++] = items[i];
        }
        g_planOrdered.fetch_add(*count - kept, std::memory_order_relaxed);
        g_planKept.fetch_add(kept, std::memory_order_relaxed);
        *count = kept;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall PlanClearHook(uint8_t* array) {
    if (g_planMulti) {
        auto& pass = WeeklyOrders();
        if (pass.Size() > 1)
            g_planExtra.fetch_add(pass.Size() - 1, std::memory_order_relaxed);
        pass.Clear();
    }
    if (g_planKeep) {
        if (!g_planFailed && KeepUnorderedItems(array))
            return;
        g_planFailed = true;
    }
    reinterpret_cast<PlanClearFn>(g_ai.planClear)(array);
}

// Both features need the end of the walk. Install the guard before removing the early exit.
bool RedirectPlanCall(uint8_t* call, void* target) {
    Code jump;
    jump.JumpTo(target);
    uint8_t* stub = PlaceStub(jump, call);
    int32_t rel;
    return stub && Rel32(call + 5, stub, &rel) && WriteCode(call + 1, &rel, 4);
}

void InstallBuildPlanFix(bool keep, bool multi) {
    if (!RedirectPlanCall(g_ai.planClearCall, reinterpret_cast<void*>(&PlanClearHook))) {
        Log(LogLevel::Error, "ai_build_plan", "no memory near the game's code; off");
        return;
    }
    if (multi) {
        // Take the district's fallthrough, including the inline command destructor. Going
        // directly to planContinue would leak the buildable if posting failed.
        const uint8_t fallthrough[] = {0x90, 0x90};
        g_planMulti = RedirectPlanCall(g_ai.planCheckCall, reinterpret_cast<void*>(&PlanCheckHook)) &&
                      WriteCode(g_ai.planMultiBuildJump, fallthrough, sizeof(fallthrough));
        if (g_planMulti)
            Log(LogLevel::Info, "ai_build_plan_multi", "on; at most one planet order per colony per weekly walk");
        else
            Log(LogLevel::Error, "ai_build_plan_multi", "could not install the check and continue past orders; off");
    }
    g_planKeep = keep;
    if (!keep)
        return;
    uint8_t* tramp =
        InstallJumpHook(g_ai.planWalk, locate::kPlanWalkStolenBytes, reinterpret_cast<void*>(&PlanWalkHook));
    if (!tramp) {
        Log(LogLevel::Warn, "ai_build_plan", "failed to hook the walk; only the unordered items are kept");
        return;
    }
    g_origPlanWalk = reinterpret_cast<PlanWalkFn>(tramp);
    Log(LogLevel::Info, "ai_build_plan", "on; the plan lasts until the AI's next month, blocked items wait at its end");
}

// ---- 2.16 Items the walk can't order ---------------------------------------------------------
//
// The walk checks each item (colony usable, nothing queued, affordable, ...) and stops at the
// first that fails; whatever is below it waits, for as long as the heaviest item can't be paid.
// The fix points the failed check's jump at the loop's continue, so the walk goes on to the next
// item. A failed item stays in the plan (build_plan_keep keeps it for the next week).

bool InstallPlanSkipFix() {
    uint8_t* jump = g_ai.planStopJump;
    int32_t rel;
    if (jump[0] != 0x0F || jump[1] != 0x84 || !Rel32(jump + 6, g_ai.planContinue, &rel) ||
        !WriteCode(jump + 2, &rel, 4)) {
        Log(LogLevel::Error, "ai_build_plan_skip", "failed to patch; off");
        return false;
    }
    Log(LogLevel::Info, "ai_build_plan_skip", "on; the weekly walk passes over items it can't order");
    return true;
}

// ---- 2.15 The survey blacklist ---------------------------------------------------------------
//
// A system a science ship can't survey (hostile fleet seen, no clear path, ...) goes on a list
// that MonthlyUpdate empties only in the month country id % 12. The fix drops that test, so the
// list is emptied every AI month and each listed system is tested again once a month.

void InstallSurveyBlacklistFix() {
    const uint8_t nop2[2] = {0x66, 0x90};
    uint8_t* jump = g_ai.blacklistJump;
    if (jump[0] != 0x75 || jump[1] != 0x04 || !WriteCode(jump, nop2, sizeof(nop2))) {
        Log(LogLevel::Error, "ai_survey_blacklist", "failed to patch; off");
        return;
    }
    Log(LogLevel::Info, "ai_survey_blacklist", "on; emptied every AI month instead of once a year");
}

// ---- 2.20 The weekly walk over unassigned military fleets ------------------------------------
//
// HandleNonAssignedMilitaryFleets walks all the country's fleets, civilian ones too. It leaves the
// walk at the first fleet with no ships or no valid system: a science ship in an astral rift, a
// fleet gone missing after an emergency FTL jump, a leftover empty fleet. The fleets after it are
// not sent for repairs, merged with an adjacent fleet or added to a fleet group that week. The
// fix points both exits at the loop's continue, so such a fleet is passed over.

void InstallFleetWalkFix() {
    int32_t rel[2];
    for (int i = 0; i < 2; ++i) {
        uint8_t* jump = g_ai.fleetWalkExits[i];
        if (jump[0] != 0x0F || jump[1] != 0x84 || !Rel32(jump + 6, g_ai.fleetWalkContinue, &rel[i])) {
            Log(LogLevel::Error, "ai_unassigned_fleets", "unexpected code; off");
            return;
        }
    }
    int32_t old0;
    memcpy(&old0, g_ai.fleetWalkExits[0] + 2, 4);
    if (!WriteCode(g_ai.fleetWalkExits[0] + 2, &rel[0], 4)) {
        Log(LogLevel::Error, "ai_unassigned_fleets", "failed to patch; off");
        return;
    }
    if (!WriteCode(g_ai.fleetWalkExits[1] + 2, &rel[1], 4)) {
        WriteCode(g_ai.fleetWalkExits[0] + 2, &old0, 4);
        Log(LogLevel::Error, "ai_unassigned_fleets", "failed to patch; off");
        return;
    }
    Log(LogLevel::Info, "ai_unassigned_fleets",
        "on; the weekly pass over unassigned fleets goes past fleets with no ships or no system");
}

// ---- 2.17, 2.18 Ships without work -----------------------------------------------------------
//
// How long a fleet has been seen without work, by fleet id. AI updates run on worker threads.

struct IdleSpan {
    int64_t first, last; // days
};
struct IdleTracker {
    std::mutex lock;
    std::unordered_map<uint32_t, IdleSpan> spans;
    // Notes the fleet as idle today and returns the days it has been. A fleet not seen for more
    // than `gap` days (it had work, or its id belongs to a new fleet), or seen in the future (a
    // load), starts again.
    int64_t Seen(uint32_t id, int64_t day, int64_t gap) {
        std::lock_guard<std::mutex> guard(lock);
        if (spans.size() > 4096) {
            for (auto it = spans.begin(); it != spans.end();) {
                if (day < it->second.last || day - it->second.last > gap) {
                    it = spans.erase(it);
                } else {
                    ++it;
                }
            }
        }
        auto [it, added] = spans.try_emplace(id, IdleSpan{day, day});
        IdleSpan& span = it->second;
        if (day < span.last || day - span.last > gap)
            span.first = day;
        span.last = day;
        return day - span.first;
    }
    void Forget(uint32_t id) {
        std::lock_guard<std::mutex> guard(lock);
        spans.erase(id);
    }
};

// The fleet's id and today's day number; false on a fault or before a game is loaded.
bool ReadFleetAndDay(uint8_t* fleet, uint32_t* id, int64_t* day) {
    __try {
        uint8_t* state = g_bench.gameState ? *g_bench.gameState : nullptr;
        if (!state || !fleet)
            return false;
        *day = *reinterpret_cast<int32_t*>(state + g_bench.stateDate) / 24;
        *id = *reinterpret_cast<uint32_t*>(fleet + g_fleet.fleetIdOffset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// 2.17 BuildColonizer builds a colony ship only when no colony ship is idle. A ship that can't
// reach any target stays idle for good and stops every later one, also one from a shipyard that
// could reach a target. With the fix an idle colony fleet counts as idle only for its first N
// days. The game's other limit stays: ships plus queued ships below the number of targets.

IdleTracker g_colonizerIdle;
int g_colonizerIdleDays = 0;
constexpr int64_t kColonizerGap = 45; // days between sightings that end an idle spell
devstats::Counter g_colonizerSeen{0}, g_colonizerPassed{0};

// The ships the idle count gets for this fleet: the game's number, or 0 once idle for long.
uint32_t __fastcall ColonizerIdleShips(uint8_t* fleet) {
    uint32_t ships = *reinterpret_cast<uint32_t*>(fleet + g_ai.colonizerShipCount);
    uint32_t id;
    int64_t day;
    if (!ReadFleetAndDay(fleet, &id, &day))
        return ships;
    g_colonizerSeen.fetch_add(1, std::memory_order_relaxed);
    if (g_colonizerIdle.Seen(id, day, kColonizerGap) < g_colonizerIdleDays)
        return ships;
    g_colonizerPassed.fetch_add(1, std::memory_order_relaxed);
    return 0;
}

void InstallColonizerFix(int days) {
    if (!g_bench.gameState || !g_fleet.fleetIdOffset) {
        Log(LogLevel::Error, "ai_colony_ships", "the game date or the fleet id wasn't found; off");
        return;
    }
    uint8_t* at = g_ai.colonizerIdle;
    Code c;
    c.Put({0x51, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53});                          // push rcx, r9, r10, r11
    c.Put({0x48, 0x89, 0xF9});                                                  // mov rcx,rdi
    c.Put({0x48, 0x83, 0xEC, 0x20});                                            // sub rsp,20h
    c.Put({0x48, 0xB8}).Put64(reinterpret_cast<uint64_t>(&ColonizerIdleShips)); // mov rax,fn
    c.Put({0xFF, 0xD0});                                                        // call rax
    c.Put({0x48, 0x83, 0xC4, 0x20});                                            // add rsp,20h
    c.Put({0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x59});                          // pop r11, r10, r9, rcx
    c.Put({0xE9}).Put32(0); // jmp back to the game's add r15d,eax, which another path jumps to
    uint8_t* stub = AllocNear(at, c.n);
    uint8_t patch[locate::kColonizerIdleBytes] = {0xE9, 0, 0, 0, 0, 0x90}; // replaces mov eax,[rdi+ships]
    int32_t back, to;
    if (!stub || !Rel32(stub + c.n, at + sizeof(patch), &back) || !Rel32(at + 5, stub, &to)) {
        Log(LogLevel::Error, "ai_colony_ships", "no memory near the game's code; off");
        return;
    }
    memcpy(c.bytes + c.n - 4, &back, 4);
    memcpy(stub, c.bytes, c.n);
    FlushInstructionCache(GetCurrentProcess(), stub, c.n);
    memcpy(patch + 1, &to, 4);
    g_colonizerIdleDays = days;
    if (!WriteCode(at, patch, sizeof(patch))) {
        Log(LogLevel::Error, "ai_colony_ships", "failed to patch; off");
        return;
    }
    Log(LogLevel::Info, "ai_colony_ships", "on; a colony ship idle for %d days no longer stops another being built",
        days);
}

// 2.18 An idle construction ship asks BuildStation for work: a special project's station, a mining
// or research station, an outpost. Both searches take CONSTRUCTION_SHIP_DISTANCE_PENALTY per jump
// from the ship off a target's score, so far targets fall below zero and the ship stays idle next
// to them. With the fix, a ship BuildStation found nothing for during N days searches with half
// the penalty, and from 2N days with none, until it has work again. Only this ship's search
// changes: the factor is per thread, and the two loads of the define read it.

using BuildStationFn = uint64_t(__fastcall*)(uint8_t* minister, uint8_t* fleet, void* a3, uint64_t a4, void* a5);
BuildStationFn g_origBuildStation = nullptr;
IdleTracker g_constructorIdle;
int g_constructorIdleDays = 0;
constexpr int64_t kConstructorGap = 30;
thread_local int t_penaltyQuarters = 4;
devstats::Counter g_stationCalls{0}, g_stationWidened{0}, g_stationWidenedFound{0};

int64_t __fastcall StationPenalty() {
    int64_t penalty = *g_ai.stationPenalty;
    int quarters = t_penaltyQuarters;
    return quarters >= 4 ? penalty : penalty * quarters / 4;
}

uint64_t __fastcall BuildStationHook(uint8_t* minister, uint8_t* fleet, void* a3, uint64_t a4, void* a5) {
    uint32_t id;
    int64_t day;
    if (!ReadFleetAndDay(fleet, &id, &day))
        return g_origBuildStation(minister, fleet, a3, a4, a5);
    g_stationCalls.fetch_add(1, std::memory_order_relaxed);
    int64_t idle = g_constructorIdle.Seen(id, day, kConstructorGap);
    int quarters = idle >= 2 * int64_t(g_constructorIdleDays) ? 0 : idle >= g_constructorIdleDays ? 2 : 4;
    t_penaltyQuarters = quarters;
    uint64_t found = g_origBuildStation(minister, fleet, a3, a4, a5);
    t_penaltyQuarters = 4;
    if (quarters < 4) {
        g_stationWidened.fetch_add(1, std::memory_order_relaxed);
        if (found & 0xFF)
            g_stationWidenedFound.fetch_add(1, std::memory_order_relaxed);
    } else if (found & 0xFF) {
        g_constructorIdle.Forget(id); // it found work at the game's range
    }
    return found;
}

// Replaces a 7-byte load of the define with a call (and a 2-byte nop). The stub returns the scaled
// penalty in the register the game loaded (`slot`: where the stub's pushes keep that register)
// and leaves everything else as it was.
bool PatchPenaltyLoad(uint8_t* at, uint8_t rex, uint8_t modrm, uint8_t slot) {
    if (at[0] != rex || at[1] != 0x8B || at[2] != modrm)
        return false;
    Code c;
    c.Put(
        {0x9C, 0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53}); // pushfq; push rax, rcx, rdx, r8-r11
    c.Put({0x48, 0x83, 0xEC, 0x28});                                               // sub rsp,28h
    c.Put({0x48, 0xB8}).Put64(reinterpret_cast<uint64_t>(&StationPenalty));        // mov rax,fn
    c.Put({0xFF, 0xD0});                                                           // call rax
    c.Put({0x48, 0x83, 0xC4, 0x28});                                               // add rsp,28h
    c.Put({0x48, 0x89, 0x44, 0x24, slot});                                         // mov [rsp+slot],rax
    c.Put({0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58, 0x9D, 0xC3}); // pops; popfq; ret
    uint8_t* stub = PlaceStub(c, at);
    uint8_t patch[locate::kPenaltyLoadBytes] = {0xE8, 0, 0, 0, 0, 0x66, 0x90};
    int32_t rel;
    if (!stub || !Rel32(at + 5, stub, &rel))
        return false;
    memcpy(patch + 1, &rel, 4);
    return WriteCode(at, patch, sizeof(patch));
}

void InstallStationRangeFix(int days) {
    if (!g_bench.gameState || !g_fleet.fleetIdOffset) {
        Log(LogLevel::Error, "ai_construction_ships", "the game date or the fleet id wasn't found; off");
        return;
    }
    g_constructorIdleDays = days;
    // The loads first: until BuildStation is hooked they return the game's value.
    if (!PatchPenaltyLoad(g_ai.penaltyLoadOutpost, 0x4C, 0x15, 0x08) || // mov r10,[rip+define]
        !PatchPenaltyLoad(g_ai.penaltyLoadStation, 0x4C, 0x05, 0x18)) { // mov r8,[rip+define]
        Log(LogLevel::Error, "ai_construction_ships", "failed to patch the distance penalty; off");
        return;
    }
    uint8_t* tramp = InstallJumpHook(g_ai.buildStation, locate::kBuildStationStolenBytes,
                                     reinterpret_cast<void*>(&BuildStationHook));
    if (!tramp) {
        Log(LogLevel::Error, "ai_construction_ships", "failed to hook BuildStation; off");
        return;
    }
    g_origBuildStation = reinterpret_cast<BuildStationFn>(tramp);
    Log(LogLevel::Info, "ai_construction_ships",
        "on; without work for %d days a ship searches with half the distance penalty, "
        "from %d days with none",
        days, 2 * days);
}

// ---- 2.5 The expansion lists ---------------------------------------------------------------------
//
// The colonize data (colonize, explore, stations, outposts, expand borders, terraform) is rebuilt
// every month during the first AI_BUDGETING_START_YEARS years, then once a year per country. The
// year check's jl becomes a jmp: monthly for the whole game.

// ---- 2.12 Queued ships of a new kind -------------------------------------------------------------
//
// CCountryAI::CreateNavyBuildData counts the ships each AI owns per ship size and design owner, adds
// the ones in its construction queues, and asks for the difference to what it wants. The queued
// ships are added only to a count that is already above zero, so while the first ships of a size
// are queued the AI still owns "none" and asks for them again: titans, colossi and the first
// battleships are ordered twice or more before the first is finished. The test's jle becomes js
// (owned counts are never negative): queued ships count from the first.

void InstallQueuedShipsFix() {
    const uint8_t js = 0x78;
    if (*g_ai.queuedOwnedTest != 0x7E || !WriteCode(g_ai.queuedOwnedTest, &js, 1)) {
        Log(LogLevel::Error, "ai_queued_ships", "failed to patch; off");
        return;
    }
    Log(LogLevel::Info, "ai_queued_ships", "on; queued ships count toward a size the AI owns none of");
}

// ---- 2.13 Random sections in AI ship designs -----------------------------------------------------
//
// CAIInteriorMinister::RequestNewShipDesign empties the new design's sections, then calls
// AddRandomSectionsToShipDesign twice: with seed 0, then with a seed from the AI's random generator.
// The function only fills slots that are still empty, so the first call fills them all and the
// second finds nothing to do: every AI design of a size and role gets the same sections. The first
// call becomes a nop, so the seeded call picks them.

void InstallDesignSectionsFix() {
    const uint8_t nop5[5] = {0x0F, 0x1F, 0x44, 0x00, 0x00};
    if (*g_ai.sectionsSeedZeroCall != 0xE8 || !WriteCode(g_ai.sectionsSeedZeroCall, nop5, sizeof(nop5))) {
        Log(LogLevel::Error, "ai_design_sections", "failed to patch; off");
        return;
    }
    Log(LogLevel::Info, "ai_design_sections", "on; new AI designs pick their sections with the AI's random seed");
}

void InstallExpansionFix() {
    const uint8_t jmp = 0xEB;
    if (*g_ai.expansionYears != 0x7C || !WriteCode(g_ai.expansionYears, &jmp, 1)) {
        Log(LogLevel::Error, "ai_expansion_lists", "failed to patch; off");
        return;
    }
    Log(LogLevel::Info, "ai_expansion_lists", "on; rebuilt every month");
}

// ---- 2.27 Housing for idle pops ------------------------------------------------------------------
//
// Every planet build estimate weighs the housing it adds by the colony's housing need,
// CalcMiscNeedsExceptNavalCap's usage * AI_PLANET_HOUSING_TARGET_BUFFER_FACTOR - free housing.
// The need counts idle pops like working ones, so on a colony with thousands of civilians a city
// district (1000 housing) outweighed anything that gives jobs, and its housing grew more idle pops.
// The hook takes the workforce in jobs the AI counts as available (HasAvailablePopsForAI's jobs:
// civilians, maintenance drones, the unemployment jobs) off the need (aihousingneed.h). Build
// estimates run on the AI's worker threads too: no state but atomics.

using NeedsFn = uint8_t*(__fastcall*)(uint8_t* out, uint8_t* colony);
NeedsFn g_origNeeds = nullptr;
aihousingneed::Locations g_housingNeed;
std::atomic<bool> g_housingNeedFailed{false};
devstats::Counter g_housingNeedCalls{0}, g_housingNeedCut{0};

// The colony's workforce in jobs the AI counts as available; false on a fault.
bool IdleWorkforce(uint8_t* colony, int64_t* idle) {
    const auto& f = g_housingNeed;
    __try {
        uint8_t* db = *f.jobDatabase;
        if (!db) {
            *idle = 0;
            return true;
        }
        const auto* ids = *reinterpret_cast<uint32_t* const*>(colony + f.jobsData);
        const int count = *reinterpret_cast<const int32_t*>(colony + f.jobsSize);
        const uint32_t slots = *reinterpret_cast<uint32_t*>(db + 0x20);
        uint8_t* lookup = *reinterpret_cast<uint8_t**>(db + 0x18);
        int64_t sum = 0;
        for (int i = 0; i < count; ++i) {
            const uint32_t id = ids[i];
            const uint32_t slot = id & 0xFFFFFF;
            if (slot >= slots)
                continue;
            uint8_t* job = *reinterpret_cast<uint8_t**>(lookup + 8 + size_t(slot) * 16);
            if (!job || *reinterpret_cast<uint32_t*>(job + 0x10) != id)
                continue;
            const int64_t workforce = *reinterpret_cast<int64_t*>(job + f.workforce);
            uint8_t* type = *reinterpret_cast<uint8_t**>(job + f.jobType);
            if (workforce > 0 && type && type[f.availableForAi])
                sum += workforce;
        }
        *idle = sum;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint8_t* __fastcall NeedsHook(uint8_t* out, uint8_t* colony) {
    uint8_t* result = g_origNeeds(out, colony);
    if (g_housingNeedFailed.load(std::memory_order_relaxed) || !colony)
        return result;
    int64_t idle = 0;
    if (!IdleWorkforce(colony, &idle)) {
        if (!g_housingNeedFailed.exchange(true))
            Log(LogLevel::Error, "ai_housing_need", "fault reading a colony's jobs; off from the next call");
        return result;
    }
    auto* need = reinterpret_cast<int64_t*>(out + aihousingneed::kNeededHousingOffset);
    const int64_t cut = aihousingneed::NeedWithoutIdle(*need, idle);
    g_housingNeedCalls++;
    if (cut != *need)
        g_housingNeedCut++;
    *need = cut;
    return result;
}

void InstallHousingNeedFix(const locate::Image& img) {
    std::string error;
    if (!aihousingneed::Locate(img, g_housingNeed, error)) {
        Log(LogLevel::Error, "ai_housing_need", "%s; off", error.c_str());
        return;
    }
    uint8_t* tramp = InstallJumpHook(g_housingNeed.needs, aihousingneed::kNeedsStolenBytes,
                                     reinterpret_cast<void*>(&NeedsHook));
    if (!tramp) {
        Log(LogLevel::Error, "ai_housing_need", "failed to hook CalcMiscNeedsExceptNavalCap; off");
        return;
    }
    g_origNeeds = reinterpret_cast<NeedsFn>(tramp);
    Log(LogLevel::Info, "ai_housing_need", "on; a colony's idle pops no longer count toward its housing need (+%llX)",
        Rva(g_housingNeed.needs));
}

// ---- Planet automation for AI empires ------------------------------------------------------------
//
// CCountry::HandlePlanetAutomation (monthly, main thread, once per country) runs the player's planet
// automation on the colonies whose flag is on, but returns at once for a country without human
// players. The gate's jz is NOPed and this hook keeps that early return for every country except
// AI empires of type "default", whose colonies get the flag before the original runs
// (aiplanetautomation.h). The flag is saved with the colony; nothing else changes the save.

using CountryFn = void(__fastcall*)(uint8_t* country);
CountryFn g_origPlanetAutomation = nullptr;
aiplanetautomation::Locations g_planetAutomation;
size_t g_planetAutomationCountryType = 0;
bool g_planetAutomationFailed = false;
devstats::MainCounter g_planetAutomationCountries{0}, g_planetAutomationEnabled{0};

// Whether the country is an AI empire of type "default"; its colonies' flags set. False on a fault.
bool EnablePlanetAutomation(uint8_t* country, bool* eligible) {
    const auto& f = g_planetAutomation;
    __try {
        *eligible = false;
        const uint8_t* type = *reinterpret_cast<uint8_t* const*>(country + g_planetAutomationCountryType);
        if (!type)
            return true;
        const auto* key = reinterpret_cast<const game::String*>(type + aiplanetautomation::kTypeKey);
        if (key->size != 7 || memcmp(key->data(), "default", 7) != 0)
            return true;
        *eligible = true;
        uint8_t* db = *f.colonyDatabase;
        if (!db)
            return true;
        const auto* ids = *reinterpret_cast<uint32_t* const*>(country + f.coloniesData);
        const int count = *reinterpret_cast<const int32_t*>(country + f.coloniesSize);
        const uint32_t slots = *reinterpret_cast<uint32_t*>(db + 0x20);
        uint8_t* lookup = *reinterpret_cast<uint8_t**>(db + 0x18);
        for (int i = 0; i < count; ++i) {
            const uint32_t id = ids[i];
            const uint32_t slot = id & 0xFFFFFF;
            if (slot >= slots)
                continue;
            uint8_t* colony = *reinterpret_cast<uint8_t**>(lookup + 8 + size_t(slot) * 16);
            if (!colony || *reinterpret_cast<uint32_t*>(colony + 0x10) != id)
                continue;
            if (!colony[f.enabled]) {
                colony[f.enabled] = 1;
                g_planetAutomationEnabled++;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall PlanetAutomationHook(uint8_t* country) {
    if (*reinterpret_cast<const int32_t*>(country + g_planetAutomation.humans) == 0) {
        // The game's gate: no human players, no automation; AI empires excepted.
        if (g_planetAutomationFailed)
            return;
        bool eligible = false;
        if (!EnablePlanetAutomation(country, &eligible)) {
            g_planetAutomationFailed = true;
            Log(LogLevel::Error, "ai_planet_automation", "fault reading a country's colonies; off from the next call");
            return;
        }
        if (!eligible)
            return;
        g_planetAutomationCountries++;
    }
    g_origPlanetAutomation(country);
}

void InstallPlanetAutomationFix(const locate::Image& img) {
    std::string error;
    if (!aiplanetautomation::Locate(img, g_planetAutomation, error) ||
        !fleetautomation::LocateCountryType(img, g_planetAutomationCountryType, error)) {
        Log(LogLevel::Error, "ai_planet_automation", "%s; off", error.c_str());
        return;
    }
    uint8_t* tramp = InstallJumpHook(g_planetAutomation.function, g_planetAutomation.stolen,
                                     reinterpret_cast<void*>(&PlanetAutomationHook));
    if (!tramp) {
        Log(LogLevel::Error, "ai_planet_automation", "failed to hook CCountry::HandlePlanetAutomation; off");
        return;
    }
    g_origPlanetAutomation = reinterpret_cast<CountryFn>(tramp);
    // The hook returns early wherever the gate did, so the gate itself can go.
    static const uint8_t kNops[aiplanetautomation::kGateJzSize] = {0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00};
    if (!WriteCode(g_planetAutomation.gateJz, kNops, sizeof(kNops))) {
        Log(LogLevel::Error, "ai_planet_automation", "failed to open the human-player gate; off");
        g_planetAutomationFailed = true; // the hook alone then changes nothing
        return;
    }
    Log(LogLevel::Info, "ai_planet_automation",
        "on; AI empires run the game's planet automation on their colonies (+%llX, colony flag +%X)",
        Rva(g_planetAutomation.function), g_planetAutomation.enabled);
}
