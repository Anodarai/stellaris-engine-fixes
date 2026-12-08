// Unit tests for src/core/hooks.h (role-ordered hook chains, two-phase batching, conflict checks,
// transactional groups) and src/core/hubs.h (typed lifecycle hubs, console commands, SEH fault isolation).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/core/hooks.h"
#include "../src/core/hubs.h"

namespace {

int g_failures = 0;

#define EXPECT(cond)                                                                                                   \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            ++g_failures;                                                                                              \
            printf("FAIL line %d: %s\n", __LINE__, #cond);                                                             \
        }                                                                                                              \
    } while (0)

// ---- Mock backend for hooks::Registry --------------------------------------------------------

struct MockTargetState {
    hooks::Kind kind = hooks::Kind::Jump;
    uint8_t* target = nullptr;
    size_t size = 0;
    void* head = nullptr;
    void* original = nullptr;
    void* aux = nullptr;
    bool removed = false;
};

struct MockBackendState {
    std::vector<MockTargetState> targets;
    int installCalls = 0;
    int setHeadCalls = 0;
    int removeCalls = 0;
    bool failNextInstall = false;
    void* failTarget = nullptr;
};

using ChainFn = int (*)(int);

int OriginalImpl(int x) { return x + 1; }
int AltOriginalImpl(int x) { return x + 100; }

void* MockInstall(hooks::Kind kind, uint8_t* target, size_t size, const uint8_t* expected, void* initialHead,
                  void* prebuiltOriginal, void** auxOut, void* ctx) {
    (void)expected;
    auto* s = static_cast<MockBackendState*>(ctx);
    ++s->installCalls;
    if (s->failNextInstall || (s->failTarget && s->failTarget == target)) {
        s->failNextInstall = false;
        return nullptr;
    }
    void* orig = prebuiltOriginal ? prebuiltOriginal : reinterpret_cast<void*>(&OriginalImpl);
    void* aux = reinterpret_cast<void*>(0x1234);
    if (auxOut)
        *auxOut = aux;
    s->targets.push_back({kind, target, size, initialHead, orig, aux, false});
    return orig;
}

bool MockSetHead(hooks::Kind kind, uint8_t* target, void* aux, void* newHead, void* ctx) {
    (void)aux;
    auto* s = static_cast<MockBackendState*>(ctx);
    ++s->setHeadCalls;
    for (auto& t : s->targets) {
        if (!t.removed && t.kind == kind && t.target == target) {
            t.head = newHead;
            return true;
        }
    }
    return false;
}

bool MockRemove(hooks::Kind kind, uint8_t* target, size_t size, void* original, void* aux, void* ctx) {
    (void)size;
    (void)original;
    (void)aux;
    auto* s = static_cast<MockBackendState*>(ctx);
    ++s->removeCalls;
    for (auto& t : s->targets) {
        if (!t.removed && t.kind == kind && t.target == target) {
            t.removed = true;
            return true;
        }
    }
    return false;
}

hooks::Backend MakeBackend(MockBackendState& state) {
    return {&MockInstall, &MockSetHead, &MockRemove, nullptr, &state};
}

void* CurrentHead(const MockBackendState& s, hooks::Kind kind, uint8_t* target) {
    for (auto it = s.targets.rbegin(); it != s.targets.rend(); ++it) {
        if (!it->removed && it->kind == kind && it->target == target)
            return it->head;
    }
    return nullptr;
}

// ---- Chained test detours --------------------------------------------------------------------

std::vector<std::string> g_trace;
bool g_filterBlock = false;
ChainFn g_nextProbe = nullptr;
ChainFn g_nextFilter = nullptr;
ChainFn g_nextAroundA = nullptr;
ChainFn g_nextAroundB = nullptr;
ChainFn g_nextReplace = nullptr;

int ProbeDetour(int x) {
    g_trace.push_back("probe");
    return g_nextProbe(x);
}
int FilterDetour(int x) {
    g_trace.push_back("filter");
    if (g_filterBlock)
        return -999;
    return g_nextFilter(x);
}
int AroundADetour(int x) {
    g_trace.push_back("aroundA_enter");
    int r = g_nextAroundA(x + 10);
    g_trace.push_back("aroundA_exit");
    return r;
}
int AroundBDetour(int x) {
    g_trace.push_back("aroundB_enter");
    int r = g_nextAroundB(x * 2);
    g_trace.push_back("aroundB_exit");
    return r;
}
int ReplaceDetour(int x) {
    g_trace.push_back("replace");
    (void)g_nextReplace;
    return x + 50;
}
int DirectOriginalDetour(int x) {
    g_trace.push_back("direct");
    return OriginalImpl(x);
}

