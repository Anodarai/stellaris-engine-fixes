// [speed] fast_design_values (4.6.0+, on by default): CShip::RecalcAllCachedValues' call of
// CBaseDesignImplementation::RecalcSpecialValues is skipped for a ship whose design inputs
// (designvalues.h's key) are the same as at its last recalculation and whose values nothing has
// replaced since (its frame stamp is the one we left). The skip writes the stamp the game would
// have written. Fleet merges recalculate every ship of both fleets this way, so late-game merges
// into large fleets spent most of their time here (re/profile_slow_462.md).
//
// fast_design_values_verify=1: the game recalculates every time; where we would have skipped, the
// values before and after (designvalues.h's Fingerprint) must be equal. The first difference logs an
// ERROR and turns the skipping off. Included by dllmain.cpp.

designvals::Locations g_dvLocations;
const designvals::ValueLayout g_designValueLayout{};
designvals::Memo g_designMemo;
using DesignValuesFn = void(__fastcall*)(uint8_t* impl);
DesignValuesFn g_nextDesignValues = nullptr;
bool g_designValuesVerify = false;
std::atomic<bool> g_designValuesOff{false};
std::atomic<uint64_t> g_designValuesVerified{0}, g_designValuesMismatches{0};
devstats::Counter g_designValuesSkipped, g_designValuesComputed, g_designValuesUnkeyed;

using DesignGetterFn = uint8_t*(__fastcall*)(uint8_t* self);
using DesignValidFn = bool(__fastcall*)(uint8_t* self);

inline uint8_t* DesignVirtual(uint8_t* self, uint32_t slot) {
    return reinterpret_cast<DesignGetterFn>(designvals::At<uint8_t*>(*reinterpret_cast<uint8_t**>(self), slot))(self);
}
inline bool DesignValid(uint8_t* self) {
    return reinterpret_cast<DesignValidFn>(designvals::At<uint8_t*>(*reinterpret_cast<uint8_t**>(self), 8))(self);
}

constexpr int kDesignKeyCap = 4096;
thread_local uintptr_t t_designKey[kDesignKeyCap];

