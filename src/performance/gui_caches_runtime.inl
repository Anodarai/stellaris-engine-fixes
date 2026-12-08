// [speed] design_upkeep_once (exact, simulation + UI) and per-frame display-only GUI caches:
//   - design_upkeep_once: reuses economic category upkeep multipliers within one design evaluation
//   - latest_design_cache: caches GetLatestShipDesign & CalcUpkeepResource in GUI updates
//   - ui_power_cache: caches CFleet::CalcMilitaryPower in GUI updates (chains as Filter over FleetPowerHook)
//   - fleet_upgrade_cache: caches NFleetUtil::CanAffordUpgrade from CFleetActionUpgradeButton::IsValid
//   - cursor_path_cache: caches CFleetMovementManager::CalcCanMoveTo from cursor/hover indicators
//   - tooltip_cache: caches CTooltipManager::Update's handler and idler tooltip providers
// Included by dllmain.cpp (after bench_runtime.inl and numericfixes_runtime.inl).

#include <intrin.h>

// ---- GUI context tracking (CInGameIdler::Update on, CSession::Update & HandleTurnTick suspend) ----

thread_local int t_guiContextDepth = 0;
thread_local int t_guiSuspendDepth = 0;

inline bool InGuiContext() {
    return t_guiContextDepth > 0 && t_guiSuspendDepth == 0 && (!g_inTurnTick || g_renderDepth > 0);
}

// Current game day generation (from bench_runtime.inl's date pointer, or 0 if unavailable).
inline uint64_t GuiCacheGeneration() {
    if (g_bench.gameState && *g_bench.gameState) {
        const uint8_t* state = *g_bench.gameState;
        return static_cast<uint64_t>(static_cast<uint32_t>(At<int32_t>(state, g_bench.stateDate)));
    }
    return 0;
}

using IdlerUpdateFn = void(__fastcall*)(void* idler, float dt);
using SessionUpdateFn = void(__fastcall*)(void* session);
IdlerUpdateFn g_origIdlerUpdate = nullptr;
SessionUpdateFn g_origSessionUpdate = nullptr;

void __fastcall GuiIdlerUpdateHook(void* idler, float dt) {
    ++t_guiContextDepth;
    g_origIdlerUpdate(idler, dt);
    --t_guiContextDepth;
}

void __fastcall GuiSessionUpdateHook(void* session) {
    ++t_guiSuspendDepth;
    g_origSessionUpdate(session);
    --t_guiSuspendDepth;
}

// ---- design_upkeep_once & latest_design_cache ----

using CalcUpkeepFn = int64_t*(__fastcall*)(const void* unit, int64_t* out, const void* resource, int64_t mult,
                                           void* tooltip);
using ApplyGlobalMultFn = uint64_t(__fastcall*)(void* unit, const void* category, const void* scope,
                                                const void* modifier, int64_t* sum, void* tooltip);
using ApplyPerResMultFn = uint64_t(__fastcall*)(void* unit, const void* category, const void* scope,
                                                const void* resource, const void* modifier, int64_t* sum,
                                                void* tooltip);
using GetLatestDesignFn = void*(__fastcall*)(const void* country, uint64_t* out, const void* size, int32_t owner,
                                             const void* name, bool autoOnly, bool buildableOnly, const void* table,
                                             bool flag);

locate::DesignUpkeepLocations g_designUpkeep;
CalcUpkeepFn g_origCalcUpkeep = nullptr;
ApplyGlobalMultFn g_origApplyGlobal = nullptr;
ApplyPerResMultFn g_origApplyPerRes = nullptr;
GetLatestDesignFn g_origGetLatestDesign = nullptr;

bool g_designUpkeepOn = false;
bool g_designUpkeepVerify = false;
bool g_latestDesignCacheOn = false;
bool g_latestDesignCacheVerify = false;

devstats::Counter g_onceKept{0}, g_onceComputed{0};
std::atomic<uint64_t> g_onceMismatches{0};
devstats::Counter g_latestKept{0}, g_latestAsked{0}, g_valueKept{0}, g_valueAsked{0};
std::atomic<uint64_t> g_latestMismatches{0}, g_valueMismatches{0};

thread_local guicache::UpkeepOnceState t_upkeepOnce;

uint64_t __fastcall ApplyGlobalMultHook(void* unit, const void* category, const void* scope, const void* modifier,
                                        int64_t* sum, void* tooltip) {
    auto& o = t_upkeepOnce;
    if (!o.active || tooltip || _ReturnAddress() != g_designUpkeep.globalReturn)
        return g_origApplyGlobal(unit, category, scope, modifier, sum, tooltip);
    if (o.OnGlobal(category, sum))
        return 0;
    return g_origApplyGlobal(unit, category, scope, modifier, sum, tooltip);
}