void TestRoleOrderingAndModes() {
    uint8_t dummyCode[64]{};

    for (int mode = 0; mode < 2; ++mode) {
        const bool batch = (mode == 1);
        for (int order = 0; order < 2; ++order) {
            MockBackendState backend;
            hooks::Registry reg;
            reg.SetBackend(MakeBackend(backend));
            if (batch)
                reg.BeginBatch();

            g_nextProbe = g_nextFilter = g_nextAroundA = g_nextAroundB = g_nextReplace = nullptr;

            auto addProbe = [&]() {
                return reg.Add({hooks::Kind::Jump, dummyCode, 14, reinterpret_cast<void*>(&ProbeDetour),
                                reinterpret_cast<void**>(&g_nextProbe), nullptr, nullptr, hooks::Role::Probe, 0,
                                hooks::kFlagNone, "probe", 0});
            };
            auto addFilter = [&]() {
                return reg.Add({hooks::Kind::Jump, dummyCode, 14, reinterpret_cast<void*>(&FilterDetour),
                                reinterpret_cast<void**>(&g_nextFilter), nullptr, nullptr, hooks::Role::Filter, 0,
                                hooks::kFlagNone, "filter", 0});
            };
            auto addAroundA = [&]() {
                return reg.Add({hooks::Kind::Jump, dummyCode, 14, reinterpret_cast<void*>(&AroundADetour),
                                reinterpret_cast<void**>(&g_nextAroundA), nullptr, nullptr, hooks::Role::Around, -5,
                                hooks::kFlagNone, "aroundA", 0});
            };
            auto addAroundB = [&]() {
                return reg.Add({hooks::Kind::Jump, dummyCode, 14, reinterpret_cast<void*>(&AroundBDetour),
                                reinterpret_cast<void**>(&g_nextAroundB), nullptr, nullptr, hooks::Role::Around, 5,
                                hooks::kFlagNone, "aroundB", 0});
            };
            auto addReplace = [&]() {
                return reg.Add({hooks::Kind::Jump, dummyCode, 14, reinterpret_cast<void*>(&ReplaceDetour),
                                reinterpret_cast<void**>(&g_nextReplace), nullptr, nullptr, hooks::Role::Replace, 0,
                                hooks::kFlagNone, "replace", 0});
            };

            if (order == 0) {
                EXPECT(addProbe() && addFilter() && addAroundA() && addAroundB() && addReplace());
            } else {
                EXPECT(addReplace() && addAroundB() && addAroundA() && addFilter() && addProbe());
            }

            if (batch) {
                EXPECT(backend.installCalls == 0);
                EXPECT(reg.CommitBatch());
                EXPECT(backend.installCalls == 1);
                EXPECT(backend.setHeadCalls == 0);
            } else {
                EXPECT(backend.installCalls == 1);
            }

            auto head = reinterpret_cast<ChainFn>(CurrentHead(backend, hooks::Kind::Jump, dummyCode));
            EXPECT(head == &ProbeDetour);
            g_trace.clear();
            g_filterBlock = false;
            int val = head(3);
            // (3 + 10) * 2 + 50 = 76
            EXPECT(val == 76);
            std::vector<std::string> expected{"probe", "filter", "aroundA_enter", "aroundB_enter", "replace",
                                              "aroundB_exit", "aroundA_exit"};
            EXPECT(g_trace == expected);

            // Short-circuit in Filter skips Around and Replace.
            g_trace.clear();
            g_filterBlock = true;
            EXPECT(head(3) == -999);
            std::vector<std::string> expectedShort{"probe", "filter"};
            EXPECT(g_trace == expectedShort);

            // Removing Replace rewires AroundB's next pointer directly to OriginalImpl.
            EXPECT(reg.Remove(hooks::Kind::Jump, dummyCode, reinterpret_cast<void*>(&ReplaceDetour)));
            g_filterBlock = false;
            g_trace.clear();
            val = head(3);
            // ((3 + 10) * 2) + 1 = 27
            EXPECT(val == 27);
            std::vector<std::string> expectedAfterRemove{"probe", "filter", "aroundA_enter", "aroundB_enter",
                                                         "aroundB_exit", "aroundA_exit"};
            EXPECT(g_trace == expectedAfterRemove);
        }
    }
}

