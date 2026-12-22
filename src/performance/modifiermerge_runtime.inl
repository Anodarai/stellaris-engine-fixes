// Included after modifiercurve_runtime.inl. A call-site hook leaves the three gameplay
// hooks intact. Listed multiplicative keys must still enter the game's (hooked) function.
modifiermerge::Locations g_merge;
using MergeEntryFn = void(__fastcall*)(uint8_t*, const modifiermerge::Entry*);
MergeEntryFn g_mergeNative = nullptr;
bool g_mergeVerify = false;
std::atomic<bool> g_mergeDisabled{false};
devstats::Counter g_mergeHits{0}, g_mergeAppends{0}, g_mergeFallbacks{0};

void MergeDisable(const char* reason) {
    if (!g_mergeDisabled.exchange(true))
        Log(LogLevel::Error, "modifier_merge", "%s, reverting to native adds", reason);
}

using MergeArray = modifiermerge::Array;
inline MergeArray MergeView(uint8_t* mod) {
    const auto& l = g_merge.layout;
    return {*reinterpret_cast<int32_t**>(mod + l.types), *reinterpret_cast<modifiermerge::Entry**>(mod + l.entries),
            *reinterpret_cast<int*>(mod + l.count), *reinterpret_cast<int*>(mod + l.count - 4),
            *reinterpret_cast<int*>(mod + l.entryCount - 4)};
}

bool MergePrepare(uint8_t* mod, const modifiermerge::Entry* source, modifiermerge::Change& change, int& expected) {
    __try {
        const auto& l = g_merge.layout;
        auto a = MergeView(mod);
        auto& types = *reinterpret_cast<int*>(mod + l.count);
        auto& entries = *reinterpret_cast<int*>(mod + l.entryCount);
        if (entries != types || source->type < 0 || (g_mcOn.load(std::memory_order_relaxed) && McListed(source->type)))
            return false;
        const auto* def = *l.definitions + static_cast<size_t>(source->type) * l.stride;
        if (!modifiermerge::Plan(a, *source, reinterpret_cast<const uint32_t*>(def + l.settings), change))
            return false;
        expected = a.count + int(change.append);
        if (!g_mergeVerify)
            modifiermerge::Apply(a, types, entries, change);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        MergeDisable("fault accessing modifier");
        return false;
    }
}

bool MergeCheck(uint8_t* mod, int expected, const modifiermerge::Change& change) {
    __try {
        return modifiermerge::Matches(MergeView(mod), *reinterpret_cast<int*>(mod + g_merge.layout.entryCount),
                                      expected, change);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall MergeEntryHook(uint8_t* mod, const modifiermerge::Entry* entry) {
    modifiermerge::Change change;
    int expected;
    if (g_mergeDisabled.load(std::memory_order_relaxed) || !MergePrepare(mod, entry, change, expected)) {
        g_mergeFallbacks.fetch_add(1, std::memory_order_relaxed);
        g_mergeNative(mod, entry);
        return;
    }
    if (g_mergeVerify) {
        g_mergeNative(mod, entry);
        if (!MergeCheck(mod, expected, change)) {
            if (!g_mergeDisabled.exchange(true))
                Log(LogLevel::Error, "modifier_merge",
                    "MISMATCH type=%d index=%d append=%d expected count=%d value=%lld, reverting to native adds",
                    change.entry.type, change.index, change.append, expected,
                    static_cast<long long>(change.entry.value));
        }
    }
    (change.append ? g_mergeAppends : g_mergeHits).fetch_add(1, std::memory_order_relaxed);
}

void InstallModifierMerge(HMODULE self, const locate::Image& img) {
    if (!IniOnLogged(self, "speed", "fast_modifier_merge", false, "modifier_merge"))
        return;
    g_mergeVerify = IniOn(self, "speed", "fast_modifier_merge_verify", false);
    std::string error;
    if (!modifiermerge::Locate(img, g_merge, error) ||
        !RegisterCallHook("fast_modifier_merge", g_merge.call, reinterpret_cast<void*>(&MergeEntryHook),
                          reinterpret_cast<void**>(&g_mergeNative), hooks::Role::Replace)) {
        Log(LogLevel::Error, "modifier_merge", "could not redirect unscaled merge %s", error.c_str());
        return;
    }
    Log(LogLevel::Info, "modifier_merge", "on: unscaled adds at +%llX%s", Rva(g_merge.call),
        g_mergeVerify ? ", verifying against native writes" : "");
}

#ifdef SEF_DEV_STATS
void LogModifierMergeStats() {
    if (g_mergeNative)
        Log(LogLevel::Stats, "modifier_merge", "hits=%llu appends=%llu fallbacks=%llu verify=%d disabled=%d",
            g_mergeHits.load(), g_mergeAppends.load(), g_mergeFallbacks.load(), g_mergeVerify, g_mergeDisabled.load());
}
#endif
