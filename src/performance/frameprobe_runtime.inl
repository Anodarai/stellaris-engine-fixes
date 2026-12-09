// [diagnostics] frame_probe=1, dev build only: times two pieces of per-frame CPU work.
//  - The DX11 present wrapper finishes a command list on every deferred context, executes the ones
//    whose context was used this frame (flag set by the context accessor) and releases the others,
//    then presents and calls ClearState on every context. Finish is timed for executed and
//    discarded lists separately, ExecuteCommandList and ClearState on their own.
//  - The frame loop calls each visible effect button's update, which evaluates the button's
//    `potential` and `allowed` triggers and rebuilds its tooltip. Each part is timed, per button
//    definition.
//  - Present gaps: the time between two presents, what the main thread did in it (HandleTurnTick's
//    phases, frames drawn inside a tick, the normal frame), and how long each RenderFrame took. Logged
//    when a sef_bench run ends (re/smooth_ui_461.md).
// Every hook is a call-site redirect; nothing changes what the game does.
namespace frameprobe {
// Present wrapper, per deferred context: Finish, then Execute if the context's flag is set.
constexpr char kFinish[] = "48 8B 5F 08 33 D2 49 03 DF 48 8B 8B ?? ?? ?? ?? 4C 8D 83 ?? ?? ?? ?? 48 8B 01 "
                           "FF 90 ?? ?? ?? ?? 44 8B F0 85 C0 78 ?? 44 38 A3 ?? ?? ?? ?? 74 ?? 48 8B 0F "
                           "45 33 C0 48 8B 93 ?? ?? ?? ?? 48 8B 01 FF 90 ?? ?? ?? ??";
constexpr size_t kFinishCall = 26, kFinishList = 19, kFinishFlag = 42, kExecuteCall = 64;
// After Present: ClearState on every context, the immediate one first.
constexpr char kClear[] = "44 0F 11 84 30 ?? ?? ?? ?? 48 8B 43 08 48 8B 8C 30 ?? ?? ?? ?? 48 8B 01 FF 90 ?? ?? ?? ??";
constexpr size_t kClearCall = 24;
// Frame loop over every effect button: if visible, update it.
constexpr char kEffectLoop[] = "4C 63 3D ?? ?? ?? ?? 4D 85 FF 7E ?? 48 8B 05 ?? ?? ?? ?? 48 8B 3C D8 48 8B 07 "
                               "48 8B CF FF 90 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 84 C0 74 08 48 8B CF E8";
constexpr size_t kEffectCount = 3, kEffectList = 15, kEffectUpdate = 50;
// Inside the update: the definition's potential trigger, then its allowed trigger.
constexpr char kEffectChecks[] =
    "48 8D 54 24 ?? 48 8B 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 13 48 8B CB 84 C0 0F 84 ?? ?? ?? ?? "
    "FF 92 ?? ?? ?? ?? 48 8B 03 48 8B CB FF 50 ?? 48 8D 54 24 ?? 48 8B 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "48 8B 13 48 8B CB 84 C0 74";
constexpr size_t kPotentialCall = 12, kAllowedCall = 58, kEffectDef = 8;
// Planet view Population tab update (Steam 4.5.4 RVA 0x11EDAB0): after collecting the pop group IDs
// it hashes them (one call when the count changed, another when it did not), and on a change sorts
// them (one of two sorts) and rebuilds the rows, constructing one entry per category.
constexpr char kPopHash[] = "3B C7 74 ?? E8 ?? ?? ?? ?? 41 89 85 ?? ?? ?? ?? EB ?? 41 8B 9D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
                            "41 89 85 ?? ?? ?? ?? 3B C3 0F 84 ?? ?? ?? ?? 48 63 45 ?? 48 8B 7D ?? 48 8D 34 C7 "
                            "48 8B DE 48 2B DF 48 C1 FB 03 48 83 FB 20 7F ?? 48 8B D6 48 8B CF E8";
constexpr size_t kHashChanged = 4, kHashSame = 25, kSortSmall = 79;
constexpr char kPopSortLarge[] = "4C 8B C3 48 8B D6 48 8B CF E8";
constexpr char kPopEntry[] = "B9 00 04 00 00 E8 ?? ?? ?? ?? 48 89 85 ?? ?? ?? ?? 4D 8B C5 49 8B D7 48 8B C8 E8";
constexpr size_t kPopEntryCall = 26;
// Its callers: UpdatePlanetTabPopulation (each frame the tab is shown) and the tab's click handler.
constexpr char kPopFrame[] = "84 C0 75 06 83 7E 2C 00 74 08 48 8B CF E8";
constexpr char kPopClick[] = "C7 83 ?? ?? ?? ?? 03 00 00 00 C6 83 ?? ?? ?? ?? 01 E8";
constexpr size_t kPopFrameCall = 13, kPopClickCall = 17;

#ifdef SEF_DEV_STATS
size_t finishSlot, executeSlot, clearSlot, listOffset, flagOffset, defOffset;
int* effectCount;
using FinishFn = long(__fastcall*)(void*, int, void**);
using ExecuteFn = void(__fastcall*)(void*, void*, int);
using ClearFn = void(__fastcall*)(void*);
using UpdateFn = void(__fastcall*)(uint8_t*);
using CheckFn = uint64_t(__fastcall*)(uint8_t*, void*);
UpdateFn update;
CheckFn potential, allowed;

devstats::Timer finishExecuted, finishDiscarded, execute, clearImmediate, clearDeferred;
devstats::Timer effectUpdate, effectPotential, effectAllowed, effectNested;
void* deferred[64];
int deferredSeen;

template <typename Fn> Fn Slot(void* object, size_t slot) {
    return *reinterpret_cast<Fn*>(*static_cast<uint8_t**>(object) + slot);
}

long __fastcall Finish(void* ctx, int restore, void** list) {
    bool used = reinterpret_cast<uint8_t*>(list)[static_cast<ptrdiff_t>(flagOffset - listOffset)] != 0;
    LONGLONG start = devstats::Ticks();
    long hr = Slot<FinishFn>(ctx, finishSlot)(ctx, restore, list);
    (used ? finishExecuted : finishDiscarded).AddSince(start);
    int i = 0;
    while (i < deferredSeen && deferred[i] != ctx)
        ++i;
    if (i == deferredSeen && deferredSeen < 64)
        deferred[deferredSeen++] = ctx;
    return hr;
}

void __fastcall Execute(void* immediate, void* list, int restore) {
    devstats::Scope s(execute);
    Slot<ExecuteFn>(immediate, executeSlot)(immediate, list, restore);
}

void LogStats();
void GapPresent();
uint64_t presents;

// The immediate context's ClearState comes first after each Present; every 2,000 presents the
// probe logs and starts again (the 30-second summaries are too far apart for a short run).
void __fastcall Clear(void* ctx) {
    bool isDeferred = false;
    for (int i = 0; i < deferredSeen && !isDeferred; ++i)
        isDeferred = deferred[i] == ctx;
    // Without the Finish hook no deferred context is known: the first context cleared is the
    // immediate one (it comes first after every Present), any other is deferred.
    static void* immediate = nullptr;
    if (!immediate && !isDeferred)
        immediate = ctx;
    isDeferred = isDeferred || ctx != immediate;
    if (!isDeferred) {
        GapPresent();
        if (++presents % 2000 == 0)
            LogStats();
    }
    devstats::Scope s(isDeferred ? clearDeferred : clearImmediate);
    Slot<ClearFn>(ctx, clearSlot)(ctx);
}

// Present gaps. The timeline charges the main thread's time to the phase it is in (GapPhase in
// bench_runtime.inl) until the next present; a sef_bench run collects every gap and logs them at its end.
const char* const kGapNames[kGapPhases] = {"between ticks", "tick (other)", "micro", "ai", "daily",
                                           "monthly", "yearly", "in-tick frame", "between-command frame"};
int gapPhase = kGapOutside;
LONGLONG gapSince, gapCharged[kGapPhases], lastPresent;
bool gapCollect;
struct LongGap {
    float ms;
    int32_t date, tick;
    float phaseMs[kGapPhases];
};
std::vector<float>* gaps;                   // ms, every gap in the run
std::vector<float>* inTickFrames;           // ms, every RenderFrame inside a tick
std::vector<float>* betweenCommandFrames;   // ms, every RenderFrame between commands
std::vector<LongGap>* longGaps;             // gaps over 20 ms
double gapRunPhaseMs[kGapPhases];           // the whole run, by phase
LONGLONG gapRunStart;

double TicksMs(LONGLONG t) {
    return 1e3 * static_cast<double>(t) / g_qpcFreq.QuadPart;
}

int __cdecl GapEnter(int phase) {
    LONGLONG now = Now();
    gapCharged[gapPhase] += now - gapSince;
    gapSince = now;
    int left = gapPhase;
    gapPhase = phase;
    return left;
}

void GapFrameDone(LONGLONG ticks, bool inTick) {
    if (gapCollect)
        (inTick ? inTickFrames : betweenCommandFrames)->push_back(static_cast<float>(TicksMs(ticks)));
}

void GapPresent() {
    if (GetCurrentThreadId() != g_mainThread)
        return;
    GapEnter(gapPhase); // charge up to now
    LONGLONG now = gapSince;
    if (gapCollect && lastPresent) {
        const float ms = static_cast<float>(TicksMs(now - lastPresent));
        gaps->push_back(ms);
        for (int i = 0; i < kGapPhases; ++i)
            gapRunPhaseMs[i] += TicksMs(gapCharged[i]);
        if (ms > 20.0f) {
            LongGap g{ms, 0, 0, {}};
            uint8_t* state = g_bench.gameState ? *g_bench.gameState : nullptr;
            if (state) {
                ReadInt(state + g_bench.stateDate, &g.date);
                ReadInt(state + g_bench.stateTick, &g.tick);
            }
            for (int i = 0; i < kGapPhases; ++i)
                g.phaseMs[i] = static_cast<float>(TicksMs(gapCharged[i]));
            longGaps->push_back(g);
        }
    }
    lastPresent = now;
    memset(gapCharged, 0, sizeof(gapCharged));
}

float Percentile(std::vector<float>& v, double p) {
    if (v.empty())
        return 0.0f;
    size_t k = static_cast<size_t>(p * (v.size() - 1) + 0.5);
    std::nth_element(v.begin(), v.begin() + k, v.end());
    return v[k];
}

void LogFrameTimes(const char* what, std::vector<float>& v) {
    if (v.empty())
        return;
    double sum = 0;
    for (float x : v)
        sum += x;
    float mx = *std::max_element(v.begin(), v.end());
    Log(LogLevel::Stats, "frame_gaps", "%s: %zu, %.2f ms avg, p50 %.2f, p95 %.2f, p99 %.2f, max %.1f ms", what,
        v.size(), sum / v.size(), Percentile(v, 0.5), Percentile(v, 0.95), Percentile(v, 0.99), mx);
}

void GapBench(bool start) {
    if (start) {
        gaps->clear();
        inTickFrames->clear();
        betweenCommandFrames->clear();
        longGaps->clear();
        memset(gapRunPhaseMs, 0, sizeof(gapRunPhaseMs));
        gapRunStart = Now();
        lastPresent = 0;
        gapCollect = true;
        return;
    }
    if (!gapCollect)
        return;
    gapCollect = false;
    const double seconds = TicksMs(Now() - gapRunStart) / 1e3;
    std::vector<float>& v = *gaps;
    if (v.empty()) {
        Log(LogLevel::Stats, "frame_gaps", "no presents in the run");
        return;
    }
    size_t over20 = 0, over33 = 0, over50 = 0, over100 = 0, over250 = 0;
    double longMs = 0;
    for (float x : v) {
        over20 += x > 20.0f;
        over33 += x > 33.3f;
        over50 += x > 50.0f;
        over100 += x > 100.0f;
        over250 += x > 250.0f;
        if (x > 33.3f)
            longMs += x;
    }
    const float mx = *std::max_element(v.begin(), v.end());
    Log(LogLevel::Stats, "frame_gaps",
        "%zu presents in %.1f s (%.1f per s); gap p50 %.2f ms, p90 %.2f, p95 %.2f, p99 %.2f, max %.1f; over 20 ms %zu, "
        "over 33 ms %zu (%.1f s, %.0f%% of the run), over 50 ms %zu, over 100 ms %zu, over 250 ms %zu",
        v.size(), seconds, v.size() / seconds, Percentile(v, 0.5), Percentile(v, 0.9), Percentile(v, 0.95),
        Percentile(v, 0.99), mx, over20, over33, longMs / 1e3, 100.0 * longMs / 1e3 / seconds, over50, over100,
        over250);
    double total = 0;
    for (double x : gapRunPhaseMs)
        total += x;
    std::string line;
    for (int i = 0; i < kGapPhases; ++i) {
        char part[96];
        sprintf_s(part, "%s%s %.0f ms (%.1f%%)", i ? ", " : "", kGapNames[i], gapRunPhaseMs[i],
                  total > 0 ? 100.0 * gapRunPhaseMs[i] / total : 0.0);
        line += part;
    }
    Log(LogLevel::Stats, "frame_gaps", "main thread between presents: %s", line.c_str());
    if (g_origFleetSerial)
        Log(LogLevel::Stats, "frame_gaps", "smooth_fleet_loop: %llu checks, %llu frames drawn (counted since start)",
            static_cast<unsigned long long>(g_fleetLoopChecks.load()),
            static_cast<unsigned long long>(g_fleetLoopFrames.load()));
    if (g_nextMonthPopJobs[0])
        Log(LogLevel::Stats, "frame_gaps", "smooth_monthly_update: %llu checks, %llu frames drawn (counted since start)",
            static_cast<unsigned long long>(g_monthChecks.load()), static_cast<unsigned long long>(g_monthFrames.load()));
    LogFrameTimes("RenderFrame inside ticks", *inTickFrames);
    LogFrameTimes("RenderFrame between commands", *betweenCommandFrames);
    // Gaps over 20 ms, by the phase that took most of the gap.
    struct ByPhase {
        size_t n = 0, over100 = 0;
        double ms = 0, max = 0, own = 0;
    } by[kGapPhases];
    double charged[kGapPhases] = {};
    for (const LongGap& g : *longGaps) {
        int top = 0;
        for (int i = 1; i < kGapPhases; ++i)
            if (g.phaseMs[i] > g.phaseMs[top])
                top = i;
        ByPhase& b = by[top];
        ++b.n;
        b.over100 += g.ms > 100.0f;
        b.ms += g.ms;
        b.own += g.phaseMs[top];
        b.max = (std::max)(b.max, static_cast<double>(g.ms));
        for (int i = 0; i < kGapPhases; ++i)
            charged[i] += g.phaseMs[i];
    }
    for (int i = 0; i < kGapPhases; ++i)
        if (by[i].n)
            Log(LogLevel::Stats, "frame_gaps",
                "  gaps over 20 ms mostly in %s: %zu (%zu over 100 ms), %.0f ms in all, %.0f ms of it in %s, max %.1f ms",
                kGapNames[i], by[i].n, by[i].over100, by[i].ms, by[i].own, kGapNames[i], by[i].max);
    line.clear();
    for (int i = 0; i < kGapPhases; ++i) {
        char part[80];
        sprintf_s(part, "%s%s %.0f", i ? ", " : "", kGapNames[i], charged[i]);
        line += part;
    }
    Log(LogLevel::Stats, "frame_gaps", "  inside gaps over 20 ms (ms): %s", line.c_str());
    std::vector<LongGap> top(*longGaps);
    std::sort(top.begin(), top.end(), [](const LongGap& a, const LongGap& b) { return a.ms > b.ms; });
    for (size_t k = 0; k < top.size() && k < 20; ++k) {
        const LongGap& g = top[k];
        line.clear();
        for (int i = 0; i < kGapPhases; ++i) {
            if (g.phaseMs[i] < 0.5f)
                continue;
            char part[64];
            sprintf_s(part, "%s%s %.1f", line.empty() ? "" : ", ", kGapNames[i], g.phaseMs[i]);
            line += part;
        }
        Log(LogLevel::Stats, "frame_gaps", "  longest %zu: %.1f ms, %s tick %d: %s", k + 1, g.ms,
            FormatDate(g.date).c_str(), g.tick, line.c_str());
    }
}

// HandleTurnTick's phase calls, redirected to these: each marks its phase around the original.
using PhaseFn = void(__fastcall*)(uint8_t*);
PhaseFn phaseFns[kGapPhases];
template <int P> void __fastcall PhaseHook(uint8_t* state) {
    int left = GapEnter(P);
    phaseFns[P](state);
    GapEnter(left);
}

void GapFrameDoneCb(bool inTick, int64_t ticks, void*) {
    GapFrameDone(ticks, inTick);
}

bool InstallGaps(std::string& error) {
    locate::TickPhaseCalls calls;
    if (!g_bench.turnTick || !RenderFrameHubReady()) {
        error = "the tick hooks are not installed";
        return false;
    }
    if (!locate::LocateTickPhases(g_bench, calls, error))
        return false;
    struct {
        uint8_t* call;
        int phase;
        void* hook;
    } sites[] = {{calls.micro, kGapMicro, reinterpret_cast<void*>(&PhaseHook<kGapMicro>)},
                 {calls.ai, kGapAI, reinterpret_cast<void*>(&PhaseHook<kGapAI>)},
                 {calls.daily, kGapDaily, reinterpret_cast<void*>(&PhaseHook<kGapDaily>)},
                 {calls.monthly, kGapMonthly, reinterpret_cast<void*>(&PhaseHook<kGapMonthly>)},
                 {calls.yearly, kGapYearly, reinterpret_cast<void*>(&PhaseHook<kGapYearly>)}};
    for (auto& s : sites)
        phaseFns[s.phase] = reinterpret_cast<PhaseFn>(locate::RelTarget(s.call + 1, s.call + 5));
    gaps = new std::vector<float>();
    inTickFrames = new std::vector<float>();
    betweenCommandFrames = new std::vector<float>();
    longGaps = new std::vector<LongGap>();
    gaps->reserve(1 << 16);
    gapSince = Now();
    for (auto& s : sites) {
        if (!RedirectCall(s.call, s.hook)) {
            error = "could not redirect a tick phase call";
            return false; // the ones already redirected only mark phases
        }
    }
    g_hubs.SubscribeRenderAfter("frame_probe", &GapFrameDoneCb);
    g_gapBench = &GapBench;
    g_gapEnter = &GapEnter;
    return true;
}

// Per button definition, for the summary's slowest entries. Main thread only.
struct DefStats {
    uint8_t* def;
    uint64_t calls;
    LONGLONG total, potential, allowed;
    std::unordered_set<uint8_t*>* buttons;
};
constexpr int kMaxDefs = 8192;
DefStats* defs;
int defCount;
DefStats* current;
bool inUpdate;

// [diagnostics] frame_probe_effect_tick=1: an upper bound for a cache of effect buttons, not a fix.
// A button whose potential was false is not updated again until the game's tick or date changes.
// That misses changes made between ticks (commands, console, events while paused).
bool skipHidden;
uint64_t skipped;
bool lastPotential;
struct Seen {
    int64_t when;
    bool hidden;
};
std::unordered_map<uint8_t*, Seen>* seen;

int64_t GameTick() {
    uint8_t* state = g_bench.gameState ? *g_bench.gameState : nullptr;
    int32_t date = 0, tick = 0;
    if (!state || !ReadInt(state + g_bench.stateDate, &date) || !ReadInt(state + g_bench.stateTick, &tick))
        return -1;
    return int64_t(date) * 16 + tick;
}

DefStats* Find(uint8_t* def) {
    for (int i = 0; i < defCount; ++i)
        if (defs[i].def == def)
            return &defs[i];
    if (defCount == kMaxDefs)
        return nullptr;
    defs[defCount] = {def, 0, 0, 0, 0, new std::unordered_set<uint8_t*>()};
    return &defs[defCount++];
}

void UpdateTimed(uint8_t* button);
void NoteButton(DefStats* d, uint8_t* button) {
    d->buttons->insert(button);
}

void __fastcall Update(uint8_t* button) {
    if (!skipHidden) {
        UpdateTimed(button);
        return;
    }
    int64_t now = GameTick();
    auto& entry = (*seen)[button];
    if (now >= 0 && entry.hidden && entry.when == now) {
        ++skipped;
        return;
    }
    lastPotential = true;
    UpdateTimed(button);
    entry = {now, !lastPotential};
}

void UpdateTimed(uint8_t* button) {
    uint8_t* def = nullptr;
    __try {
        def = At<uint8_t*>(button, defOffset);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    current = Find(def);
    inUpdate = true;
    LONGLONG start = devstats::Ticks();
    update(button);
    LONGLONG t = devstats::Ticks() - start;
    inUpdate = false;
    effectUpdate.Add(t);
    if (g_renderDepth)
        effectNested.Add(t);
    if (current) {
        ++current->calls;
        current->total += t;
        NoteButton(current, button);
    }
}

uint64_t __fastcall Potential(uint8_t* def, void* scope) {
    LONGLONG start = devstats::Ticks();
    uint64_t r = potential(def, scope);
    LONGLONG t = devstats::Ticks() - start;
    if (inUpdate) {
        lastPotential = (r & 0xff) != 0;
        effectPotential.Add(t);
        if (current)
            current->potential += t;
    }
    return r;
}

uint64_t __fastcall Allowed(uint8_t* def, void* scope) {
    LONGLONG start = devstats::Ticks();
    uint64_t r = allowed(def, scope);
    LONGLONG t = devstats::Ticks() - start;
    if (inUpdate) {
        effectAllowed.Add(t);
        if (current)
            current->allowed += t;
    }
    return r;
}

// Population tab. Marks come from stubs that save the argument registers, call the mark, and
// jump on to the original callee, so the native call sees its own stack.
using PopFn = void(__fastcall*)(uint8_t*);
PopFn popUpdate;
devstats::Timer popCollect[2], popSame[2], popRebuild[2];
bool inPop, popRebuilt;
LONGLONG popStart, popCollected;
uint64_t popEntries, popEvents;

void MarkCollected() {
    if (inPop && !popCollected)
        popCollected = devstats::Ticks();
}
void MarkRebuild() {
    if (inPop)
        popRebuilt = true;
}
void MarkEntry() {
    if (inPop)
        ++popEntries;
}

void PopUpdate(uint8_t* view, int click) {
    if (inPop) {
        popUpdate(view);
        return;
    }
    inPop = true;
    popRebuilt = false;
    popCollected = 0;
    uint64_t entries = popEntries;
    popStart = devstats::Ticks();
    popUpdate(view);
    LONGLONG end = devstats::Ticks();
    inPop = false;
    LONGLONG collected = popCollected ? popCollected : end;
    popCollect[click].Add(collected - popStart);
    (popRebuilt ? popRebuild : popSame)[click].Add(end - collected);
    // Rebuilds are rare: log each one, and the three updates after it.
    if (popRebuilt || popEvents) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        Log(LogLevel::Stats, "frame_probe", "population %s: collect %.1f us, %s %.1f us, %llu entries built",
            click ? "click" : "frame", 1e6 * (collected - popStart) / f.QuadPart,
            popRebuilt ? "rebuild" : "row update", 1e6 * (end - collected) / f.QuadPart, popEntries - entries);
        popEvents = popRebuilt ? 3 : popEvents - 1;
    }
}
void __fastcall PopFrame(uint8_t* view) {
    PopUpdate(view, 0);
}
void __fastcall PopClick(uint8_t* view) {
    PopUpdate(view, 1);
}

// Points the call at `call` (E8) at a stub that runs `mark()` and then jumps to the old target.
bool MarkCall(uint8_t* call, void (*mark)()) {
    if (call[0] != 0xE8)
        return false;
    uint8_t* target = locate::RelTarget(call + 1, call + 5);
    Code code;
    code.Put({0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x48, 0x83, 0xEC, 0x28}) // push rcx,rdx,r8,r9; sub rsp,28h
        .Put({0x48, 0xB8})
        .Put64(reinterpret_cast<uint64_t>(mark))                          // mov rax, mark
        .Put({0xFF, 0xD0})                                                 // call rax
        .Put({0x48, 0x83, 0xC4, 0x28, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59}) // add rsp,28h; pop r9,r8,rdx,rcx
        .JumpTo(target);
    uint8_t* stub = PlaceStub(code, call);
    int32_t rel;
    return stub && Rel32(call + 5, stub, &rel) && WriteCode(call + 1, &rel, sizeof(rel));
}

bool InstallPopulation(const locate::Image& img, std::string& error) {
    auto* hash = locate::FindOne(img, "population hash", kPopHash, error);
    auto* entry = locate::FindOne(img, "population entry", kPopEntry, error);
    auto* frame = locate::FindOne(img, "population frame caller", kPopFrame, error);
    auto* click = locate::FindOne(img, "population click caller", kPopClick, error);
    if (!hash || !entry || !frame || !click)
        return false;
    auto* fn = locate::FunctionStart(img, hash, true);
    auto* large = locate::FindWithin(hash + kSortSmall, 0x80, "population large sort", kPopSortLarge, error);
    if (!large || !fn || locate::FunctionStart(img, entry, true) != fn ||
        locate::RelTarget(frame + kPopFrameCall + 1, frame + kPopFrameCall + 5) != fn ||
        locate::RelTarget(click + kPopClickCall + 1, click + kPopClickCall + 5) != fn) {
        error = "population update pieces disagree";
        return false;
    }
    popUpdate = reinterpret_cast<PopFn>(fn);
    if (!MarkCall(hash + kHashChanged, &MarkCollected) || !MarkCall(hash + kHashSame, &MarkCollected) ||
        !MarkCall(hash + kSortSmall, &MarkRebuild) || !MarkCall(large + 9, &MarkRebuild) ||
        !MarkCall(entry + kPopEntryCall, &MarkEntry) || !RedirectCall(frame + kPopFrameCall, &PopFrame) ||
        !RedirectCall(click + kPopClickCall, &PopClick)) {
        error = "could not redirect a population call";
        return false;
    }
    return true;
}

// The button definition's key: a CString at +0x20 (data or pointer), size at +0x30, capacity +0x38.
void DefName(uint8_t* def, char (&out)[128]) {
    out[0] = 0;
    __try {
        size_t size = At<size_t>(def, 0x30), cap = At<size_t>(def, 0x38);
        const char* text = cap > 0xF ? At<const char*>(def, 0x20) : reinterpret_cast<const char*>(def + 0x20);
        if (size < sizeof(out)) {
            memcpy(out, text, size);
            out[size] = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        strcpy_s(out, "?");
    }
}

int ButtonCount() {
    __try {
        return *effectCount;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// An indirect `call [rax+disp32]` (FF 90) becomes `call stub; nop`, the stub jumping to `hook`.
bool RedirectVirtualCall(uint8_t* call, const void* hook, size_t* slot) {
    if (call[0] != 0xFF || call[1] != 0x90)
        return false;
    *slot = static_cast<uint32_t>(locate::Disp32(call + 2));
    Code code;
    code.JumpTo(hook);
    uint8_t* stub = PlaceStub(code, call);
    int32_t rel;
    if (!stub || !Rel32(call + 5, stub, &rel))
        return false;
    uint8_t patch[6] = {0xE8, 0, 0, 0, 0, 0x90};
    memcpy(patch + 1, &rel, 4);
    return WriteCode(call, patch, sizeof(patch));
}

bool Install(const locate::Image& img, std::string& error) {
    // The Finish/Execute timing is optional: its pattern predates 4.6.1's present wrapper.
    std::string finishError;
    auto* finish = locate::FindOne(img, "present wrapper finish", kFinish, finishError);
    auto* clear = locate::FindOne(img, "post-present ClearState", kClear, error);
    auto* loop = locate::FindOne(img, "effect button frame loop", kEffectLoop, error);
    auto* checks = locate::FindOne(img, "effect button checks", kEffectChecks, error);
    if (!clear || !loop || !checks)
        return false;
    auto* updateFn = locate::RelTarget(loop + kEffectUpdate + 1, loop + kEffectUpdate + 5);
    if (locate::FunctionStart(img, checks, true) != updateFn) {
        error = "effect button checks are outside the update the frame loop calls";
        return false;
    }
    defOffset = static_cast<uint32_t>(locate::Disp32(checks + kEffectDef));
    effectCount = reinterpret_cast<int*>(locate::RelTarget(loop + kEffectCount, loop + 7));
    update = reinterpret_cast<UpdateFn>(updateFn);
    potential = reinterpret_cast<CheckFn>(locate::RelTarget(checks + kPotentialCall + 1, checks + kPotentialCall + 5));
    allowed = reinterpret_cast<CheckFn>(locate::RelTarget(checks + kAllowedCall + 1, checks + kAllowedCall + 5));
    if (finish) {
        listOffset = static_cast<uint32_t>(locate::Disp32(finish + kFinishList));
        flagOffset = static_cast<uint32_t>(locate::Disp32(finish + kFinishFlag));
        if (!RedirectVirtualCall(finish + kFinishCall, &Finish, &finishSlot) ||
            !RedirectVirtualCall(finish + kExecuteCall, &Execute, &executeSlot)) {
            error = "could not redirect the present wrapper's Finish";
            return false;
        }
    } else {
        Log(LogLevel::Info, "frame_probe", "%s; command list timing is off", finishError.c_str());
    }
    if (!RedirectVirtualCall(clear + kClearCall, &Clear, &clearSlot) ||
        !RedirectCall(loop + kEffectUpdate, &Update) || !RedirectCall(checks + kPotentialCall, &Potential) ||
        !RedirectCall(checks + kAllowedCall, &Allowed)) {
        error = "could not redirect a probed call";
        return false;
    }
    return true;
}

void LogStats() {
    auto fe = finishExecuted.Take(), fd = finishDiscarded.Take(), ex = execute.Take();
    auto ci = clearImmediate.Take(), cd = clearDeferred.Take();
    // One immediate ClearState per present.
    double frames = ci.calls ? static_cast<double>(ci.calls) : 1.0;
    Log(LogLevel::Stats, "frame_probe",
        "%llu presents, %d deferred contexts; finish executed %llu (%.3f ms, %.1f us avg, max %.0f), "
        "discarded %llu (%.3f ms, %.1f us avg, max %.0f); execute %.3f ms; clear immediate %.3f ms, "
        "deferred %llu (%.3f ms); per present: finish %.1f us, execute %.1f us, deferred clear %.1f us",
        ci.calls, deferredSeen, fe.calls, fe.ms, fe.AvgUs(), fe.maxUs, fd.calls, fd.ms, fd.AvgUs(), fd.maxUs,
        ex.ms, ci.ms, cd.calls, cd.ms, 1e3 * (fe.ms + fd.ms) / frames, 1e3 * ex.ms / frames, 1e3 * cd.ms / frames);
    auto up = effectUpdate.Take(), po = effectPotential.Take(), al = effectAllowed.Take(), en = effectNested.Take();
    int buttons = ButtonCount();
    Log(LogLevel::Stats, "frame_probe",
        "effect buttons: %d registered, %llu updates (%.1f per present), %.3f ms (%.1f us avg, max %.0f); "
        "potential %.3f ms, allowed %.3f ms, rest %.3f ms; per present %.1f us; in RenderFrame %llu updates, %.3f ms",
        buttons, up.calls, up.calls / frames, up.ms, up.AvgUs(), up.maxUs, po.ms, al.ms, up.ms - po.ms - al.ms,
        1e3 * up.ms / frames, en.calls, en.ms);
    if (skipHidden) {
        Log(LogLevel::Stats, "frame_probe", "effect buttons: %llu hidden updates skipped", skipped);
        skipped = 0;
    }
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    // Grouped by name with digit runs as '#': calls, time, definitions and distinct buttons.
    struct Group {
        uint64_t calls = 0, defs = 0, buttons = 0;
        LONGLONG total = 0, potential = 0;
    };
    std::unordered_map<std::string, Group> groups;
    for (int i = 0; i < defCount; ++i) {
        DefStats& d = defs[i];
        if (!d.calls)
            continue;
        char name[128] = "?";
        if (d.def)
            DefName(d.def, name);
        std::string key;
        for (const char* c = name; *c; ++c)
            if (*c < '0' || *c > '9')
                key += *c;
            else if (key.empty() || key.back() != '#')
                key += '#';
        Group& g = groups[key];
        g.calls += d.calls;
        g.total += d.total;
        g.potential += d.potential;
        g.defs += 1;
        g.buttons += d.buttons->size();
    }
    std::vector<std::pair<std::string, Group>> sorted(groups.begin(), groups.end());
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second.total > b.second.total; });
    for (size_t i = 0; i < sorted.size() && i < 15; ++i) {
        const Group& g = sorted[i].second;
        Log(LogLevel::Stats, "frame_probe", "  %s: %llu defs, %llu buttons, %llu updates (%.1f per present), %.3f ms (potential %.3f)",
            sorted[i].first.c_str(), g.defs, g.buttons, g.calls, g.calls / frames, 1e3 * g.total / f.QuadPart,
            1e3 * g.potential / f.QuadPart);
    }
    for (int i = 0; i < defCount; ++i) {
        defs[i].calls = 0;
        defs[i].total = defs[i].potential = defs[i].allowed = 0;
        defs[i].buttons->clear();
    }
    for (int c = 0; c < 2; ++c) {
        auto co = popCollect[c].Take(), sa = popSame[c].Take(), re = popRebuild[c].Take();
        if (co.calls)
            Log(LogLevel::Stats, "frame_probe",
                "population %s: %llu updates; collect %.3f ms (%.1f us avg, max %.0f); same IDs %llu, row update "
                "%.3f ms (%.1f us avg, max %.0f); rebuilds %llu, %.3f ms (%.1f us avg, max %.0f)",
                c ? "click" : "frame", co.calls, co.ms, co.AvgUs(), co.maxUs, sa.calls, sa.ms, sa.AvgUs(), sa.maxUs,
                re.calls, re.ms, re.AvgUs(), re.maxUs);
    }
}
#endif
} // namespace frameprobe

void InstallFrameProbe(HMODULE self, const locate::Image& img) {
    if (!IniOnLogged(self, "diagnostics", "frame_probe", false, "frame_probe"))
        return;
#ifdef SEF_DEV_STATS
    std::string error;
    const bool presentHook = frameprobe::Install(img, error);
    if (!presentHook)
        Log(LogLevel::Error, "frame_probe", "%s", error.c_str());
    else if (!frameprobe::InstallPopulation(img, error))
        Log(LogLevel::Error, "frame_probe", "population: %s", error.c_str());
    else
        Log(LogLevel::Info, "frame_probe", "installed");
    if (presentHook) {
        if (frameprobe::InstallGaps(error))
            Log(LogLevel::Info, "frame_probe", "present gaps: installed; logged when a sef_bench run ends");
        else
            Log(LogLevel::Error, "frame_probe", "present gaps: %s", error.c_str());
    }
    frameprobe::defs = new frameprobe::DefStats[frameprobe::kMaxDefs];
    if (frameprobe::update &&
        IniOnLogged(self, "diagnostics", "frame_probe_effect_tick", false, "frame_probe")) {
        frameprobe::seen = new std::unordered_map<uint8_t*, frameprobe::Seen>();
        frameprobe::skipHidden = true;
        Log(LogLevel::Info, "frame_probe", "effect tick: hidden buttons wait for the next tick");
    }
#else
    (void)img;
    Log(LogLevel::Info, "frame_probe", "needs a dev build");
#endif
}