void TestConflictsAndFlags() {
    uint8_t buf[128]{};
    MockBackendState backend;
    hooks::Registry reg;
    reg.SetBackend(MakeBackend(backend));
    hooks::Error err = hooks::Error::Ok;

    // 1. Dual Role::Replace rejected unless both have kFlagAllowSharedReplace.
    void* n1 = nullptr;
    void* n2 = nullptr;
    EXPECT(reg.Add({hooks::Kind::Jump, buf, 14, reinterpret_cast<void*>(&ReplaceDetour), &n1, nullptr, nullptr,
                    hooks::Role::Replace, 0, hooks::kFlagNone, "r1", 0},
                   &err));
    EXPECT(!reg.Add({hooks::Kind::Jump, buf, 14, reinterpret_cast<void*>(&ProbeDetour), &n2, nullptr, nullptr,
                     hooks::Role::Replace, 0, hooks::kFlagNone, "r2", 0},
                    &err) &&
           err == hooks::Error::DuplicateReplace);

    // Dual shared replace succeeds.
    EXPECT(reg.Add({hooks::Kind::Jump, buf + 32, 14, reinterpret_cast<void*>(&ReplaceDetour), &n1, nullptr, nullptr,
                    hooks::Role::Replace, 0, hooks::kFlagAllowSharedReplace, "rs1", 0},
                   &err));
    EXPECT(reg.Add({hooks::Kind::Jump, buf + 32, 14, reinterpret_cast<void*>(&AroundADetour), &n2, nullptr, nullptr,
                    hooks::Role::Replace, 1, hooks::kFlagAllowSharedReplace, "rs2", 0},
                   &err));

    // 2. kFlagNeedsReturnAddress: Filter can wrap Replace, but Probe cannot wrap kFlagNeedsReturnAddress.
    uint8_t* fnRet = buf + 64;
    void* nRet = nullptr;
    EXPECT(reg.Add({hooks::Kind::Jump, fnRet, 14, reinterpret_cast<void*>(&FilterDetour), &nRet, nullptr, nullptr,
                    hooks::Role::Filter, 0, hooks::kFlagNeedsReturnAddress, "ret_filter", 0},
                   &err));
    EXPECT(reg.Add({hooks::Kind::Jump, fnRet, 14, reinterpret_cast<void*>(&ReplaceDetour), &n2, nullptr, nullptr,
                    hooks::Role::Replace, 0, hooks::kFlagNone, "ret_replace", 0},
                   &err));
    EXPECT(!reg.Add({hooks::Kind::Jump, fnRet, 14, reinterpret_cast<void*>(&ProbeDetour), &n2, nullptr, nullptr,
                     hooks::Role::Probe, 0, hooks::kFlagNone, "outer_probe", 0},
                    &err) &&
           err == hooks::Error::ReturnAddressNotOutermost);
    EXPECT(!reg.Add({hooks::Kind::Jump, fnRet, 14, reinterpret_cast<void*>(&AroundADetour), &n2, nullptr, nullptr,
                     hooks::Role::Filter, 1, hooks::kFlagNeedsReturnAddress, "ret_filter2", 0},
                    &err) &&
           err == hooks::Error::ReturnAddressNotOutermost);

    // 3. Stolen byte mismatch and byte-range overlaps (including InlinePatch).
    EXPECT(!reg.Add({hooks::Kind::Jump, buf, 16, reinterpret_cast<void*>(&FilterDetour), &n2, nullptr, nullptr,
                     hooks::Role::Filter, 0, hooks::kFlagNone, "mismatch", 0},
                    &err) &&
           err == hooks::Error::StolenSizeMismatch);
    EXPECT(!reg.Add({hooks::Kind::Jump, buf + 4, 14, reinterpret_cast<void*>(&FilterDetour), &n2, nullptr, nullptr,
                     hooks::Role::Filter, 0, hooks::kFlagNone, "overlap", 0},
                    &err) &&
           err == hooks::Error::ByteRangeConflict);
    EXPECT(!reg.RecordInlinePatch(buf + 8, 4, "inline_overlap"));
    EXPECT(reg.RecordInlinePatch(buf + 96, 8, "inline_ok"));
    EXPECT(!reg.Add({hooks::Kind::CallSite, buf + 98, 5, reinterpret_cast<void*>(&FilterDetour), &n2, nullptr, nullptr,
                     hooks::Role::Around, 0, hooks::kFlagNone, "call_vs_inline", 0},
                    &err) &&
           err == hooks::Error::ByteRangeConflict);

    // 4. Legacy kFlagDirectOriginal wrapped by Filter (in reverse order), and dual DirectOriginal rejected.
    uint8_t* fnLegacy = buf + 110;
    g_nextFilter = nullptr;
    EXPECT(reg.Add({hooks::Kind::Jump, fnLegacy, 14, reinterpret_cast<void*>(&DirectOriginalDetour), nullptr, nullptr,
                    reinterpret_cast<void*>(&OriginalImpl), hooks::Role::Replace, 0, hooks::kFlagDirectOriginal,
                    "legacy", 0},
                   &err));
    EXPECT(reg.Add({hooks::Kind::Jump, fnLegacy, 14, reinterpret_cast<void*>(&FilterDetour),
                    reinterpret_cast<void**>(&g_nextFilter), nullptr, nullptr, hooks::Role::Filter, 0, hooks::kFlagNone,
                    "filter_wrap", 0},
                   &err));
    EXPECT(!reg.Add({hooks::Kind::Jump, fnLegacy, 14, reinterpret_cast<void*>(&ReplaceDetour), nullptr, nullptr,
                     nullptr, hooks::Role::Replace, 0, hooks::kFlagDirectOriginal, "legacy2", 0},
                    &err) &&
           err == hooks::Error::DuplicateDirectOriginal);
    auto head = reinterpret_cast<ChainFn>(CurrentHead(backend, hooks::Kind::Jump, fnLegacy));
    EXPECT(head == &FilterDetour);
    g_filterBlock = false;
    g_trace.clear();
    EXPECT(head(4) == 5);
    std::vector<std::string> expectedLegacy{"filter", "direct"};
    EXPECT(g_trace == expectedLegacy);
}