uint64_t __fastcall ApplyPerResMultHook(void* unit, const void* category, const void* scope, const void* resource,
                                        const void* modifier, int64_t* sum, void* tooltip) {
    auto& o = t_upkeepOnce;
    if (!o.active || tooltip || _ReturnAddress() != g_designUpkeep.resourceReturn)
        return g_origApplyPerRes(unit, category, scope, resource, modifier, sum, tooltip);
    if (o.skipResource) {
        o.skipResource = false;
        return 0;
    }
    const uint64_t res = g_origApplyPerRes(unit, category, scope, resource, modifier, sum, tooltip);
    if (!o.OnResourceDone(category, *sum) && g_onceMismatches.fetch_add(1, std::memory_order_relaxed) < 10) {
        Log(LogLevel::Error, "design_upkeep", "MISMATCH category multipliers: got %lld, expected %lld",
            static_cast<long long>(*sum), static_cast<long long>(o.expectedSum));
    }
    return res;
}

struct UpkeepOnceScope {
    guicache::UpkeepOnceState& o;
    bool nested;
    guicache::UpkeepOnceState saved;
    explicit UpkeepOnceScope(bool enable, bool verify) : o(t_upkeepOnce), nested(t_upkeepOnce.active) {
        if (nested)
            saved = o;
        o.active = enable;
        o.verify = verify;
        o.skipResource = false;
        o.checkVerify = false;
        o.count = 0;
        o.pendingCategory = nullptr;
        o.kept = 0;
        o.computed = 0;
        o.mismatches = 0;
    }
    ~UpkeepOnceScope() {
        if (o.kept)
            g_onceKept.fetch_add(o.kept, std::memory_order_relaxed);
        if (o.computed)
            g_onceComputed.fetch_add(o.computed, std::memory_order_relaxed);
        if (nested)
            o = saved;
        else
            o.active = false;
    }
};

struct DesignValueEntry {
    const void* stage = nullptr;
    const void* modifier = nullptr;
    const void* resource = nullptr;
    int64_t mult = 0;
    int32_t country = 0;
    uint64_t generation = 0;
    uint64_t built = 0;
    int64_t value = 0;
};
constexpr size_t kDesignValueSlots = 2048;
DesignValueEntry g_designValues[kDesignValueSlots];

struct LatestDesignEntry {
    const void* country = nullptr;
    const void* size = nullptr;
    const void* name = nullptr;
    int32_t owner = 0;
    uint32_t flags = 0;
    uint64_t generation = 0;
    uint64_t built = 0;
    uint64_t result = 0;
};
constexpr size_t kLatestDesignSlots = 1024;
LatestDesignEntry g_latestDesigns[kLatestDesignSlots];

std::atomic<DWORD> g_guiCacheThread{0};
inline bool IsGuiCacheThread() {
    const DWORD tid = GetCurrentThreadId();
    DWORD owner = g_guiCacheThread.load(std::memory_order_relaxed);
    if (owner == 0 && g_guiCacheThread.compare_exchange_strong(owner, tid))
        owner = tid;
    return owner == tid;
}

int64_t* __fastcall CalcUpkeepResourceHook(const void* unit, int64_t* out, const void* resource, int64_t mult,
                                           void* tooltip) {
    if (tooltip)
        return g_origCalcUpkeep(unit, out, resource, mult, tooltip);

    if (g_latestDesignCacheOn && InGuiContext() && IsGuiCacheThread()) {
        const auto* u = static_cast<const uint8_t*>(unit);
        const int32_t country = At<int32_t>(u, 0x0);
        const void* stage = At<const void*>(u, 0x8);
        const void* modifier = At<const void*>(u, 0x10);
        const uint64_t now = GetTickCount64();
        const auto actions = guicache::SampleInput(now);
        const uint64_t gen = GuiCacheGeneration();
        uint64_t h = guicache::Mix(reinterpret_cast<uintptr_t>(stage), reinterpret_cast<uintptr_t>(modifier));
        h = guicache::Mix(h, reinterpret_cast<uintptr_t>(resource));
        h = guicache::Mix(h, static_cast<uint64_t>(mult) ^ (static_cast<uint64_t>(static_cast<uint32_t>(country)) << 32));
        DesignValueEntry* spare = nullptr;
        DesignValueEntry* e = guicache::FindWay(
            g_designValues, h,
            [&](const DesignValueEntry& x) {
                return x.stage == stage && x.modifier == modifier && x.resource == resource && x.mult == mult &&
                       x.country == country;
            },
            &spare);
        if (e && guicache::Fresh(e->generation, e->built, gen, now, guicache::kDesignAgeMs, actions)) {
            if (!g_latestDesignCacheVerify) {
                *out = e->value;
                g_valueKept.fetch_add(1, std::memory_order_relaxed);
                return out;
            }
            UpkeepOnceScope scope(g_designUpkeepOn, g_designUpkeepVerify);
            g_origCalcUpkeep(unit, out, resource, mult, nullptr);
            g_valueAsked.fetch_add(1, std::memory_order_relaxed);
            if (*out != e->value && g_valueMismatches.fetch_add(1, std::memory_order_relaxed) < 10) {
                Log(LogLevel::Error, "latest_design_cache", "MISMATCH upkeep value: cached=%lld engine=%lld",
                    static_cast<long long>(e->value), static_cast<long long>(*out));
            }
            e->value = *out;
            e->built = now;
            return out;
        }
        UpkeepOnceScope scope(g_designUpkeepOn, g_designUpkeepVerify);
        g_origCalcUpkeep(unit, out, resource, mult, nullptr);
        g_valueAsked.fetch_add(1, std::memory_order_relaxed);
        DesignValueEntry* slot = e ? e : spare;
        slot->stage = stage;
        slot->modifier = modifier;
        slot->resource = resource;
        slot->mult = mult;
        slot->country = country;
        slot->generation = gen;
        slot->built = now;
        slot->value = *out;
        return out;
    }

    UpkeepOnceScope scope(g_designUpkeepOn, g_designUpkeepVerify);
    return g_origCalcUpkeep(unit, out, resource, mult, nullptr);
}

