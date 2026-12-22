// [diagnostics] modifier_rebuild_causes (off by default; any build): where the modifier graph's
// rebuilds come from. Four probe hooks, none of which changes what the game does:
//   - MarkNodeAsInvalid: every node marked for the next flush, by node type;
//   - InvalidateChildren, at the outermost call on a thread: a cascade root, by node type and the
//     game code that started it (through Invalidate: Invalidate's own caller), with the number of
//     nodes it marked; a large one also records the event running and four game frames;
//   - CModifierNodeManager::Update: each flush that finds work, timed, charged to the innermost
//     running event, else to the three game frames above it;
//   - CEvent::PerformImmediate: the running events, per thread.
// Every modifier_rebuild_causes_days game days, the log gets the flushes, their causes, the marks by
// node type and the largest roots of those days. See re/modifier_rebuild_causes.md. Included by
// dllmain.cpp, after modifiercascade_runtime.inl (its hook on InvalidateChildren needs the return
// address too, so with modifier_cascade_gate on, roots are not attributed).

rebuildcauses::Locations g_rc;
using RcInvChildFn = void(__fastcall*)(void* node, uint32_t mask);
using RcMarkFn = void(__fastcall*)(void* mgr, uint32_t id, uint32_t type);
using RcUpdateFn = void(__fastcall*)(uint8_t* mgr);
using RcPerformFn = void(__fastcall*)(void* event, uint64_t a, uint64_t b, uint64_t c);
RcInvChildFn g_rcNextInvChild = nullptr;
RcMarkFn g_rcNextMark = nullptr;
RcUpdateFn g_rcNextUpdate = nullptr;
RcPerformFn g_rcNextPerform = nullptr;
bool g_rcOn = false, g_rcRoots = false, g_rcFrom460 = false;
uintptr_t g_rcImageBegin = 0, g_rcImageEnd = 0;
int g_rcDays = 30, g_rcDayCount = 0;
uint64_t g_rcDetail = 64;
double g_rcMsPerTick = 0;

constexpr int kRcEventDepth = 16;
constexpr int kRcRootCells = 2048;

struct RcThread {
    rebuildcauses::Table<kRcRootCells> roots;
    std::atomic<uint64_t> types[rebuildcauses::kTypes] = {};
    uint64_t marks = 0;   // this thread's marks so far (owner only)
    uint64_t lastKey = 0; // the root this thread finished last; Invalidate marks its node after it
    int depth = 0;        // InvalidateChildren nesting
    int eventDepth = 0;
    void* events[kRcEventDepth] = {};
};

thread_local RcThread* t_rc = nullptr;
SRWLOCK g_rcLock = SRWLOCK_INIT;
std::vector<RcThread*> g_rcThreads;                                   // under g_rcLock; never freed
std::unordered_map<std::string, rebuildcauses::Total> g_rcFlushes;    // under g_rcLock
std::unordered_map<std::string, rebuildcauses::Total> g_rcBigRoots;   // under g_rcLock
std::atomic<uint64_t> g_rcMarksSinceFlush{0}, g_rcIdle{0}, g_rcThreadsLost{0};

// Last report's totals, for the window (report thread only).
std::unordered_map<std::string, rebuildcauses::Total> g_rcPrevFlushes, g_rcPrevBig;
std::unordered_map<uint64_t, rebuildcauses::Total> g_rcPrevRoots, g_rcPrevTypes;
uint64_t g_rcPrevIdle = 0;

