// Three independent call-site optimizations. Each verifier lets the original supply
// every answer. A fault or difference disables just that optimization.
namespace combatwork_runtime {
struct Stats {
    const char* name;
    bool verify = false;
    std::atomic<bool> disabled{false};
    devstats::Counter scopes{0}, hits{0}, fallbacks{0};

    void Count(uint64_t reused, uint64_t native) {
        scopes.fetch_add(1, std::memory_order_relaxed);
        hits.fetch_add(reused, std::memory_order_relaxed);
        fallbacks.fetch_add(native, std::memory_order_relaxed);
    }
    void Fault() {
        if (!disabled.exchange(true))
            Log(LogLevel::Error, name, "fault reading game data, optimization disabled");
    }
#ifdef SEF_DEV_STATS
    void Summary() const {
        Log(LogLevel::Stats, name, "scopes=%llu %s=%llu native=%llu verify=%d disabled=%d", scopes.load(),
            verify ? "compared" : "reused", hits.load(), fallbacks.load(), verify, disabled.load());
    }
#endif
};
Stats targetStats{"combat_targets"}, controllerStats{"combat_controller"}, bypassStats{"bypass_lookup"};

// ParallelFor reads a 32-byte descriptor and copies the three-pointer functor.
// Only the start index changes. The worker uses absolute indices and joins before return.
struct Range {
    void* scheduler;
    int priority, start, end, threads, grain, job;
};
static_assert(sizeof(Range) == 32 && offsetof(Range, start) == 12);
using Parallel = void(__fastcall*)(const Range*, void**, void*, void*, void*);
Parallel nativeParallel = nullptr;
combatwork::Targets targets;

int PrepareRows(const Range* range, void** functor, combatwork::Rows& rows, Range& reduced) {
    __try {
        if (range->start != 0 || range->end < 4 || range->grain <= 0 || range->threads <= 0)
            return 0;
        auto* participants = static_cast<uint8_t*>(functor[1]);
        if (!participants || functor[0] != participants + 0x78 || !functor[2])
            return 0;
        // The worker obtains the two row pointers at +80 and +98. Check both PdxArrays.
        for (size_t offset : {size_t(0x80), size_t(0x98)}) {
            if (At<int>(participants, offset + 12) != range->end || At<int>(participants, offset + 8) < range->end)
                return 0;
        }
        rows = {At<combatwork::Row*>(participants, 0x80), At<combatwork::Row*>(participants, 0x98), range->end};
        reduced = *range;
        reduced.start = rows.Skip(targets.initialType);
        return reduced.start;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        targetStats.Fault();
        return 0;
    }
}

bool FinishRows(combatwork::Rows rows, int skip) {
    __try {
        const int mismatch = targetStats.verify ? rows.Finish<true>(skip) : rows.Finish<false>(skip);
        if (mismatch >= 0 && !targetStats.disabled.exchange(true))
            Log(LogLevel::Error, targetStats.name, "MISMATCH placeholder %d vs %d in %d rows, disabled", mismatch, skip,
                rows.count);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        targetStats.Fault();
        return false;
    }
}

void __fastcall ParallelHook(const Range* range, void** functor, void* scheduler, void* tag, void* location) {
    Range reduced{};
    combatwork::Rows rows{};
    const int skip =
        targetStats.disabled.load(std::memory_order_relaxed) ? 0 : PrepareRows(range, functor, rows, reduced);
    if (!skip) {
        targetStats.Count(0, 1);
        nativeParallel(range, functor, scheduler, tag, location);
        return;
    }
    nativeParallel(targetStats.verify ? range : &reduced, functor, scheduler, tag, location);
    if (!FinishRows(rows, skip) && !targetStats.verify) {
        // Only the omitted prefix needs repair. Do not repeat work on the real ships.
        reduced.start = 0;
        reduced.end = skip;
        nativeParallel(&reduced, functor, scheduler, tag, location);
    }
    targetStats.Count(skip, rows.count - skip);
}

// MicroUpdate calls the static BuildPotentialTargetsData with hidden result storage
// in rcx and fleet in rdx. Nested calls restore the enclosing scope on every exit.
using Build = void*(__fastcall*)(void*, const void*);
using Settings = uint16_t(__fastcall*)(const void*, const void*);
Build nativeBuild = nullptr;
Settings nativeSettings = nullptr;
combatwork::ControllerSites controllers;

struct ControllerScope {
    combatwork::Controllers cache;
    devstats::MainCounter reused{0}, native{0};
};
thread_local ControllerScope* currentControllers = nullptr;

bool SinglePlayer() {
    __try {
        auto* idler = *controllers.idler;
        return idler && !idler[controllers.multiplayer];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        controllerStats.Fault();
        return false;
    }
}

void* __fastcall BuildHook(void* out, const void* fleet) {
    ControllerScope scope;
    auto* previous = currentControllers;
    currentControllers = !controllerStats.disabled.load(std::memory_order_relaxed) && SinglePlayer() ? &scope : nullptr;
    __try {
        return nativeBuild(out, fleet);
    } __finally {
        currentControllers = previous;
        controllerStats.Count(scope.reused, scope.native);
    }
}

uint16_t __fastcall SettingsHook(const void* from, const void* to) {
    auto* scope = currentControllers;
    if (!scope || !from || !to || controllerStats.disabled.load(std::memory_order_relaxed))
        return nativeSettings(from, to);
    const auto* cached = scope->cache.Find(from, to);
    if (!cached) {
        ++scope->native;
        uint16_t result = nativeSettings(from, to);
        scope->cache.Add(from, to, result);
        return result;
    }
    ++scope->reused;
    if (!controllerStats.verify)
        return cached->flags;
    uint16_t actual = nativeSettings(from, to);
    if (actual != cached->flags && !controllerStats.disabled.exchange(true))
        Log(LogLevel::Error, controllerStats.name, "MISMATCH controllers %p/%p cached=%u native=%u, disabled", from, to,
            unsigned(cached->flags), unsigned(actual));
    return actual;
}

// One index per Find, on the calling thread. No graph changes, path memoization or
// modification of the game's connection list. Only country membership is indexed.
using Search = void*(__fastcall*)(void*, void*, void*, void*, void*, void*, void*);
using Contains = bool(__fastcall*)(const uint8_t*, const uint32_t*);
Search nativeSearch = nullptr;
Contains nativeContains[2] = {};
struct SearchScope {
    combatwork::Bypasses index;
    devstats::MainCounter reused{0}, native{0};
};
thread_local SearchScope* currentSearch = nullptr;

void* __fastcall SearchHook(void* result, void* from, void* to, void* path, void* country, void* map, void* lock) {
    SearchScope scope;
    auto* previous = currentSearch;
    currentSearch = &scope;
    __try {
        return nativeSearch(result, from, to, path, country, map, lock);
    } __finally {
        currentSearch = previous;
        bypassStats.Count(scope.reused, scope.native);
    }
}

bool LookupSafe(SearchScope& scope, const uint8_t* array, const uint32_t* key, uint32_t& id, bool& value) {
    __try {
        id = *key;
        const int n = At<int>(array, 0x14);
        return n <= At<int>(array, 0x10) && scope.index.Lookup(At<const uint32_t*>(array, 8), n, id, value);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        bypassStats.Fault();
        return false;
    }
}

template <int Site> bool __fastcall ContainsHook(const uint8_t* array, const uint32_t* key) {
    auto* scope = currentSearch;
    if (!scope || bypassStats.disabled.load(std::memory_order_relaxed))
        return nativeContains[Site](array, key);
    bool value;
    uint32_t id;
    if (!LookupSafe(*scope, array, key, id, value)) {
        ++scope->native;
        return nativeContains[Site](array, key);
    }
    ++scope->reused;
    if (!bypassStats.verify)
        return value;
    bool actual = nativeContains[Site](array, key);
    if (actual != value && !bypassStats.disabled.exchange(true))
        Log(LogLevel::Error, bypassStats.name, "MISMATCH site=%d bypass=%u indexed=%d native=%d, disabled", Site, id,
            value, actual);
    return actual;
}

template <class Fn> bool Redirect(const char* owner, uint8_t* site, Fn hook, Fn& next, uint32_t group = 0) {
    return RegisterCallHook(owner, site, reinterpret_cast<void*>(hook), reinterpret_cast<void**>(&next),
                            hooks::Role::Around, hooks::kFlagNone, 0, group);
}

void Install(HMODULE self, const locate::Image& img) {
    std::string error;
    if (IniOnLogged(self, "speed", "fast_combat_targets", false, targetStats.name)) {
        targetStats.verify = IniOn(self, "speed", "fast_combat_targets_verify", false);
        if (!combatwork::LocateTargets(img, targets, error) ||
            !Redirect("fast_combat_targets", targets.parallelCall, &ParallelHook, nativeParallel))
            Log(LogLevel::Error, targetStats.name, "could not redirect target loop %s", error.c_str());
        else
            Log(LogLevel::Info, targetStats.name, "on: placeholder rows at +%llX, verify=%d", Rva(targets.parallelCall),
                targetStats.verify);
    }
    if (IniOnLogged(self, "speed", "combat_controller_cache", false, controllerStats.name)) {
        controllerStats.verify = IniOn(self, "speed", "combat_controller_cache_verify", false);
        error.clear();
        const char* owner = "combat_controller_cache";
        auto group = g_hooks.BeginGroup(owner);
        if (!combatwork::LocateControllers(img, g_bench, controllers, error) ||
            !Redirect(owner, controllers.buildCall, &BuildHook, nativeBuild, group) ||
            !Redirect(owner, controllers.settingsCall, &SettingsHook, nativeSettings, group)) {
            g_hooks.AbortGroup(group);
            Log(LogLevel::Error, controllerStats.name, "could not redirect controller checks %s", error.c_str());
        } else
            Log(LogLevel::Info, controllerStats.name, "on: single-player target pass +%llX, settings +%llX, verify=%d",
                Rva(controllers.buildCall), Rva(controllers.settingsCall), controllerStats.verify);
    }
    if (IniOnLogged(self, "speed", "fast_bypass_lookup", false, bypassStats.name)) {
        bypassStats.verify = IniOn(self, "speed", "fast_bypass_lookup_verify", false);
        error.clear();
        combatwork::BypassSites sites;
        const char* owner = "fast_bypass_lookup";
        auto group = g_hooks.BeginGroup(owner);
        if (!combatwork::LocateBypasses(img, sites, error) ||
            !Redirect(owner, sites.searchCall, &SearchHook, nativeSearch, group) ||
            !Redirect(owner, sites.contains[0], &ContainsHook<0>, nativeContains[0], group) ||
            !Redirect(owner, sites.contains[1], &ContainsHook<1>, nativeContains[1], group)) {
            g_hooks.AbortGroup(group);
            Log(LogLevel::Error, bypassStats.name, "could not redirect bypass checks %s", error.c_str());
        } else
            Log(LogLevel::Info, bypassStats.name, "on: country search +%llX, endpoints +%llX/+%llX, verify=%d",
                Rva(sites.searchCall), Rva(sites.contains[0]), Rva(sites.contains[1]), bypassStats.verify);
    }
}
#ifdef SEF_DEV_STATS
void Summary() {
    if (nativeParallel)
        targetStats.Summary();
    if (nativeBuild)
        controllerStats.Summary();
    if (nativeSearch)
        bypassStats.Summary();
}
#endif
} // namespace combatwork_runtime