void* __fastcall GetLatestShipDesignHook(const void* country, uint64_t* out, const void* size, int32_t owner,
                                         const void* name, bool autoOnly, bool buildableOnly, const void* table,
                                         bool flag) {
    if (!g_latestDesignCacheOn || table != nullptr || !InGuiContext() || !IsGuiCacheThread())
        return g_origGetLatestDesign(country, out, size, owner, name, autoOnly, buildableOnly, table, flag);

    const uint32_t flags = (autoOnly ? 1u : 0u) | (buildableOnly ? 2u : 0u) | (flag ? 4u : 0u);
    const uint64_t now = GetTickCount64();
    const auto actions = guicache::SampleInput(now);
    const uint64_t gen = GuiCacheGeneration();
    uint64_t h = guicache::Mix(reinterpret_cast<uintptr_t>(country), reinterpret_cast<uintptr_t>(size));
    h = guicache::Mix(h, reinterpret_cast<uintptr_t>(name));
    h = guicache::Mix(h, static_cast<uint64_t>(static_cast<uint32_t>(owner)) | (static_cast<uint64_t>(flags) << 32));
    LatestDesignEntry* spare = nullptr;
    LatestDesignEntry* e = guicache::FindWay(
        g_latestDesigns, h,
        [&](const LatestDesignEntry& x) {
            return x.country == country && x.size == size && x.name == name && x.owner == owner && x.flags == flags;
        },
        &spare);
    if (e && guicache::Fresh(e->generation, e->built, gen, now, guicache::kDesignAgeMs, actions)) {
        if (!g_latestDesignCacheVerify) {
            *out = e->result;
            g_latestKept.fetch_add(1, std::memory_order_relaxed);
            return out;
        }
        void* r = g_origGetLatestDesign(country, out, size, owner, name, autoOnly, buildableOnly, table, flag);
        g_latestAsked.fetch_add(1, std::memory_order_relaxed);
        if (*out != e->result && g_latestMismatches.fetch_add(1, std::memory_order_relaxed) < 10) {
            Log(LogLevel::Error, "latest_design_cache", "MISMATCH latest design: cached=%llu engine=%llu",
                static_cast<unsigned long long>(e->result), static_cast<unsigned long long>(*out));
        }
        e->result = *out;
        e->built = now;
        return r;
    }
    void* r = g_origGetLatestDesign(country, out, size, owner, name, autoOnly, buildableOnly, table, flag);
    g_latestAsked.fetch_add(1, std::memory_order_relaxed);
    LatestDesignEntry* slot = e ? e : spare;
    slot->country = country;
    slot->size = size;
    slot->name = name;
    slot->owner = owner;
    slot->flags = flags;
    slot->generation = gen;
    slot->built = now;
    slot->result = *out;
    return r;
}

// ---- ui_power_cache (CFleet::CalcMilitaryPower in GUI context) ----

struct PowerCacheEntry {
    const void* fleet = nullptr;
    uint64_t shipsPtr = 0;
    int32_t shipCount = 0;
    int32_t modeAndCached = 0;
    uint64_t generation = 0;
    uint64_t built = 0;
    int64_t power = 0;
};
constexpr size_t kPowerCacheSlots = 512;
PowerCacheEntry g_uiPowerCache[kPowerCacheSlots];
bool g_uiPowerCacheOn = false;
size_t g_uiPowerShipsOff = 0;
size_t g_uiPowerCountOff = 0;
fleetoverflow::PowerFn g_origUiPower = nullptr;
devstats::Counter g_uiPowerKept{0}, g_uiPowerAsked{0};

