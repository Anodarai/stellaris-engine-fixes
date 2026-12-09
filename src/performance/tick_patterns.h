// Locations for tick pacing and sef_bench (bench_runtime.inl): the console command manager,
// CInGameIdler::CheckTick, HandleTurnTick and RenderFrame, and the fields they read. The AI
// schedule and script storage use the tick and date fields found here (re/simulation_speed.md).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "../core/locate.h"

namespace locate {

// The console, the tick loop and frame rendering, for tick pacing and the benchmark command
// (re/simulation_speed.md).
struct TickLocations {
    int32_t* commandsPerTurn = nullptr; // &NDefines::NGameplay::NUM_COMMANDS_PER_TURN: ticks queued per frame
    int32_t* ticksPerTurn = nullptr;    // &g_nTicksPerTurn (console ticks_per_turn; 1)
    uint8_t** gameState = nullptr;      // &g_CurrentGameState
    size_t idlerMultiplayer = 0;        // CInGameIdler: bool multiplayer
    uint8_t* execute =
        nullptr; // CConsoleCmdManager::Execute(manager, SResult* out, const CPdxArray<CString>& args) (hooked)
    size_t consoleLockedFlag = 0;  // CConsoleCmdManager: bool, set in multiplayer and ironman
    uint8_t* runCommand = nullptr; // CConsole::RunCommandNow(console, const CString& line)
    uint8_t* addToHistory =
        nullptr; // &g_bAddToHistory: RunCommandNow records the line in the history and console_history.txt
    uint8_t** console = nullptr;       // &CConsole::_pInstance
    uint8_t* checkTick = nullptr;      // CInGameIdler::CheckTick(idler, float dt): once per frame (hooked)
    size_t idlerSpeed = 0;             // CInGameIdler: int game speed index
    size_t idlerPaused = 0;            // CInGameIdler: bool paused
    float* speedTurnTimes = nullptr;   // gGameSpeedTurnTimes: seconds between tick batches, per speed
    uint8_t* turnTick = nullptr;       // CGameState::HandleTurnTick(state, checksums): one tick (hooked)
    size_t stateTick = 0;              // CGameState: int tick of the day
    size_t stateDate = 0;              // CGameState: int date in hours
    uint8_t* renderFrame = nullptr;    // CGameState::RenderFrame: a frame drawn from inside the simulation (hooked)
    uint8_t* frameSmoothing = nullptr; // &g_bFrameSmoothing (the console command `smooth`)
};

// CConsoleCmdManager::Execute. Its first 15 bytes (three `mov [rsp+N], reg`) are moved by the hook.
//   +82 cmp [rcx+releaseFlag],r12b   +91 cmp [rcx+lockedFlag],r12b (multiplayer or ironman)
constexpr char kConsoleExecute[] =
    "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 41 54 41 55 41 56 41 57 48 8B EC 48 81 EC ?? ?? ?? ?? "
    "49 8B F8 48 8B F2 48 8B D9 C6 45 ?? 00 45 33 E4 44 89 65 ?? 0F 57 C0 F3 0F 7F 45 ?? 66 0F 6F 05 ?? ?? ?? ?? "
    "F3 0F 7F 45 ?? 44 88 65 ?? 44 38 A1 ?? ?? ?? ?? 74 ?? 44 38 A1 ?? ?? ?? ?? 74";

constexpr size_t kConsoleExecuteStolenBytes = 15;

// OnExecute_UnchartedSpace runs another command: RunCommandNow(CConsole::_pInstance, "TerraIncognita").
//   +64 mov rcx,[rip+console]   +71 call RunCommandNow
constexpr char kRunTerraIncognita[] =
    "48 C7 44 24 48 0F 00 00 00 48 C7 44 24 40 0E 00 00 00 F2 0F 10 05 ?? ?? ?? ?? F2 0F 11 44 24 30 "
    "8B 05 ?? ?? ?? ?? 89 44 24 38 0F B7 05 ?? ?? ?? ?? 66 89 44 24 3C 40 88 7C 24 3E 48 8D 54 24 20 "
    "48 8B 0D ?? ?? ?? ?? E8";

//   +44 cmp byte [rip+g_bAddToHistory],r15b
constexpr char kRunCommandPrologue[] =
    "48 89 5C 24 10 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 48 8B DA 4C 8B F1 "
    "45 33 FF 41 8B F7 44 89 7D ?? 44 38 3D ?? ?? ?? ?? 0F 84";

constexpr size_t kRunCommandSearch = 0x200; // RunCommandNow calls Execute within this many bytes

// CInGameIdler::CheckTick. Its first 16 bytes (mov [rsp+8],rbx and seven pushes) are moved by the hook.
//   +92 cmp byte [rcx+paused],0
constexpr char kCheckTick[] =
    "48 89 5C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 83 EC 60 0F 29 74 24 50 0F 28 F1 48 8B E9 "
    "4C 8B 15 ?? ?? ?? ?? 4D 85 D2 0F 84 ?? ?? ?? ?? 41 80 BA A0 00 00 00 00 0F 84 ?? ?? ?? ?? "
    "48 8B 81 ?? ?? ?? ?? 48 85 C0 74 ?? 8B 80 ?? ?? ?? ?? C1 E8 06 A8 01 0F 85 ?? ?? ?? ?? "
    "80 B9 ?? ?? ?? ?? 00 0F 85";

constexpr size_t kCheckTickStolenBytes = 16;

// Inside CheckTick: +0 movsxd rax,[rbp+speed]  +7 lea rcx,[rip+gGameSpeedTurnTimes]  +14 movss xmm1,[rcx+rax*4]
constexpr char kCheckTickSpeed[] = "48 63 85 ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? F3 0F 10 0C 81";

// Inside CheckTick, the multiplayer check: +0 movzx edi,byte [rbp+multiplayer]  +23 mov eax,[r10+tick]
constexpr char kCheckTickPlayers[] =
    "0F B6 BD ?? ?? ?? ?? 49 8B D5 48 8B D9 41 8B 82 ?? ?? ?? ?? 8D 0C 80 41 8B 42 ?? 8D 34 48";

// Inside CheckTick, the tick count: max(min(NUM_COMMANDS_PER_TURN, 10), g_nTicksPerTurn)
//   +0 lea rax,[rip+commands]  +14 cmp [rip+commands],10  +25 mov eax,[rip+ticksPerTurn]  +31 lea rcx,[rip+ticksPerTurn]
constexpr char kCheckTickBatch[] =
    "48 8D 05 ?? ?? ?? ?? 48 8D 15 ?? ?? ?? ?? 83 3D ?? ?? ?? ?? 0A 48 0F 4C D0 8B 05 ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? "
    "3B 02 48 0F 4C CA 44 8B 21";

constexpr size_t kCheckTickSearch = 0x200;

// CGameState::HandleTurnTick. Its first 16 bytes (mov [rsp+10h],rbx and seven pushes) are moved by the hook.
//   +125 mov rax,[rip+g_CurrentInGameIdler]  +139 mov byte [rax+inTick],1  +158 call RenderFrame
//   +190 inc dword [rsi+tick]  +204 mov ebx,[rsi+tick]  +207 lea rcx,[rsi+date]
constexpr char kTurnTick[] =
    "48 89 5C 24 10 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? "
    "48 8B DA 48 8B F1 45 33 E4 44 89 A5 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C9 74 0F 48 8B 89 40 01 00 00 "
    "48 8B 01 FF 50 70 EB 03 49 8B C4 44 38 A0 ?? ?? ?? ?? 75 ?? 44 39 63 14 74 ?? 48 8B D3 48 8B CE "
    "E8 ?? ?? ?? ?? 84 C0 74 06 66 C7 46 40 01 00 48 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "48 8B 05 ?? ?? ?? ?? 48 85 C0 74 07 C6 80 ?? ?? ?? ?? 01 33 D2 48 8B CE E8 ?? ?? ?? ?? 84 C0 74 05 "
    "E8 ?? ?? ?? ?? 45 32 ED 44 88 A5 ?? ?? ?? ?? 45 32 FF 44 88 BD ?? ?? ?? ?? 44 88 A5 ?? ?? ?? ?? "
    "FF 46 ?? E8 ?? ?? ?? ?? F6 40 38 01 74 ?? 8B 5E ?? 48 8D 8E ?? ?? ?? ??";

constexpr size_t kTurnTickStolenBytes = 16;

// CGameState::RenderFrame. Its first 15 bytes (three `mov [rsp+N], reg`) are moved by the hook.
//   +26 mov rax,[rip+g_CurrentInGameIdler]  +40 movzx ebx,byte [rax+inTick]
constexpr char kRenderFrame[] =
    "48 89 5C 24 08 48 89 74 24 18 48 89 7C 24 20 48 89 54 24 10 41 56 48 83 EC 40 48 8B 05 ?? ?? ?? ?? "
    "4C 8B B0 40 01 00 00 0F B6 98 ?? ?? ?? ?? C6 80 ?? ?? ?? ?? 01";

constexpr size_t kRenderFrameStolenBytes = 15;

// CGameState::RenderFrameBetweenCommands: +56 cmp byte [rip+g_bFrameSmoothing],0  +65 cmp [rip+g_nTicksPerTurn],1
constexpr char kRenderBetweenCommands[] =
    "40 53 48 83 EC 20 80 B9 A0 00 00 00 00 48 8B D9 74 ?? 48 8B 0D ?? ?? ?? ?? 48 85 C9 74 ?? 80 B9 ?? ?? ?? ?? 00 "
    "75 ?? F2 0F 10 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 74 ?? 80 3D ?? ?? ?? ?? 00 74 ?? 83 3D ?? ?? ?? ?? 01";

// The calls inside CGameState::HandleTurnTick that run the simulation's phases, for the frame gap
// timeline of [diagnostics] frame_probe. Each of MicroUpdate, DailyUpdate, MonthlyUpdate and
// YearlyUpdate (one argument, the game state in rsi) sits between two calls to
// std::chrono::steady_clock::now; ProcessAI runs on tick 4, right before the first
// RenderFrameIfNeeded after MicroUpdate. Steam 4.6.1 HandleTurnTick 2ed5d0: micro 2ed9be, AI 2eda25,
// daily 2edafc, monthly 2edbe9, yearly 2edc9c.
struct TickPhaseCalls {
    uint8_t* micro = nullptr; // E8 call sites
    uint8_t* ai = nullptr;
    uint8_t* daily = nullptr;
    uint8_t* monthly = nullptr;
    uint8_t* yearly = nullptr;
    uint8_t* renderIfNeeded = nullptr; // CGameState::RenderFrameIfNeeded(state, bool), called after ProcessAI
};

constexpr size_t kTurnTickSize = 0x1400; // the 4.6.1 function is 0xb5f bytes
//   +0 call now  +5 mov rcx,rsi  +8 call phase  +13 lea rcx,[...]  then call now
constexpr char kTickPhaseCall[] = "E8 ?? ?? ?? ?? 48 8B CE E8 ?? ?? ?? ?? 48 8D";
//   +0 jnz  +2 mov rcx,rsi  +5 call ProcessAI  +10 xor edx,edx  +12 mov rcx,rsi  +15 call RenderFrameIfNeeded
constexpr char kTickProcessAI[] = "75 ?? 48 8B CE E8 ?? ?? ?? ?? 33 D2 48 8B CE E8";

inline bool LocateTickPhases(const TickLocations& ticks, TickPhaseCalls& out, std::string& error) {
    uint8_t* begin = ticks.turnTick;
    auto hits = FindAll(begin, begin + kTurnTickSize, Parse(kTickPhaseCall), 8);
    uint8_t* calls[4] = {};
    uint8_t* now = nullptr;
    size_t found = 0;
    for (uint8_t* p : hits) {
        uint8_t* first = RelTarget(p + 1, p + 5);
        // After the phase: lea rcx,[rsp+disp8] (5 bytes) or lea rcx,[rbp+disp32] (7 bytes), then call now.
        uint8_t* lea = p + 13;
        uint8_t* next = lea[2] == 0x4C ? lea + 5 : lea[2] == 0x8D ? lea + 7 : nullptr;
        if (!next || next[0] != 0xE8 || RelTarget(next + 1, next + 5) != first)
            continue;
        if (now && first != now) {
            error = "HandleTurnTick: the phase calls are timed by different functions";
            return false;
        }
        now = first;
        if (found < 4)
            calls[found] = p + 8;
        ++found;
    }
    if (found != 4) {
        error = "HandleTurnTick: expected 4 timed phase calls, found " + std::to_string(found);
        return false;
    }
    auto ai = FindAll(calls[0], calls[1], Parse(kTickProcessAI), 2);
    if (ai.size() != 1) {
        error = "HandleTurnTick: ProcessAI call not found once after MicroUpdate";
        return false;
    }
    // RenderFrameIfNeeded ends in a call or jump to RenderFrame.
    const uint8_t* ifNeeded = RelTarget(ai[0] + 16, ai[0] + 20);
    bool rendersFrame = false;
    for (const uint8_t* q = ifNeeded; q < ifNeeded + 0x40 && !rendersFrame; ++q)
        rendersFrame = (*q == 0xE8 || *q == 0xE9) && RelTarget(q + 1, q + 5) == ticks.renderFrame;
    if (!rendersFrame) {
        error = "HandleTurnTick: the call after ProcessAI is not RenderFrameIfNeeded";
        return false;
    }
    out = {calls[0], ai[0] + 5, calls[1], calls[2], calls[3], const_cast<uint8_t*>(ifNeeded)};
    return true;
}

// MicroUpdate's serial loop over fleets ([speed] smooth_fleet_loop, re/smooth_ui_461.md). For each
// fleet in combat it calls CTargeting::BuildPotentialTargetsData(&participants, fleet) (its
// parallel-for fills a local array and joins before returning), otherwise it builds empty
// participants; both branches join at CFleet::MicroUpdateSerial(fleet, &participants), then the
// result goes into MicroUpdate's private CombatParticipantsPerFleet map. The loop has no frame
// checkpoint: 50-100 ms per micro tick on the slow 2450 save during wars. Steam 4.6.1:
// BuildPotentialTargetsData call 2eefb8, MicroUpdateSerial call 2ef078.
//   +0 lea rcx,[rsp+P]  +5 call BuildPotentialTargetsData  +10 jmp join (rel32)
constexpr char kMicroTargetsCall[] = "48 8D 4C 24 ?? E8 ?? ?? ?? ?? E9";
//   at the join, within a few bytes: +0 lea rdx,[rsp+P]  +5 mov rcx,fleet  +8 call MicroUpdateSerial
constexpr char kMicroFleetSerialCall[] = "48 8D 54 24 ?? 48 8B ?? E8";

struct FleetLoopCall {
    uint8_t* microUpdate = nullptr;
    uint8_t* targetsCall = nullptr; // E8 BuildPotentialTargetsData
    uint8_t* serialCall = nullptr;  // E8 CFleet::MicroUpdateSerial
};

inline bool LocateFleetLoop(const Image& img, const TickPhaseCalls& phases, FleetLoopCall& out, std::string& error) {
    uint8_t* micro = RelTarget(phases.micro + 1, phases.micro + 5);
    uint8_t* end = nullptr;
    for (uint8_t* p = micro; p < micro + 0x4000 && !end; p += 0x10)
        if (FunctionStart(img, p, true) != micro)
            end = p;
    if (!end) {
        error = "MicroUpdate: no end found";
        return false;
    }
    uint8_t* found = nullptr;
    size_t count = 0;
    for (uint8_t* hit : FindAll(micro, end, Parse(kMicroTargetsCall), 16)) {
        uint8_t* join = RelTarget(hit + 11, hit + 15);
        if (join < hit || join > hit + 0x200)
            continue;
        auto serial = FindAll(join, join + 16, Parse(kMicroFleetSerialCall), 2);
        if (serial.size() != 1 || serial[0][4] != hit[4]) // the same participants on the stack
            continue;
        found = hit;
        out = {micro, hit + 5, serial[0] + 8};
        ++count;
    }
    if (count != 1 || !found) {
        error = "MicroUpdate: expected one targeting call joined by MicroUpdateSerial, found " + std::to_string(count);
        return false;
    }
    return true;
}

// Frame checkpoints in the monthly update ([speed] smooth_monthly_update, re/monthly_update_461.md).
// The tick that starts a month runs CGameState::MonthlyUpdate after the day's update; on the slow
// 2450 save it takes 1.6 s, and the game's own checkpoints leave two long stretches without one:
//
// - NColonyUpdate::MonthlyUpdate ends with NPlanetJobs::UpdatePopJobs(&date, &span) twice in a row
//   (when daily job updates are off, the default): 165 and 110 ms. Both return after their
//   parallel-fors join; the function's static update data is idle between the two calls. All
//   Windows builds 4.5.2-4.6.1. Steam 4.6.1: calls f688a9 and f688ce in f686c0.
//     +0 mov rcx,[colonies+8]  ...  +32 call UpdatePopJobs  +37 the same span again  +69 call UpdatePopJobs
// - 4.6.0+: near its end CGameState::MonthlyUpdate calls two managers' monthly updates back to back,
//   the psionic auras' (whose type changes run script effects) and another that runs a parallel-for
//   and then a serial pass; together 140 ms. Each restores CRandom::_InForbiddenZone and
//   g_AllowGlobalGameStateAccess and joins its tasks before returning. Steam 4.6.1: calls 2fe5d4, 2fe5e7.
//     +0 mov rsi,[r15+M]  +7 lea rcx,[rsi+A]  +14 call  +19 mov rcx,[r15+M]  +26 add rcx,B  +33 call
constexpr char kMonthPopJobsCalls[] =
    "48 8B ?? 08 48 8D 54 24 ?? 48 63 ?? 14 48 89 ?? 24 ?? 48 8D ?? 81 48 89 ?? 24 ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? "
    "48 8B ?? 08 48 8D 54 24 ?? 48 63 ?? 14 48 89 ?? 24 ?? 48 8D ?? 81 48 89 ?? 24 ?? 48 8D 4C 24 ?? E8";
constexpr char kMonthManagerCalls[] =
    "49 8B B7 ?? ?? 00 00 48 8D 8E ?? ?? 00 00 E8 ?? ?? ?? ?? 49 8B 8F ?? ?? 00 00 48 81 C1 ?? ?? 00 00 E8";

struct MonthCheckpointCalls {
    uint8_t* monthly = nullptr;       // CGameState::MonthlyUpdate
    uint8_t* colonyMonthly = nullptr; // NColonyUpdate::MonthlyUpdate
    uint8_t* popJobs[2] = {};         // E8 call sites of NPlanetJobs::UpdatePopJobs
    uint8_t* managers[2] = {};        // E8 call sites of the two managers' monthly updates; null before 4.6.0
};

// End of the function at `fn` (its unwind records followed), searched up to `max` bytes; null if longer.
inline uint8_t* FunctionEnd(const Image& img, uint8_t* fn, size_t max) {
    for (uint8_t* p = fn; p < fn + max; p += 0x10)
        if (FunctionStart(img, p, true) != fn)
            return p;
    return nullptr;
}

inline bool LocateMonthCheckpoints(const Image& img, const TickPhaseCalls& phases, MonthCheckpointCalls& out,
                                   std::string& error) {
    MonthCheckpointCalls r;
    r.monthly = RelTarget(phases.monthly + 1, phases.monthly + 5);
    uint8_t* monthlyEnd = FunctionEnd(img, r.monthly, 0x4000);
    if (!monthlyEnd) {
        error = "MonthlyUpdate: no end found";
        return false;
    }
    uint8_t* jobs = FindOne(img, "NColonyUpdate::MonthlyUpdate's two UpdatePopJobs calls", kMonthPopJobsCalls, error);
    if (!jobs)
        return false;
    r.popJobs[0] = jobs + 32;
    r.popJobs[1] = jobs + 69;
    const uint8_t* updatePopJobs = RelTarget(r.popJobs[0] + 1, r.popJobs[0] + 5);
    // The same function, colony array (rcx from [reg+8]) and span on the stack both times.
    if (RelTarget(r.popJobs[1] + 1, r.popJobs[1] + 5) != updatePopJobs ||
        memcmp(jobs, jobs + 37, 32) != 0) {
        error = "NColonyUpdate::MonthlyUpdate: the two UpdatePopJobs calls differ";
        return false;
    }
    r.colonyMonthly = FunctionStart(img, jobs, true);
    if (!r.colonyMonthly || !CallsWithin(img, r.monthly, size_t(monthlyEnd - r.monthly), r.colonyMonthly)) {
        error = "the UpdatePopJobs calls are not in a function MonthlyUpdate calls";
        return false;
    }
    auto managers = FindAll(r.monthly, monthlyEnd, Parse(kMonthManagerCalls), 2);
    if (managers.size() > 1) {
        error = "MonthlyUpdate: the managers' calls match more than once";
        return false;
    }
    // Both read the same member of the game state (r15) for `this`.
    if (managers.size() == 1 && Disp32(managers[0] + 3) == Disp32(managers[0] + 22)) {
        r.managers[0] = managers[0] + 14;
        r.managers[1] = managers[0] + 33;
    }
    out = r;
    return true;
}

struct BenchControls {
    uint8_t* setSpeed = nullptr;
    uint8_t* setPaused = nullptr;
};

// CLoadGameView::LoadSave queues a CString path followed by a cloud/local flag on the idler.
// UpdateInternal tests the string length, calls LoadSave and clears the request after it returns.
struct BenchReload {
    size_t path = 0;
    using Assign = void* (*)(game::String*, const char*, size_t);
    Assign assign = nullptr;
};

// 4.6.0's CLoadGameView instead builds a load request (two CStrings and a flag) on the stack and
// passes it, with a save-info object of the view, to a loader on the in-game idler; there is no
// pending path to write. The multi-run reload is not ported to that.
inline bool IsLoadRequestBuild(const Image& img) {
    return FindInCode(img, "44 88 75 ?? 48 8B 0D ?? ?? ?? ?? 48 85 C9 74 13 4D 8D 85 ?? ?? ?? ?? 48 8D 54 24 20 E8", 2)
               .size() == 1;
}

inline bool LocateBenchReload(const Image& img, BenchReload& out, std::string& error) {
    if (IsLoadRequestBuild(img)) {
        error = "this build loads saves through a load request; reloading between runs is not supported on it";
        return false;
    }
    auto* queue = FindOne(img, "LoadGameView pending save",
        "48 FF C3 80 3C 1A 00 75 F7 4C 8B C3 48 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? "
        "0F B6 45 ?? 88 86 ?? ?? ?? ?? 48 83 7D", error);
    if (!queue)
        return false;
    auto* take = FindOne(img, "UpdateInternal pending save",
        "48 83 BE ?? ?? ?? ?? 00 74 ?? 80 BE ?? ?? ?? ?? 00 75 ?? 48 8D 96 ?? ?? ?? ?? "
        "48 8B CE E8 ?? ?? ?? ?? C7 45 ?? 00 00 00 00", error);
    if (!take)
        return false;
    auto path = Disp32(queue + 15);
    if (path <= 0 || Disp32(take + 22) != path || Disp32(take + 3) != path + offsetof(game::String, size) ||
        Disp32(queue + 30) != path + sizeof(game::String)) {
        error = "the save dialog and game loop disagree on the pending save";
        return false;
    }
    out = {static_cast<size_t>(path), reinterpret_cast<BenchReload::Assign>(RelTarget(queue + 20, queue + 24))};
    return true;
}

// OnExecute_DebugDumpGamestate(SResult* out, const CPdxArray<CString>& args), the console's
// debug_dumpgamestate [suffix], which the console refuses outside debug mode. It checks
// g_CurrentInGameIdler's save manager, writes "save games/dump[_suffix].sav.txt" and waits for it,
// then replies "Dump written: <path>"; the pattern ends at that string's movsd.
constexpr char kDumpGamestate[] =
    "48 89 5C 24 08 48 89 7C 24 10 55 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 48 8B D9 33 FF 89 7D ?? 40 88 7D ?? "
    "89 7D ?? 0F 57 C0 F3 0F 7F 45 ?? 66 0F 6F 0D ?? ?? ?? ?? F3 0F 7F 4D ?? 40 88 7D ?? 48 8B 05 ?? ?? ?? ?? "
    "48 8B 88 ?? ?? ?? ?? 48 85 C9 0F 84 ?? ?? ?? ?? 39 7A 14 7E ?? 4C 8B 42 08 49 83 C0 10 49 83 78 18 10 72 ?? "
    "4D 8B 00 EB ?? 4C 8B C7 48 8D 55 ?? E8 ?? ?? ?? ?? 90 89 7D ?? 48 89 7D ?? 48 C7 45 ?? 0F 00 00 00 "
    "48 C7 45 ?? 0E 00 00 00 F2 0F 10 05";

inline uint8_t* LocateGamestateDump(const Image& img, std::string& error) {
    uint8_t* dump = FindOne(img, "OnExecute_DebugDumpGamestate", kDumpGamestate, error);
    if (!dump)
        return nullptr;
    const size_t end = Parse(kDumpGamestate).size();
    const char* reply = reinterpret_cast<const char*>(RelTarget(dump + end, dump + end + 4));
    if (memcmp(reply, "Dump written: ", 14) != 0) {
        error = "OnExecute_DebugDumpGamestate: unexpected reply text";
        return nullptr;
    }
    return dump;
}

// The one NUL-delimited copy of `text` in a data section, or null.
inline const uint8_t* FindDataString(const Image& img, const char* text, size_t* count) {
    const size_t n = strlen(text) + 1; // with its NUL
    const uint8_t* found = nullptr;
    *count = 0;
    for (const Section& s : img.data) {
        for (const uint8_t* p = s.begin + 1; p + n <= s.end; ++p) {
            if (*p == static_cast<uint8_t>(text[0]) && p[-1] == 0 && memcmp(p, text, n) == 0) {
                found = p;
                ++*count;
            }
        }
    }
    return found;
}

// OnExecute_ScriptProfiler(SResult* out, const CPdxArray<CString>& args), the console's script_profiler:
// toggles g_ScriptProfiler; turning it off writes logs/script_profiling.log and script_profiling_summary.log
// (UpdateProfilerVisualizationTrees). Found through the console's command table, whose entries hold the
// name at +0x00 and the handler at +0x30 (GOG 4.5.2 `1427fb670`), and checked by the handler building
// its "Script Profiler started" reply from that string.
inline uint8_t* LocateScriptProfiler(const Image& img, std::string& error) {
    size_t names = 0, replies = 0, slots = 0;
    const uint8_t* name = FindDataString(img, "script_profiler", &names);
    const uint8_t* reply = FindDataString(img, "Script Profiler started, use script_profiler command again to dump results.",
                                          &replies);
    if (names != 1 || replies != 1) {
        error = "OnExecute_ScriptProfiler: the command's strings are missing or repeated";
        return nullptr;
    }
    const uintptr_t* slot = FindPointer(img, name, &slots);
    if (slots != 1) {
        error = "OnExecute_ScriptProfiler: no single command table entry";
        return nullptr;
    }
    const uintptr_t handler = slot[6] - img.pointerBase;
    uint8_t* fn = img.base + handler;
    bool inCode = false;
    for (const Section& s : img.code)
        inCode |= fn >= s.begin && fn + 0x300 <= s.end;
    if (!inCode) {
        error = "OnExecute_ScriptProfiler: the table's handler is not code";
        return nullptr;
    }
    for (int i = 0; i + 4 <= 0x300; ++i) { // a rip-relative load of the reply (the function is 0x264 bytes)
        const uint8_t* target = RelTarget(fn + i, fn + i + 4);
        if (target >= reply && target < reply + 16)
            return fn;
    }
    error = "OnExecute_ScriptProfiler: the handler does not build the expected reply";
    return nullptr;
}

// The speed setter reads the pause flag and reads/writes the same speed field as CheckTick.
constexpr char kBenchSetSpeed[] =
    "48 89 5C 24 08 57 48 83 EC 20 80 B9 ?? ?? ?? ?? 00 8B FA 48 8B D9 75 0D "
    "8B 91 ?? ?? ?? ?? FF C2 E8 ?? ?? ?? ?? 89 BB ?? ?? ?? ?? 85 FF 79";

// SetPaused takes SPauseGameSettings. Later it calls SetGameSpeed and stores the new pause flag.
constexpr char kBenchSetPaused[] =
    "48 89 5C 24 10 57 48 83 EC 60 80 B9 ?? ?? ?? ?? 00 48 8B FA 48 8B D9 74 4D "
    "48 8D 91 ?? ?? ?? ?? 48 83 7A 18 10 72 03 48 8B 12 48 83 7F 28 10 48 8D 4F 10";

inline bool LocateBenchControls(const Image& img, const TickLocations& ticks, BenchControls& out, std::string& error) {
    auto* speed = FindOne(img, "CInGameIdler::SetGameSpeed", kBenchSetSpeed, error);
    if (!speed)
        return false;
    auto* pause = FindOne(img, "CInGameIdler::SetPaused", kBenchSetPaused, error);
    if (!pause)
        return false;
    if (static_cast<size_t>(Disp32(speed + 0xC)) != ticks.idlerPaused ||
        static_cast<size_t>(Disp32(speed + 0x1A)) != ticks.idlerSpeed ||
        static_cast<size_t>(Disp32(speed + 0x27)) != ticks.idlerSpeed ||
        pause[0xC8] != 0xE8 || RelTarget(pause + 0xC9, pause + 0xCD) != speed ||
        pause[0x12A] != 0x88 || pause[0x12B] != 0x8B || static_cast<size_t>(Disp32(pause + 0x12C)) != ticks.idlerPaused) {
        error = "benchmark setters do not agree with CheckTick";
        return false;
    }
    out = {speed, pause};
    return true;
}

// Fills `out` for the benchmark command; false and `error` on failure.
inline bool LocateTicks(const Image& img, TickLocations& out, std::string& error) {
    auto one = [&](const char* what, const char* pattern) { return FindOne(img, what, pattern, error); };
    auto in = [&](const char* what, uint8_t* begin, size_t size, const char* pattern) -> uint8_t* {
        auto hits = FindAll(begin, begin + size, Parse(pattern), 1);
        if (hits.empty())
            error = std::string(what) + ": not found";
        return hits.empty() ? nullptr : hits[0];
    };

    if (!(out.execute = one("CConsoleCmdManager::Execute", kConsoleExecute)))
        return false;
    out.consoleLockedFlag = static_cast<size_t>(Disp32(out.execute + 91));

    uint8_t* run = one("OnExecute_UnchartedSpace's RunCommandNow call", kRunTerraIncognita);
    if (!run)
        return false;
    out.console = reinterpret_cast<uint8_t**>(RelTarget(run + 67, run + 71));
    out.runCommand = RelTarget(run + 72, run + 76);
    if (!MatchAt(out.runCommand, Parse(kRunCommandPrologue))) {
        error = "CConsole::RunCommandNow: unexpected prologue";
        return false;
    }
    out.addToHistory = RelTarget(out.runCommand + 47, out.runCommand + 51);
    bool callsExecute = false;
    for (uint8_t* p = out.runCommand; p < out.runCommand + kRunCommandSearch && !callsExecute; ++p) {
        callsExecute = *p == 0xE8 && RelTarget(p + 1, p + 5) == out.execute;
    }
    if (!callsExecute) {
        error = "CConsole::RunCommandNow does not call the Execute found";
        return false;
    }

    if (!(out.checkTick = one("CInGameIdler::CheckTick", kCheckTick)))
        return false;
    out.idlerPaused = static_cast<size_t>(Disp32(out.checkTick + 92));
    uint8_t* speed = in("CheckTick game speed", out.checkTick, kCheckTickSearch, kCheckTickSpeed);
    if (!speed)
        return false;
    out.idlerSpeed = static_cast<size_t>(Disp32(speed + 3));
    out.speedTurnTimes = reinterpret_cast<float*>(RelTarget(speed + 10, speed + 14));
    out.gameState = reinterpret_cast<uint8_t**>(RelTarget(out.checkTick + 34, out.checkTick + 38));
    uint8_t* players = in("CheckTick multiplayer check", out.checkTick, kCheckTickSearch, kCheckTickPlayers);
    if (!players)
        return false;
    out.idlerMultiplayer = static_cast<size_t>(Disp32(players + 3));
    uint8_t* batch = in("CheckTick tick count", out.checkTick, kCheckTickSearch, kCheckTickBatch);
    if (!batch)
        return false;
    out.commandsPerTurn = reinterpret_cast<int32_t*>(RelTarget(batch + 3, batch + 7));
    out.ticksPerTurn = reinterpret_cast<int32_t*>(RelTarget(batch + 27, batch + 31));
    if (reinterpret_cast<int32_t*>(RelTarget(batch + 16, batch + 21)) != out.commandsPerTurn ||
        reinterpret_cast<int32_t*>(RelTarget(batch + 34, batch + 38)) != out.ticksPerTurn) {
        error = "CheckTick's tick count reads two different globals";
        return false;
    }

    if (!(out.turnTick = one("CGameState::HandleTurnTick", kTurnTick)))
        return false;
    out.stateTick = out.turnTick[192];
    out.stateDate = static_cast<size_t>(Disp32(out.turnTick + 210));
    if (out.turnTick[206] != out.stateTick || players[26] != out.stateTick) {
        error = "HandleTurnTick and CheckTick read the tick count at different offsets";
        return false;
    }

    if (!(out.renderFrame = one("CGameState::RenderFrame", kRenderFrame)))
        return false;
    if (RelTarget(out.turnTick + 159, out.turnTick + 163) != out.renderFrame ||
        RelTarget(out.turnTick + 128, out.turnTick + 132) != RelTarget(out.renderFrame + 29, out.renderFrame + 33) ||
        Disp32(out.turnTick + 139) != Disp32(out.renderFrame + 43)) {
        error = "HandleTurnTick and RenderFrame disagree (call target, idler or in-tick flag)";
        return false;
    }

    uint8_t* between = one("CGameState::RenderFrameBetweenCommands", kRenderBetweenCommands);
    if (!between)
        return false;
    out.frameSmoothing = RelTarget(between + 58, between + 63);
    return true;
}

} // namespace locate