struct GroupCbLog {
    bool called = false;
    bool ok = false;
};
void OnGroupCommit(bool ok, const char*, void* ud) {
    auto* l = static_cast<GroupCbLog*>(ud);
    l->called = true;
    l->ok = ok;
}

void TestTransactionalGroupsAndKinds() {
    uint8_t buf[128]{};
    uintptr_t vtableSlot = reinterpret_cast<uintptr_t>(&OriginalImpl);
    uintptr_t importSlot = reinterpret_cast<uintptr_t>(&AltOriginalImpl);

    // Batch-mode commit failure rolls back entire transactional group and notifies callback.
    {
        MockBackendState backend;
        backend.failTarget = buf + 32;
        hooks::Registry reg;
        reg.SetBackend(MakeBackend(backend));
        reg.BeginBatch();

        GroupCbLog g1Log, g2Log;
        uint32_t g1 = reg.BeginGroup("failing_group", &OnGroupCommit, &g1Log);
        uint32_t g2 = reg.BeginGroup("good_group", &OnGroupCommit, &g2Log);
        void *nA = nullptr, *nB = nullptr, *nC = nullptr;
        EXPECT(reg.Add({hooks::Kind::Jump, buf, 14, reinterpret_cast<void*>(&AroundADetour), &nA, nullptr, nullptr,
                        hooks::Role::Around, 0, hooks::kFlagNone, "g1_a", g1}));
        EXPECT(reg.Add({hooks::Kind::Jump, buf + 32, 14, reinterpret_cast<void*>(&AroundBDetour), &nB, nullptr, nullptr,
                        hooks::Role::Around, 0, hooks::kFlagNone, "g1_b", g1}));
        EXPECT(reg.Add({hooks::Kind::Vtable, reinterpret_cast<uint8_t*>(&vtableSlot), sizeof(vtableSlot),
                        reinterpret_cast<void*>(&ProbeDetour), &nC, reinterpret_cast<const uint8_t*>(&OriginalImpl),
                        nullptr, hooks::Role::Probe, 0, hooks::kFlagNone, "g2_vtable", g2}));

        EXPECT(!reg.CommitBatch());
        EXPECT(g1Log.called && !g1Log.ok);
        EXPECT(g2Log.called && g2Log.ok);
        EXPECT(reg.ChainLength(buf) == 0);
        EXPECT(reg.ChainLength(buf + 32) == 0);
        EXPECT(reg.ChainLength(reinterpret_cast<uint8_t*>(&vtableSlot)) == 1);
        EXPECT(backend.removeCalls == 1); // buf was committed then rolled back when buf+32 failed
        EXPECT(nA == nullptr && nB == nullptr && nC == reinterpret_cast<void*>(&OriginalImpl));
    }

    // Immediate-mode AbortGroup unlinks live hooks and restores ForgetRange.
    {
        MockBackendState backend;
        hooks::Registry reg;
        reg.SetBackend(MakeBackend(backend));
        uint32_t g = reg.BeginGroup("imm");
        void *n1 = nullptr, *n2 = nullptr;
        EXPECT(reg.Add({hooks::Kind::CallSite, buf + 64, 5, reinterpret_cast<void*>(&AroundADetour), &n1, nullptr,
                        nullptr, hooks::Role::Around, 0, hooks::kFlagNone, "call", g}));
        EXPECT(reg.Add({hooks::Kind::Import, reinterpret_cast<uint8_t*>(&importSlot), sizeof(importSlot),
                        reinterpret_cast<void*>(&AroundBDetour), &n2, nullptr, nullptr, hooks::Role::Around, 0,
                        hooks::kFlagNone, "imp", g}));
        EXPECT(reg.TargetCount() == 2 && reg.LayerCount() == 2);
        reg.AbortGroup(g);
        EXPECT(reg.TargetCount() == 0 && backend.removeCalls == 2);

        EXPECT(reg.Add({hooks::Kind::Jump, buf, 14, reinterpret_cast<void*>(&ProbeDetour), &n1, nullptr, nullptr,
                        hooks::Role::Probe, 0, hooks::kFlagNone, "forget_me", 0}));
        reg.ForgetRange(buf, buf + sizeof(buf));
        EXPECT(reg.TargetCount() == 0);
    }
}