// The key of `impl`'s next recalculation, or -1 when RecalcSpecialValues would stop early (a design
// or hull that is not valid) or the design is out of the key's range. -2 on a fault.
int DesignKeyOf(uint8_t* impl, uint64_t* frame) {
    __try {
        const auto& l = g_dvLocations.layout;
        uint8_t* app = *g_dvLocations.app;
        if (!app)
            return -1;
        *frame = designvals::At<uint64_t>(app, g_dvLocations.frame);
        uint8_t* designA = DesignVirtual(impl, 0x18);
        if (!DesignValid(designA + 8))
            return -1;
        const int stage = designvals::At<int32_t>(impl, l.stage);
        uint8_t* hull = designvals::At<uint8_t*>(designvals::StageRecord(designA, stage, l), l.hull);
        if (!DesignValid(hull))
            return -1;
        uint8_t* designB = DesignVirtual(impl, 0x10);
        return designvals::BuildKey(t_designKey, kDesignKeyCap, designA, designB, stage, l);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}

bool DesignFingerprint(std::vector<uint64_t>& out, uint8_t* impl) {
    __try {
        const auto& l = g_dvLocations.layout;
        designvals::Fingerprint(out, impl + l.values, DesignVirtual(impl, 0x18), l, g_designValueLayout);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void DesignValuesFault(const char* what, uint8_t* impl) {
    if (!g_designValuesOff.exchange(true))
        Log(LogLevel::Error, "design_values", "a fault %s at implementation %p; off from now on", what, impl);
}

void DesignValuesVerify(uint8_t* impl, uint32_t ship, const uintptr_t* key, int n) {
    thread_local std::vector<uint64_t> before, after;
    const bool read = DesignFingerprint(before, impl);
    g_nextDesignValues(impl);
    if (!read || !DesignFingerprint(after, impl)) {
        DesignValuesFault("reading the values", impl);
        return;
    }
    ++g_designValuesVerified;
    if (before != after) {
        size_t at = 0;
        while (at < before.size() && at < after.size() && before[at] == after[at])
            ++at;
        if (g_designValuesMismatches++ == 0)
            Log(LogLevel::Error, "design_values",
                "MISMATCH for ship %u (implementation %p): word %zu of %zu/%zu differs (kept 0x%llX, game 0x%llX); "
                "skipping off from now on",
                ship, impl, at, before.size(), after.size(), at < before.size() ? before[at] : 0ull,
                at < after.size() ? after[at] : 0ull);
        g_designValuesOff = true;
        return;
    }
    g_designMemo.Store(reinterpret_cast<uintptr_t>(impl), ship,
                       designvals::At<uint64_t>(impl, g_dvLocations.layout.stamp), key, n);
}

void __fastcall DesignValuesHook(uint8_t* impl) {
    if (g_designValuesOff.load(std::memory_order_relaxed)) {
        g_nextDesignValues(impl);
        return;
    }
    const auto& l = g_dvLocations.layout;
    uint64_t frame = 0;
    const int n = DesignKeyOf(impl, &frame);
    if (n < 0) {
        if (n == -2)
            DesignValuesFault("reading the design", impl);
        ++g_designValuesUnkeyed;
        g_nextDesignValues(impl);
        return;
    }
    const auto at = reinterpret_cast<uintptr_t>(impl);
    const uint32_t ship = designvals::At<uint32_t>(impl - l.implOffset, 0x18);
    const uint64_t stamp = designvals::At<uint64_t>(impl, l.stamp);
    if (stamp != 0 && g_designMemo.Matches(at, ship, stamp, t_designKey, n)) {
        if (g_designValuesVerify) {
            DesignValuesVerify(impl, ship, t_designKey, n);
            return;
        }
        memcpy(impl + l.stamp, &frame, sizeof(frame));
        g_designMemo.SetStamp(at, frame);
        ++g_designValuesSkipped;
        return;
    }
    g_nextDesignValues(impl);
    ++g_designValuesComputed;
    // Only a recalculation that ran to the end stamps the frame; anything else is not remembered.
    if (designvals::At<uint64_t>(impl, l.stamp) == frame && frame != 0)
        g_designMemo.Store(at, ship, frame, t_designKey, n);
    else
        g_designMemo.Forget(at);
}

void DesignValuesOnNewGame(uint8_t*, void*) {
    g_designMemo.Clear();
}
void DesignValuesOnLoad(const char*, void*) {
    g_designMemo.Clear();
}

void InstallDesignValues(HMODULE self, const locate::Image& img) {
    if (!IniOnLogged(self, "speed", "fast_design_values", true, "design_values"))
        return;
    g_designValuesVerify = IniOn(self, "speed", "fast_design_values_verify", false);
    std::string error;
    if (!designvals::Locate(img, g_dvLocations, error)) {
        if (!locate::IsLoadRequestBuild(img))
            Log(LogLevel::Info, "design_values", "off: needs Stellaris 4.6.0 or later");
        else
            Log(LogLevel::Error, "design_values", "%s; off", error.c_str());
        return;
    }
    const uint32_t group = g_hooks.BeginGroup("fast_design_values");
    if (!RegisterCallHook("fast_design_values", g_dvLocations.site, reinterpret_cast<void*>(&DesignValuesHook),
                          reinterpret_cast<void**>(&g_nextDesignValues), hooks::Role::Around, hooks::kFlagNone, 0,
                          group)) {
        g_hooks.AbortGroup(group);
        Log(LogLevel::Error, "design_values", "could not redirect RecalcAllCachedValues' design call; off");
        return;
    }
    g_hubs.SubscribeNewGame("design_values", &DesignValuesOnNewGame);
    g_hubs.SubscribeLoadSave("design_values", &DesignValuesOnLoad);
    Log(LogLevel::Info, "design_values",
        "on: call +%llX of RecalcSpecialValues +%llX, implementation +0x%X, frame +0x%X%s",
        Rva(g_dvLocations.site), Rva(g_dvLocations.recalc), g_dvLocations.layout.implOffset,
        g_dvLocations.frame, g_designValuesVerify ? ", verifying every skip against the game's recalculation" : "");
}

#ifdef SEF_DEV_STATS
void LogDesignValuesStats() {
    if (!g_nextDesignValues)
        return;
    Log(LogLevel::Stats, "design_values", "skipped=%llu computed=%llu unkeyed=%llu memo=%zu verify=%d verified=%llu "
        "mismatches=%llu off=%d",
        g_designValuesSkipped.load(), g_designValuesComputed.load(), g_designValuesUnkeyed.load(), g_designMemo.Size(),
        g_designValuesVerify, g_designValuesVerified.load(), g_designValuesMismatches.load(), g_designValuesOff.load());
}
#endif
