// Fast mode replaces the AND loop only. Verify mode observes the original Evaluate calls
// instead, including nested composites, and never invokes scripts during replay.
using TriggerNode = triggerdispatch::Node;
using TriggerTrace = triggerdispatch::Trace;
triggerdispatch::Targets g_dispatch;
triggerdispatch::Eval g_triggerNative = nullptr;
std::atomic<bool> g_dispatchDisabled{false};
bool g_dispatchVerify = false;
devstats::Counter g_dispatchRuns{0}, g_dispatchSkipped{0};
thread_local TriggerTrace* t_nativeTrace = nullptr;

struct TriggerReader {
    bool IsBase(const TriggerNode& node) const { return reinterpret_cast<uint8_t*>(node.eval) == g_dispatch.evaluate; }
    void Read(void* object, TriggerNode& node) const {
        __try {
            triggerdispatch::InspectInto(g_dispatch, object, node);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            if (!g_dispatchDisabled.exchange(true))
                Log(LogLevel::Error, "trigger_dispatch", "fault reading trigger, reverting to native evaluation");
            node = {};
        }
    }
    TriggerNode Read(void* object) const {
        TriggerNode node;
        Read(object, node);
        return node;
    }
    void Child(const TriggerNode& parent, int i, void*& child, TriggerNode& node) const {
        child = parent.children[i];
        Read(child, node);
        // Only the speculative reads in Inspect are optional. The game's own loop needs
        // this child and its virtual Evaluate even on the fallback path.
        if (!node.eval)
            node.eval = (*reinterpret_cast<triggerdispatch::Eval**>(child))[2];
    }
};

bool __fastcall TriggerAndHook(void* object, void* scope) {
    TriggerReader reader;
    if (!g_dispatchDisabled.load(std::memory_order_relaxed) && !*g_dispatch.profiler) {
        TriggerNode root;
        reader.Read(object, root);
        if (root.kind == triggerdispatch::Kind::And) {
            g_dispatchRuns.fetch_add(1, std::memory_order_relaxed);
            return triggerdispatch::Walk<false, TriggerReader>{reader, scope}.Run(root);
        }
    }
    g_dispatchSkipped.fetch_add(1, std::memory_order_relaxed);
    return g_triggerNative(object, scope);
}

// Keep the large bounded trace off the recursive hook's stack. The outermost plain AND
// owns it. A native leaf may run other scripts, skipped as a unit using the recorded end.
__declspec(noinline) bool VerifyTriggerTree(void* object, void* scope, TriggerNode root) {
    TriggerTrace trace;
    t_nativeTrace = &trace;
    bool native;
    __try {
        native = g_triggerNative(object, scope);
    } __finally {
        t_nativeTrace = nullptr;
    }
    TriggerReader reader;
    auto check = triggerdispatch::Replay(reader, root, scope, trace, native);
    if (check == triggerdispatch::Check::Skipped)
        g_dispatchSkipped.fetch_add(1, std::memory_order_relaxed);
    else {
        g_dispatchRuns.fetch_add(1, std::memory_order_relaxed);
        if (check == triggerdispatch::Check::Mismatch && !g_dispatchDisabled.exchange(true))
            Log(LogLevel::Error, "trigger_dispatch",
                "MISMATCH AND=%p scope=%p events=%d native=%d, verification stopped", object, scope, trace.size,
                native);
    }
    return native;
}

bool __fastcall TriggerVerifyHook(void* object, void* scope) {
    if (auto* trace = t_nativeTrace) {
        int index = trace->Enter(object, scope);
        bool native = g_triggerNative(object, scope);
        trace->Leave(index, native);
        return native;
    }
    if (!g_dispatchDisabled.load(std::memory_order_relaxed) && !*g_dispatch.profiler) {
        auto root = TriggerReader{}.Read(object);
        if (root.kind == triggerdispatch::Kind::And)
            return VerifyTriggerTree(object, scope, root);
    }
    return g_triggerNative(object, scope);
}

void InstallTriggerDispatch(HMODULE self, const locate::Image& img) {
    if (!IniOnLogged(self, "speed", "fast_trigger_dispatch", false, "trigger_dispatch"))
        return;
    g_dispatchVerify = IniOn(self, "speed", "fast_trigger_dispatch_verify", false);
    std::string error;
    if (!triggerdispatch::Locate(img, g_dispatch, error)) {
        Log(LogLevel::Error, "trigger_dispatch", "%s, off", error.c_str());
        return;
    }
    auto* site = g_dispatchVerify ? g_dispatch.evaluate : g_dispatch.andFn;
    auto hook = g_dispatchVerify ? &TriggerVerifyHook : &TriggerAndHook;
    if (!RegisterJumpHook("fast_trigger_dispatch", site,
                          g_dispatchVerify ? triggerdispatch::evaluateStolen : triggerdispatch::andStolen,
                          reinterpret_cast<void*>(hook), reinterpret_cast<void**>(&g_triggerNative),
                          hooks::Role::Replace)) {
        Log(LogLevel::Error, "trigger_dispatch", "could not hook +%llX, off", Rva(site));
        return;
    }
    Log(LogLevel::Info, "trigger_dispatch", "on: %s at +%llX",
        g_dispatchVerify ? "verifying native Boolean traces" : "plain Boolean dispatch", Rva(site));
}

#ifdef SEF_DEV_STATS
void LogTriggerDispatchStats() {
    if (g_triggerNative)
        Log(LogLevel::Stats, "trigger_dispatch", "trees=%llu skipped=%llu verify=%d disabled=%d", g_dispatchRuns.load(),
            g_dispatchSkipped.load(), g_dispatchVerify, g_dispatchDisabled.load());
}
#endif