// ---- Hubs tests ------------------------------------------------------------------------------

std::vector<std::string> g_hubTrace;

void FrameFirst(uint8_t* idler, void* ud) {
    (void)idler;
    g_hubTrace.push_back(static_cast<const char*>(ud));
}
void FrameSecond(uint8_t* idler, void* ud) {
    (void)idler;
    g_hubTrace.push_back(static_cast<const char*>(ud));
}
void FrameFaulting(uint8_t*, void*) {
    RaiseException(0xE0000042u, 0, 0, nullptr);
}
bool RenderAllow(void*) { return true; }
bool RenderBlock(void*) { return false; }
void TurnCb(uint8_t*, void* ud) { g_hubTrace.push_back(static_cast<const char*>(ud)); }
void DayCb(uint8_t*, int32_t hours, void* ud) {
    (void)ud;
    g_hubTrace.push_back("day=" + std::to_string(hours));
}
void GuiReloadCb(uint8_t*, bool reloaded, void* ud) {
    g_hubTrace.push_back(std::string(static_cast<const char*>(ud)) + (reloaded ? ":1" : ":0"));
}
void NewGameCb(uint8_t*, void*) { g_hubTrace.push_back("new_game"); }
void LoadSaveCb(const char* p, void*) { g_hubTrace.push_back(std::string("load:") + p); }
void SaveStartedCb(void*, void*) { g_hubTrace.push_back("save_started"); }

void SetReply(void* ctx, const char* text, size_t len) {
    static_cast<std::string*>(ctx)->assign(text, len);
}

bool EchoCmd(const char* arg, hubs::ConsoleReply reply, void*) {
    std::string s = std::string("echo:") + arg;
    reply.set(reply.ctx, s.data(), s.size());
    return true;
}

bool FaultCmd(const char*, hubs::ConsoleReply, void*) {
    RaiseException(0xE0000043u, 0, 0, nullptr);
    return false;
}

std::string g_lastFaultOwner;
void OnHubFault(const char* hub, const char* owner, void*) {
    (void)hub;
    g_lastFaultOwner = owner ? owner : "";
}