RcThread* RcThreadData() {
    if (RcThread* t = t_rc)
        return t;
    auto* t = new (std::nothrow) RcThread();
    if (!t) {
        g_rcThreadsLost.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    AcquireSRWLockExclusive(&g_rcLock);
    g_rcThreads.push_back(t);
    ReleaseSRWLockExclusive(&g_rcLock);
    t_rc = t;
    return t;
}

inline uint32_t RcRva(uintptr_t a) {
    return a >= g_rcImageBegin && a < g_rcImageEnd ? static_cast<uint32_t>(a - g_rcImageBegin) : 0;
}

// The node's type: Invalidate passes [[node]+8] to MarkNodeAsInvalid.
uint32_t RcNodeType(const void* node) {
    __try {
        const uint8_t* desc = *static_cast<const uint8_t* const*>(node);
        return *reinterpret_cast<const uint32_t*>(desc + 8);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0xFFFF;
    }
}

bool RcEventId(const void* event, char* out, size_t cap) {
    __try {
        const uint8_t* s = static_cast<const uint8_t*>(event) + rebuildcauses::kEventId;
        const uint64_t size = *reinterpret_cast<const uint64_t*>(s + 0x20);
        const uint64_t capacity = *reinterpret_cast<const uint64_t*>(s + 0x28);
        if (size == 0 || size >= cap)
            return false;
        const char* text = capacity > 0xF ? *reinterpret_cast<const char* const*>(s + 0x10)
                                          : reinterpret_cast<const char*>(s + 0x10);
        return rebuildcauses::CleanId(text, static_cast<size_t>(size), out, cap);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The innermost running event's id on this thread, or "" outside events.
void RcCurrentEvent(const RcThread* t, char* out, size_t cap) {
    out[0] = 0;
    if (!t || t->eventDepth <= 0)
        return;
    const int i = (std::min)(t->eventDepth, kRcEventDepth) - 1;
    if (!RcEventId(t->events[i], out, cap))
        snprintf(out, cap, "?");
}

// Up to `max` return addresses inside the game's image, innermost first (our own frames and hook
// trampolines are outside it).
int RcGameFrames(uint32_t* rvas, int max) {
    void* frames[40];
    const USHORT n = RtlCaptureStackBackTrace(0, 40, frames, nullptr);
    int k = 0;
    for (USHORT i = 0; i < n && k < max; ++i)
        if (const uint32_t rva = RcRva(reinterpret_cast<uintptr_t>(frames[i])))
            rvas[k++] = rva;
    return k;
}

void RcBigRoot(const RcThread* t, uint32_t type, uint64_t nodes) {
    char ev[64];
    RcCurrentEvent(t, ev, sizeof ev);
    uint32_t rvas[4];
    const int n = RcGameFrames(rvas, 4);
    char head[96];
    snprintf(head, sizeof head, "%s%s%s: ", rebuildcauses::TypeName(type, g_rcFrom460), ev[0] ? ", event " : "",
             ev);
    std::string key = head + rebuildcauses::Chain(rvas, n);
    AcquireSRWLockExclusive(&g_rcLock);
    auto& x = g_rcBigRoots[key];
    ++x.count;
    x.nodes += nodes;
    ReleaseSRWLockExclusive(&g_rcLock);
}

void RcRoot(RcThread* t, const void* node, uintptr_t caller, uint64_t nodes) {
    const uint32_t type = RcNodeType(node);
    const uint64_t key = rebuildcauses::RootKey(type, RcRva(caller));
    t->roots.Add(key, 1, nodes);
    t->lastKey = key;
    if (nodes >= g_rcDetail)
        RcBigRoot(t, type, nodes);
}

__declspec(noinline) void __fastcall RcInvChildHook(void* node, uint32_t mask) {
    RcThread* t = RcThreadData();
    if (!t || t->depth++ > 0) {
        g_rcNextInvChild(node, mask);
        if (t)
            --t->depth;
        return;
    }
    const auto* slot = static_cast<const uint8_t*>(_AddressOfReturnAddress());
    uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    if (caller == reinterpret_cast<uintptr_t>(g_rc.childReturn)) // a root through Invalidate: its caller
        caller = *reinterpret_cast<const uintptr_t*>(slot + rebuildcauses::kInvalidateCallerSlot);
    const uint64_t before = t->marks;
    g_rcNextInvChild(node, mask);
    --t->depth;
    RcRoot(t, node, caller, t->marks - before);
}

__declspec(noinline) void __fastcall RcMarkHook(void* mgr, uint32_t id, uint32_t type) {
    const uintptr_t ret = reinterpret_cast<uintptr_t>(_ReturnAddress());
    g_rcNextMark(mgr, id, type);
    g_rcMarksSinceFlush.fetch_add(1, std::memory_order_relaxed);
    RcThread* t = RcThreadData();
    if (!t)
        return;
    ++t->marks;
    rebuildcauses::Table<kRcRootCells>::Bump(t->types[type < rebuildcauses::kTypes ? type : rebuildcauses::kTypes - 1],
                                             1);
    if (!g_rcRoots || t->depth > 0)
        return;
    if (ret == reinterpret_cast<uintptr_t>(g_rc.markReturn)) {
        if (t->lastKey) // Invalidate marking the root's own node, after its children
            t->roots.Add(t->lastKey, 0, 1);
        t->lastKey = 0; // once: an Invalidate that skipped InvalidateChildren must not inherit it
    } else { // a node marked on its own, without a cascade
        t->roots.Add(rebuildcauses::RootKey(type, RcRva(ret)), 1, 1);
    }
}

bool RcWillFlush(const uint8_t* mgr) {
    __try {
        return mgr[g_rc.disabled] == 0 && mgr[g_rc.busy] == 0 && mgr[g_rc.dirty] != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void RcFlush(int64_t ticks, uint64_t marks) {
    char ev[64];
    RcCurrentEvent(t_rc, ev, sizeof ev);
    std::string key;
    if (ev[0]) {
        key = std::string("event ") + ev;
    } else {
        uint32_t rvas[3];
        key = "code " + rebuildcauses::Chain(rvas, RcGameFrames(rvas, 3));
    }
    AcquireSRWLockExclusive(&g_rcLock);
    auto& x = g_rcFlushes[key];
    ++x.count;
    x.nodes += marks;
    x.ms += static_cast<double>(ticks) * g_rcMsPerTick;
    ReleaseSRWLockExclusive(&g_rcLock);
}

__declspec(noinline) void __fastcall RcUpdateHook(uint8_t* mgr) {
    if (!RcWillFlush(mgr)) {
        g_rcIdle.fetch_add(1, std::memory_order_relaxed);
        g_rcNextUpdate(mgr);
        return;
    }
    const uint64_t marks = g_rcMarksSinceFlush.exchange(0, std::memory_order_relaxed);
    LARGE_INTEGER a, b;
    QueryPerformanceCounter(&a);
    g_rcNextUpdate(mgr);
    QueryPerformanceCounter(&b);
    RcFlush(b.QuadPart - a.QuadPart, marks);
}

__declspec(noinline) void __fastcall RcPerformHook(void* event, uint64_t a, uint64_t b, uint64_t c) {
    RcThread* t = RcThreadData();
    if (t) {
        if (t->eventDepth < kRcEventDepth)
            t->events[t->eventDepth] = event;
        ++t->eventDepth;
    }
    g_rcNextPerform(event, a, b, c);
    if (t)
        --t->eventDepth;
}

void RcReport() {
    using rebuildcauses::By;
    using rebuildcauses::Short;
    using rebuildcauses::Total;
    std::unordered_map<std::string, Total> flushes, big;
    std::unordered_map<uint64_t, Total> roots, types;
    uint64_t lost = 0;
    AcquireSRWLockShared(&g_rcLock);
    flushes = g_rcFlushes;
    big = g_rcBigRoots;
    for (const RcThread* t : g_rcThreads) {
        rebuildcauses::Collect(t->roots, roots);
        lost += t->roots.lostCount.load(std::memory_order_relaxed);
        for (int i = 0; i < rebuildcauses::kTypes; ++i)
            if (const uint64_t n = t->types[i].load(std::memory_order_relaxed))
                types[static_cast<uint64_t>(i)].nodes += n;
    }
    ReleaseSRWLockShared(&g_rcLock);

    auto fw = rebuildcauses::Window(flushes, g_rcPrevFlushes);
    auto bw = rebuildcauses::Window(big, g_rcPrevBig);
    auto rw = rebuildcauses::Window(roots, g_rcPrevRoots);
    auto tw = rebuildcauses::Window(types, g_rcPrevTypes);
    const uint64_t idleNow = g_rcIdle.load(std::memory_order_relaxed), idle = idleNow - g_rcPrevIdle;
    g_rcPrevIdle = idleNow;

    Total all;
    for (const auto& [k, x] : fw)
        all += x;
    uint64_t marks = 0;
    for (const auto& [k, x] : tw)
        marks += x.nodes;
    Log(LogLevel::Info, "rebuild_causes",
        "days %d-%d: %llu flushes, %.1f ms (%.2f ms a day), %s marks; %llu Update calls found nothing to do%s",
        g_rcDayCount - g_rcDays + 1, g_rcDayCount, all.count, all.ms, all.ms / g_rcDays, Short(marks).c_str(), idle,
        lost ? " (some roots did not fit a thread's table)" : "");

    rebuildcauses::Top(fw, By::Ms, 15);
    for (const auto& [k, x] : fw)
        Log(LogLevel::Info, "rebuild_causes", "  flush %s: %llu, %.1f ms (%.2f each), %s marks", k.c_str(), x.count,
            x.ms, x.count ? x.ms / x.count : 0.0, Short(x.nodes).c_str());

    rebuildcauses::Top(tw, By::Nodes, 16);
    std::string line;
    char buf[48];
    for (const auto& [k, x] : tw) {
        snprintf(buf, sizeof buf, " %s %s,", rebuildcauses::TypeName(static_cast<uint32_t>(k), g_rcFrom460),
                 Short(x.nodes).c_str());
        line += buf;
    }
    if (!line.empty())
        line.pop_back();
    Log(LogLevel::Info, "rebuild_causes", "  marks by node type:%s", line.c_str());

    if (!g_rcRoots)
        return;
    rebuildcauses::Top(rw, By::Nodes, 15);
    for (const auto& [k, x] : rw)
        Log(LogLevel::Info, "rebuild_causes", "  root %s from +%X: %llu cascades, %s marks (%.1f each)",
            rebuildcauses::TypeName(rebuildcauses::KeyType(k), g_rcFrom460), rebuildcauses::KeyRva(k), x.count,
            Short(x.nodes).c_str(),
            x.count ? static_cast<double>(x.nodes) / x.count : 0.0);
    rebuildcauses::Top(bw, By::Nodes, 12);
    for (const auto& [k, x] : bw)
        Log(LogLevel::Info, "rebuild_causes", "  cascade of %llu+ marks, %s: %llu times, %s marks", g_rcDetail,
            k.c_str(), x.count, Short(x.nodes).c_str());
}

void RcAfterNewDay(uint8_t*, int32_t, void*) {
    if (++g_rcDayCount % g_rcDays == 0)
        RcReport();
}

void InstallRebuildCauses(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "diagnostics", "modifier_rebuild_causes", false))
        return;
    g_rcDays = (std::max)(1, (std::min)(IniInt(self, "diagnostics", "modifier_rebuild_causes_days", 30), 360));
    g_rcDetail = static_cast<uint64_t>((std::max)(1, IniInt(self, "diagnostics", "modifier_rebuild_causes_detail", 64)));
    std::string error;
    if (!rebuildcauses::Locate(img, g_rc, error)) {
        Log(LogLevel::Error, "rebuild_causes", "%s; off", error.c_str());
        return;
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(img.base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(img.base + dos->e_lfanew);
    g_rcImageBegin = reinterpret_cast<uintptr_t>(img.base);
    g_rcImageEnd = g_rcImageBegin + nt->OptionalHeader.SizeOfImage;
    g_rcFrom460 = locate::IsLoadRequestBuild(img);
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    g_rcMsPerTick = 1000.0 / static_cast<double>(f.QuadPart);

    const uint32_t gid = g_hooks.BeginGroup("rebuild_causes");
    bool ok = RegisterJumpHook("rebuild_causes", g_rc.update, rebuildcauses::kUpdateStolen,
                               reinterpret_cast<void*>(&RcUpdateHook), reinterpret_cast<void**>(&g_rcNextUpdate),
                               hooks::Role::Probe, hooks::kFlagNone, 0, gid) &&
              RegisterJumpHook("rebuild_causes", g_rc.performImmediate, rebuildcauses::kPerformImmediateStolen,
                               reinterpret_cast<void*>(&RcPerformHook), reinterpret_cast<void**>(&g_rcNextPerform),
                               hooks::Role::Probe, hooks::kFlagNone, 0, gid) &&
              RegisterJumpHook("rebuild_causes", g_rc.markInvalid, locate::kAddInvalidStolenBytes,
                               reinterpret_cast<void*>(&RcMarkHook), reinterpret_cast<void**>(&g_rcNextMark),
                               hooks::Role::Probe, hooks::kFlagNeedsReturnAddress, 0, gid);
    // modifier_cascade_gate's InvalidateChildren hook must see the game's caller, as ours would.
    g_rcRoots = ok && !g_modCascadeOn;
    if (g_rcRoots)
        ok = RegisterJumpHook("rebuild_causes", g_rc.invalidateChildren + locate::kInvChildHookOffset,
                              locate::kInvChildStolenBytes, reinterpret_cast<void*>(&RcInvChildHook),
                              reinterpret_cast<void**>(&g_rcNextInvChild), hooks::Role::Probe,
                              hooks::kFlagNeedsReturnAddress, 0, gid);
    if (!ok) {
        g_hooks.AbortGroup(gid);
        g_rcRoots = false;
        Log(LogLevel::Error, "rebuild_causes", "failed to install hooks; off");
        return;
    }
    g_hubs.SubscribeAfterNewDay("rebuild_causes", &RcAfterNewDay);
    g_rcOn = true;
    Log(LogLevel::Info, "rebuild_causes",
        "on: a report every %d days; Update +%llX (flags +%X/+%X/+%X), Invalidate +%llX, PerformImmediate +%llX%s",
        g_rcDays, Rva(g_rc.update), g_rc.disabled, g_rc.busy, g_rc.dirty, Rva(g_rc.invalidate),
        Rva(g_rc.performImmediate),
        g_rcRoots ? "" : "; cascade roots not attributed while modifier_cascade_gate is on");
}