bool ReadFleetShipsSafe(const uint8_t* fleet, uint64_t* shipsPtr, int32_t* count) {
    __try {
        *shipsPtr = *reinterpret_cast<const uint64_t*>(fleet + g_uiPowerShipsOff);
        *count = *reinterpret_cast<const int32_t*>(fleet + g_uiPowerCountOff);
        return *count >= 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TryUiPowerCache(uint8_t* fleet, int64_t* out, int mode, bool cached) {
    if (!g_uiPowerCacheOn || !InGuiContext() || !IsGuiCacheThread())
        return false;
    uint64_t shipsPtr = 0;
    int32_t count = 0;
    if (!ReadFleetShipsSafe(fleet, &shipsPtr, &count))
        return false;
    const uint64_t now = GetTickCount64();
    const uint64_t gen = GuiCacheGeneration();
    const int32_t mc = (mode << 1) | (cached ? 1 : 0);
    auto& e = g_uiPowerCache[(reinterpret_cast<uintptr_t>(fleet) >> 6) % kPowerCacheSlots];
    if (e.built && e.fleet == fleet && e.shipsPtr == shipsPtr && e.shipCount == count && e.modeAndCached == mc &&
        e.generation == gen && now - e.built < guicache::kPowerAgeMs) {
        *out = e.power;
        g_uiPowerKept.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    return false;
}

void StoreUiPowerCache(uint8_t* fleet, int mode, bool cached, int64_t power) {
    if (!g_uiPowerCacheOn || !InGuiContext() || !IsGuiCacheThread())
        return;
    uint64_t shipsPtr = 0;
    int32_t count = 0;
    if (!ReadFleetShipsSafe(fleet, &shipsPtr, &count))
        return;
    const uint64_t now = GetTickCount64();
    const uint64_t gen = GuiCacheGeneration();
    auto& e = g_uiPowerCache[(reinterpret_cast<uintptr_t>(fleet) >> 6) % kPowerCacheSlots];
    e.fleet = fleet;
    e.shipsPtr = shipsPtr;
    e.shipCount = count;
    e.modeAndCached = (mode << 1) | (cached ? 1 : 0);
    e.generation = gen;
    e.built = now;
    e.power = power;
    g_uiPowerAsked.fetch_add(1, std::memory_order_relaxed);
}

int64_t* __fastcall UiPowerCacheHook(uint8_t* fleet, int64_t* out, int mode, bool cached) {
    if (TryUiPowerCache(fleet, out, mode, cached))
        return out;
    int64_t* r = g_origUiPower(fleet, out, mode, cached);
    StoreUiPowerCache(fleet, mode, cached, *out);
    return r;
}

// ---- fleet_upgrade_cache & cursor_path_cache ----

using CanAffordUpgradeFn = bool(__fastcall*)(const uint8_t* fleet, game::String* reason);
using CalcCanMoveToFn = bool(__fastcall*)(const void* manager, const void* system, void* aiCache, void* reason);

locate::GuiCacheLocations g_guiLoc;
CanAffordUpgradeFn g_origCanAffordUpgrade = nullptr;
CalcCanMoveToFn g_origCalcCanMoveTo = nullptr;
bool g_upgradeCacheOn = false, g_upgradeCacheVerify = false;
bool g_cursorPathCacheOn = false, g_cursorPathCacheVerify = false;
devstats::Counter g_upgradeKept{0}, g_upgradeAsked{0}, g_pathKept{0}, g_pathAsked{0};
std::atomic<uint64_t> g_upgradeMismatches{0}, g_pathMismatches{0};

struct UpgradeCacheEntry {
    bool valid = false;
    const void* fleet = nullptr;
    uint64_t shipsPtr = 0;
    int32_t count = 0;
    bool withReason = false;
    uint64_t generation = 0;
    uint64_t actionsEpoch = 0;
    uint64_t built = 0;
    bool result = false;
    std::string reason;
};
constexpr size_t kUpgradeCacheSlots = 32;
UpgradeCacheEntry g_upgradeCache[kUpgradeCacheSlots];

bool __fastcall CanAffordUpgradeHook(const uint8_t* fleet, game::String* reason) {
    if (!g_upgradeCacheOn || _ReturnAddress() != g_guiLoc.upgradeBtnReturn)
        return g_origCanAffordUpgrade(fleet, reason);
    uint64_t shipsPtr = 0;
    int32_t count = 0;
    if (!IsGuiCacheThread() || (reason && reason->size != 0) || !ReadFleetShipsSafe(fleet, &shipsPtr, &count)) {
        g_upgradeAsked.fetch_add(1, std::memory_order_relaxed);
        return g_origCanAffordUpgrade(fleet, reason);
    }
    const uint64_t now = GetTickCount64();
    const auto actions = guicache::SampleInput(now);
    const uint64_t gen = GuiCacheGeneration();
    const bool settled = now - actions.changedMs >= guicache::kSettleMs;
    auto& e = g_upgradeCache[(reinterpret_cast<uintptr_t>(fleet) >> 6) % kUpgradeCacheSlots];
    const bool same = e.valid && e.fleet == fleet && e.shipsPtr == shipsPtr && e.count == count &&
                      e.withReason == (reason != nullptr) && e.generation == gen && e.actionsEpoch == actions.epoch;
    if (same && settled && now - e.built < guicache::kUpgradeAgeMs) {
        if (!g_upgradeCacheVerify) {
            if (reason)
                reinterpret_cast<game::AssignFn>(g_guiLoc.stringAssign)(reason, e.reason.data(), e.reason.size());
            g_upgradeKept.fetch_add(1, std::memory_order_relaxed);
            return e.result;
        }
        const bool res = g_origCanAffordUpgrade(fleet, reason);
        g_upgradeAsked.fetch_add(1, std::memory_order_relaxed);
        const bool eq = res == e.result &&
                        (!reason || (reason->size == e.reason.size() &&
                                     memcmp(reason->data(), e.reason.data(), e.reason.size()) == 0));
        if (!eq && g_upgradeMismatches.fetch_add(1, std::memory_order_relaxed) < 10) {
            Log(LogLevel::Error, "fleet_upgrade_cache", "MISMATCH: cached=%d engine=%d", e.result ? 1 : 0,
                res ? 1 : 0);
        }
        e.result = res;
        if (reason)
            e.reason.assign(reason->data(), reason->size);
        e.built = now;
        return res;
    }
    const bool res = g_origCanAffordUpgrade(fleet, reason);
    g_upgradeAsked.fetch_add(1, std::memory_order_relaxed);
    e.valid = settled;
    if (settled) {
        e.fleet = fleet;
        e.shipsPtr = shipsPtr;
        e.count = count;
        e.withReason = reason != nullptr;
        e.generation = gen;
        e.actionsEpoch = actions.epoch;
        e.built = now;
        e.result = res;
        if (reason)
            e.reason.assign(reason->data(), reason->size);
        else
            e.reason.clear();
    }
    return res;
}

struct CursorPathEntry {
    const void* manager = nullptr;
    const void* system = nullptr;
    uint64_t generation = 0;
    uint64_t built = 0;
    bool result = false;
};
constexpr size_t kCursorPathSlots = 64;
CursorPathEntry g_cursorPathCache[kCursorPathSlots];

bool __fastcall CalcCanMoveToHook(const void* manager, const void* system, void* aiCache, void* reason) {
    if (!g_cursorPathCacheOn || aiCache || reason)
        return g_origCalcCanMoveTo(manager, system, aiCache, reason);
    void* ret = _ReturnAddress();
    if (ret != g_guiLoc.cursorReturn && (!g_guiLoc.hoverReturn || ret != g_guiLoc.hoverReturn))
        return g_origCalcCanMoveTo(manager, system, aiCache, reason);
    if (!IsGuiCacheThread()) {
        g_pathAsked.fetch_add(1, std::memory_order_relaxed);
        return g_origCalcCanMoveTo(manager, system, aiCache, reason);
    }
    const uint64_t now = GetTickCount64();
    const uint64_t gen = GuiCacheGeneration();
    const size_t idx = ((reinterpret_cast<uintptr_t>(manager) >> 4) ^
                        ((reinterpret_cast<uintptr_t>(system) >> 4) * 0x9E3779B1u)) %
                       kCursorPathSlots;
    auto& e = g_cursorPathCache[idx];
    if (e.built && e.manager == manager && e.system == system && e.generation == gen &&
        now - e.built < guicache::kPathAgeMs) {
        if (!g_cursorPathCacheVerify) {
            g_pathKept.fetch_add(1, std::memory_order_relaxed);
            return e.result;
        }
        const bool res = g_origCalcCanMoveTo(manager, system, aiCache, reason);
        g_pathAsked.fetch_add(1, std::memory_order_relaxed);
        if (res != e.result && g_pathMismatches.fetch_add(1, std::memory_order_relaxed) < 10) {
            Log(LogLevel::Error, "cursor_path_cache", "MISMATCH: cached=%d engine=%d", e.result ? 1 : 0, res ? 1 : 0);
        }
        e.result = res;
        e.built = now;
        return res;
    }
    const bool res = g_origCalcCanMoveTo(manager, system, aiCache, reason);
    g_pathAsked.fetch_add(1, std::memory_order_relaxed);
    e.manager = manager;
    e.system = system;
    e.generation = gen;
    e.built = now;
    e.result = res;
    return res;
}

// ---- tooltip_cache (CTooltipManager::Update's two virtual call sites) ----

constexpr size_t kTooltipStrings = 4;
constexpr size_t kTooltipStateOff = kTooltipStrings * sizeof(game::String); // 0xC0
constexpr size_t kTooltipStateSize = 0x10;                                  // 0xC0..0xD0

using TooltipProvideFn = bool(__fastcall*)(void* provider, void* object, void* tip);
using TooltipGetHandlerFn = void*(__fastcall*)(void* object);

struct TooltipSnapshot {
    std::string text[kTooltipStrings];
    uint8_t state[kTooltipStateSize]{};
    bool result = false;
};

struct TooltipEntry {
    bool valid = false;
    const void* provider = nullptr;
    const void* fn = nullptr;
    const void* object = nullptr;
    const void* objectVtbl = nullptr;
    size_t beforeSizes[kTooltipStrings]{};
    uint64_t generation = 0;
    uint64_t actionsEpoch = 0;
    POINT cursor{};
    uint64_t built = 0;
    TooltipSnapshot snap;
};

bool g_tooltipCacheOn = false;
bool g_tooltipCacheVerify = false;
uint64_t g_tooltipMaxAgeMs = 250;
TooltipEntry g_ttHandlerEntry, g_ttIdlerEntry;
void* g_ttRealHandler = nullptr;
devstats::Counter g_ttKept{0}, g_ttBuilt{0};
std::atomic<uint64_t> g_ttMismatches{0};

void CaptureTooltip(const void* tip, bool result, TooltipSnapshot& s) {
    const auto* strs = static_cast<const game::String*>(tip);
    for (size_t i = 0; i < kTooltipStrings; ++i)
        s.text[i].assign(strs[i].data(), strs[i].size);
    memcpy(s.state, static_cast<const uint8_t*>(tip) + kTooltipStateOff, kTooltipStateSize);
    s.result = result;
}

void RestoreTooltip(void* tip, const TooltipSnapshot& s) {
    auto assign = reinterpret_cast<game::AssignFn>(g_guiLoc.stringAssign);
    auto* strs = static_cast<game::String*>(tip);
    for (size_t i = 0; i < kTooltipStrings; ++i)
        assign(&strs[i], s.text[i].data(), s.text[i].size());
    memcpy(static_cast<uint8_t*>(tip) + kTooltipStateOff, s.state, kTooltipStateSize);
}

bool SameTooltip(const void* tip, bool result, const TooltipSnapshot& s) {
    if (result != s.result || memcmp(static_cast<const uint8_t*>(tip) + kTooltipStateOff, s.state, kTooltipStateSize) != 0)
        return false;
    const auto* strs = static_cast<const game::String*>(tip);
    for (size_t i = 0; i < kTooltipStrings; ++i) {
        if (strs[i].size != s.text[i].size() || memcmp(strs[i].data(), s.text[i].data(), strs[i].size) != 0)
            return false;
    }
    return true;
}

bool CachedTooltipCall(TooltipEntry& e, void* provider, TooltipProvideFn fn, void* object, void* tip) {
    if (!IsGuiCacheThread() || !tip)
        return fn(provider, object, tip);
    const uint64_t now = GetTickCount64();
    const auto actions = guicache::SampleInput(now);
    const uint64_t gen = GuiCacheGeneration();
    POINT cur{};
    GetCursorPos(&cur);
    const void* objVtbl = object ? *reinterpret_cast<void* const*>(object) : nullptr;
    const auto* strs = static_cast<const game::String*>(tip);
    size_t before[kTooltipStrings];
    for (size_t i = 0; i < kTooltipStrings; ++i)
        before[i] = strs[i].size;

    const bool settled = now - actions.changedMs >= guicache::kSettleMs;
    bool sameBefore = true;
    for (size_t i = 0; i < kTooltipStrings; ++i)
        sameBefore = sameBefore && before[i] == e.beforeSizes[i];
    const bool hit = e.valid && settled && e.provider == provider && e.fn == reinterpret_cast<void*>(fn) &&
                     e.object == object && e.objectVtbl == objVtbl && sameBefore && e.generation == gen &&
                     e.actionsEpoch == actions.epoch && e.cursor.x == cur.x && e.cursor.y == cur.y &&
                     now - e.built < g_tooltipMaxAgeMs;
    if (hit) {
        if (!g_tooltipCacheVerify) {
            RestoreTooltip(tip, e.snap);
            g_ttKept.fetch_add(1, std::memory_order_relaxed);
            return e.snap.result;
        }
        const bool res = fn(provider, object, tip);
        g_ttBuilt.fetch_add(1, std::memory_order_relaxed);
        if (!SameTooltip(tip, res, e.snap) && g_ttMismatches.fetch_add(1, std::memory_order_relaxed) < 10) {
            Log(LogLevel::Error, "tooltip_cache", "MISMATCH (age %llu ms)",
                static_cast<unsigned long long>(now - e.built));
        }
        CaptureTooltip(tip, res, e.snap);
        e.built = now;
        return res;
    }
    const bool res = fn(provider, object, tip);
    g_ttBuilt.fetch_add(1, std::memory_order_relaxed);
    e.valid = settled;
    if (settled) {
        e.provider = provider;
        e.fn = reinterpret_cast<void*>(fn);
        e.object = object;
        e.objectVtbl = objVtbl;
        for (size_t i = 0; i < kTooltipStrings; ++i)
            e.beforeSizes[i] = before[i];
        e.generation = gen;
        e.actionsEpoch = actions.epoch;
        e.cursor = cur;
        e.built = now;
        CaptureTooltip(tip, res, e.snap);
    }
    return res;
}

bool __fastcall StandInHandlerGetTooltip(void* /*standin*/, void* object, void* tip) {
    void* real = g_ttRealHandler;
    if (!real)
        return false;
    auto fn = reinterpret_cast<TooltipProvideFn>((*reinterpret_cast<void***>(real))[0]);
    return CachedTooltipCall(g_ttHandlerEntry, real, fn, object, tip);
}

void* g_ttStandInVtbl[1] = {reinterpret_cast<void*>(&StandInHandlerGetTooltip)};
void* g_ttStandInObj = &g_ttStandInVtbl;

void* __fastcall TooltipGetHandlerHook(void* guiObject) {
    auto fn = reinterpret_cast<TooltipGetHandlerFn>((*reinterpret_cast<void***>(guiObject))[g_guiLoc.ttHandlerSlot]);
    void* real = fn(guiObject);
    if (!real || !g_tooltipCacheOn)
        return real;
    g_ttRealHandler = real;
    return &g_ttStandInObj;
}

bool __fastcall TooltipBuildHook(void* idler, void* guiObject, void* tip) {
    auto fn = reinterpret_cast<TooltipProvideFn>((*reinterpret_cast<void***>(idler))[g_guiLoc.ttBuildSlot]);
    if (!g_tooltipCacheOn)
        return fn(idler, guiObject, tip);
    return CachedTooltipCall(g_ttIdlerEntry, idler, fn, guiObject, tip);
}

bool PatchVirtualCall6(uint8_t* site, void* target) {
    uint8_t* stub = AllocNear(site, 16);
    if (!stub)
        return false;
    uint8_t* w = stub;
    EmitAbsJump(w, target);
    uint8_t patch[6];
    patch[0] = 0xE8;
    int32_t rel = static_cast<int32_t>(stub - (site + 5));
    memcpy(patch + 1, &rel, 4);
    patch[5] = 0x90; // nop
    return WriteCode(site, patch, sizeof(patch));
}

void InstallGuiCaches(HMODULE self, const locate::Image& img) {
    const bool wantOnce = IniOn(self, "speed", "design_upkeep_once", true);
    const bool wantLatest = IniOn(self, "speed", "latest_design_cache", true);
    const bool wantPower = IniOn(self, "speed", "ui_power_cache", true);
    const bool wantUpgrade = IniOn(self, "speed", "fleet_upgrade_cache", true);
    const bool wantPath = IniOn(self, "speed", "cursor_path_cache", true);
    const bool wantTooltip = IniOn(self, "speed", "tooltip_cache", true);
    g_designUpkeepVerify = IniOn(self, "speed", "design_upkeep_once_verify", false);
    g_latestDesignCacheVerify = IniOn(self, "speed", "latest_design_cache_verify", false);
    g_upgradeCacheVerify = IniOn(self, "speed", "fleet_upgrade_cache_verify", false);
    g_cursorPathCacheVerify = IniOn(self, "speed", "cursor_path_cache_verify", false);
    g_tooltipCacheVerify = IniOn(self, "speed", "tooltip_cache_verify", false);
    int ttMs = IniInt(self, "speed", "tooltip_cache_ms", 250);
    g_tooltipMaxAgeMs = ttMs > 0 ? static_cast<uint64_t>(ttMs) : 250;

    if (!wantOnce && !wantLatest && !wantPower && !wantUpgrade && !wantPath && !wantTooltip) {
        Log(LogLevel::Info, "gui_caches", "all off");
        return;
    }

    // 1. design_upkeep_once (exact, simulation + UI)
    std::string error;
    bool calcUpkeepOk = false;
    if (wantOnce || wantLatest) {
        if (locate::LocateDesignUpkeep(img, g_designUpkeep, error)) {
            calcUpkeepOk = RegisterJumpHook("design_upkeep", g_designUpkeep.calcUpkeep, locate::kUpkeepStolenBytes,
                                            reinterpret_cast<void*>(&CalcUpkeepResourceHook),
                                            reinterpret_cast<void**>(&g_origCalcUpkeep), hooks::Role::Around);
            if (calcUpkeepOk && wantOnce) {
                const uint32_t gid = g_hooks.BeginGroup("design_upkeep_once");
                if (RegisterJumpHook("design_upkeep_once", g_designUpkeep.applyGlobalMult,
                                     locate::kApplyGlobalStolenBytes, reinterpret_cast<void*>(&ApplyGlobalMultHook),
                                     reinterpret_cast<void**>(&g_origApplyGlobal), hooks::Role::Filter,
                                     hooks::kFlagNeedsReturnAddress, 0, gid) &&
                    RegisterJumpHook("design_upkeep_once", g_designUpkeep.applyPerResMult,
                                     locate::kApplyPerResStolenBytes, reinterpret_cast<void*>(&ApplyPerResMultHook),
                                     reinterpret_cast<void**>(&g_origApplyPerRes), hooks::Role::Filter,
                                     hooks::kFlagNeedsReturnAddress, 0, gid)) {
                    g_designUpkeepOn = true;
                } else {
                    g_hooks.AbortGroup(gid);
                }
            }
        } else {
            Log(LogLevel::Error, "gui_caches", "design_upkeep: %s; off", error.c_str());
        }
    }

    // 2. Display-only GUI caches
    if (!locate::LocateGuiCaches(img, g_guiLoc, error)) {
        Log(LogLevel::Error, "gui_caches", "%s; GUI caches off", error.c_str());
        return;
    }

    // GUI context hooks (needed by latest_design_cache and ui_power_cache)
    bool guiCtxOk = false;
    if (wantLatest || wantPower) {
        const uint32_t gid = g_hooks.BeginGroup("gui_context");
        if (RegisterJumpHook("gui_context", g_guiLoc.idlerUpdate, locate::kIdlerUpdateHookStolen,
                             reinterpret_cast<void*>(&GuiIdlerUpdateHook),
                             reinterpret_cast<void**>(&g_origIdlerUpdate), hooks::Role::Around, hooks::kFlagNone, 0,
                             gid) &&
            RegisterJumpHook("gui_context", g_guiLoc.sessionUpdate, locate::kSessionUpdateStolen,
                             reinterpret_cast<void*>(&GuiSessionUpdateHook),
                             reinterpret_cast<void**>(&g_origSessionUpdate), hooks::Role::Around, hooks::kFlagNone, 0,
                             gid)) {
            guiCtxOk = true;
        } else {
            g_hooks.AbortGroup(gid);
        }
    }

    if (wantLatest && guiCtxOk && g_guiLoc.latestDesign && calcUpkeepOk) {
        if (RegisterJumpHook("latest_design_cache", g_guiLoc.latestDesign, locate::kLatestDesignStolen,
                             reinterpret_cast<void*>(&GetLatestShipDesignHook),
                             reinterpret_cast<void**>(&g_origGetLatestDesign), hooks::Role::Filter)) {
            g_latestDesignCacheOn = true;
        }
    }

    // Fleet ships/count offsets read directly from CFleet::CalcMilitaryPower (verified by fleetoverflow.h).
    g_uiPowerShipsOff = static_cast<size_t>(locate::Disp32(g_guiLoc.calcMilPower + 80));
    g_uiPowerCountOff = static_cast<size_t>(locate::Disp32(g_guiLoc.calcMilPower + 66));

    if (wantPower && guiCtxOk) {
        // Role::Filter wraps FleetPowerHook (Role::Replace) when both are installed, regardless of order.
        if (RegisterJumpHook("ui_power_cache", g_guiLoc.calcMilPower, locate::kGuiMilPowerStolen,
                             reinterpret_cast<void*>(&UiPowerCacheHook), reinterpret_cast<void**>(&g_origUiPower),
                             hooks::Role::Filter)) {
            g_uiPowerCacheOn = true;
        }
    }

    if (wantUpgrade) {
        if (RegisterJumpHook("fleet_upgrade_cache", g_guiLoc.canAffordUpgrade, locate::kCanAffordUpgradeHookStolen,
                             reinterpret_cast<void*>(&CanAffordUpgradeHook),
                             reinterpret_cast<void**>(&g_origCanAffordUpgrade), hooks::Role::Filter,
                             hooks::kFlagNeedsReturnAddress)) {
            g_upgradeCacheOn = true;
        }
    }

    if (wantPath) {
        if (RegisterJumpHook("cursor_path_cache", g_guiLoc.calcCanMoveTo, locate::kCalcCanMoveToStolen,
                             reinterpret_cast<void*>(&CalcCanMoveToHook), reinterpret_cast<void**>(&g_origCalcCanMoveTo),
                             hooks::Role::Filter, hooks::kFlagNeedsReturnAddress)) {
            g_cursorPathCacheOn = true;
        }
    }

    if (wantTooltip) {
        if (PatchVirtualCall6(g_guiLoc.ttHandlerSite, reinterpret_cast<void*>(&TooltipGetHandlerHook)) &&
            PatchVirtualCall6(g_guiLoc.ttBuildSite, reinterpret_cast<void*>(&TooltipBuildHook))) {
            g_tooltipCacheOn = true;
        }
    }

    Log(LogLevel::Info, "gui_caches",
        "installed: design_upkeep_once=%d latest_design=%d ui_power=%d fleet_upgrade=%d cursor_path=%d tooltip=%d",
        g_designUpkeepOn ? 1 : 0, g_latestDesignCacheOn ? 1 : 0, g_uiPowerCacheOn ? 1 : 0, g_upgradeCacheOn ? 1 : 0,
        g_cursorPathCacheOn ? 1 : 0, g_tooltipCacheOn ? 1 : 0);
}

#ifdef SEF_DEV_STATS
void LogGuiCacheStats() {
    if (!g_designUpkeepOn && !g_latestDesignCacheOn && !g_uiPowerCacheOn && !g_upgradeCacheOn && !g_cursorPathCacheOn &&
        !g_tooltipCacheOn)
        return;
    Log(LogLevel::Stats, "gui_caches",
        "once_kept=%llu once_comp=%llu latest_kept=%llu val_kept=%llu power_kept=%llu upgrade_kept=%llu "
        "path_kept=%llu tooltip_kept=%llu",
        g_onceKept.load(), g_onceComputed.load(), g_latestKept.load(), g_valueKept.load(), g_uiPowerKept.load(),
        g_upgradeKept.load(), g_pathKept.load(), g_ttKept.load());
}
#endif