void TestHubs() {
    hubs::HubRegistry hubs;
    hubs.SetFaultHandler(&OnHubFault);

    EXPECT(hubs.SubscribeFrame("second", &FrameSecond, const_cast<char*>("f2"), 20));
    EXPECT(hubs.SubscribeFrame("faulty", &FrameFaulting, nullptr, 10));
    EXPECT(hubs.SubscribeFrame("first", &FrameFirst, const_cast<char*>("f1"), -5));
    EXPECT(hubs.SubscribeBeforeTurnTick("bt", &TurnCb, const_cast<char*>("before_tick"), 0));
    EXPECT(hubs.SubscribeAfterTurnTick("at", &TurnCb, const_cast<char*>("after_tick"), 0));
    EXPECT(hubs.SubscribeAfterNewDay("day", &DayCb, nullptr, 0));
    EXPECT(hubs.SubscribeRenderFilter("allow", &RenderAllow, nullptr, 0));
    EXPECT(hubs.SubscribeGuiReload("r2", &GuiReloadCb, const_cast<char*>("reload2"), 20));
    EXPECT(hubs.SubscribeGuiReload("r1", &GuiReloadCb, const_cast<char*>("reload1"), 10));
    EXPECT(hubs.SubscribeNewGame("ng", &NewGameCb));
    EXPECT(hubs.SubscribeLoadSave("ls", &LoadSaveCb));
    EXPECT(hubs.SubscribeSaveStarted("ss", &SaveStartedCb));

    EXPECT(hubs.RegisterConsoleCommand("sef_test", "test_cmd", &EchoCmd, nullptr, false));
    EXPECT(!hubs.RegisterConsoleCommand("SEF_TEST", "dup", &EchoCmd, nullptr, false));
    EXPECT(hubs.RegisterConsoleCommand("sef_fault", "fault_cmd", &FaultCmd, nullptr, true));

    hubs.Freeze();
    // Frozen hubs reject late registrations.
    EXPECT(!hubs.SubscribeFrame("late", &FrameFirst, nullptr, 0));

    // SEH fault isolation: `faulty` faults once and disables only itself; f1 and f2 continue.
    g_hubTrace.clear();
    g_lastFaultOwner.clear();
    hubs.DispatchFrame(nullptr);
    EXPECT(g_lastFaultOwner == "faulty");
    std::vector<std::string> expectedFrame{"f1", "f2"};
    EXPECT(g_hubTrace == expectedFrame);

    g_hubTrace.clear();
    g_lastFaultOwner.clear();
    hubs.DispatchFrame(nullptr);
    EXPECT(g_lastFaultOwner.empty());
    EXPECT(g_hubTrace == expectedFrame);

    // Other hub dispatches.
    EXPECT(hubs.ShouldRenderFrame());
    g_hubTrace.clear();
    hubs.DispatchBeforeTurnTick(nullptr);
    hubs.DispatchAfterTurnTick(nullptr);
    hubs.DispatchAfterNewDay(nullptr, 43800024);
    hubs.DispatchGuiReload(nullptr, true);
    hubs.DispatchNewGame(nullptr);
    hubs.DispatchLoadSave("save.sav");
    hubs.DispatchSaveStarted(nullptr);
    std::vector<std::string> expectedAll{"before_tick", "after_tick", "day=43800024", "reload1:1",
                                         "reload2:1",   "new_game",   "load:save.sav", "save_started"};
    EXPECT(g_hubTrace == expectedAll);

    // Console dispatch & fault isolation.
    auto* cmd = hubs.FindConsoleCommand("SEF_Test", 8);
    EXPECT(cmd != nullptr && !cmd->allowWhenLocked);
    std::string reply;
    EXPECT(hubs.RunConsoleCommand(cmd, "hello", {&SetReply, &reply}) && reply == "echo:hello");

    auto* fcmd = hubs.FindConsoleCommand("sef_fault", 9);
    EXPECT(fcmd != nullptr && fcmd->allowWhenLocked);
    EXPECT(!hubs.RunConsoleCommand(fcmd, "", {&SetReply, &reply}));
    EXPECT(g_lastFaultOwner == "fault_cmd");
    EXPECT(hubs.FindConsoleCommand("sef_fault", 9) == nullptr); // disabled after fault

    // Render filter blocking.
    hubs.Reset();
    EXPECT(hubs.SubscribeRenderFilter("allow", &RenderAllow, nullptr, 0));
    EXPECT(hubs.SubscribeRenderFilter("block", &RenderBlock, nullptr, 1));
    hubs.Freeze();
    EXPECT(!hubs.ShouldRenderFrame());
}

} // namespace

int main() {
    TestRoleOrderingAndModes();
    TestConflictsAndFlags();
    TestTransactionalGroupsAndKinds();
    TestHubs();
    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("hooks_test: all passed\n");
    return 0;
}
