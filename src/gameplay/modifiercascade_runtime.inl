// [gameplay] modifier_cascade_gate (opt-in, off by default, in multiplayer checksum):
// Holds country-wide and relay-network modifier invalidation cascades at their three call sites,
// rebuilds the parent node synchronously after AddInvalid registers it, hashes its entries and
// parent records as unordered sets, and invalidates children only when the rebuilt content changed.
// Included by dllmain.cpp.

using ModInvChildFn = void(__fastcall*)(void* node, uint32_t mask);
using ModNodeUpdateFn = void(__fastcall*)(void* node);
using ModAddInvalidFn = void(__fastcall*)(void* mgr, uint32_t nodeId, uint32_t cat);

locate::ModifierCascadeLocations g_modCascade;
ModInvChildFn g_origModInvChild = nullptr;
ModAddInvalidFn g_origModAddInvalid = nullptr;
bool g_modCascadeOn = false;
uintptr_t g_modCodeBegin = 0, g_modCodeEnd = 0;

devstats::Counter g_cascadeHeld{0}, g_cascadeUnchanged{0}, g_cascadeChanged{0}, g_cascadeMasked{0};

thread_local void* t_cascadeHeldNode = nullptr;
thread_local uint64_t t_cascadePreHash = 0;
thread_local void* t_cascadeRebuildingNode = nullptr;

// Reads a CPdxModifierName's content hash via virtual slot 5 (CalcHash).
uint64_t ModNameHashSafe(void* name) {
    if (!name)
        return 0;
    __try {
        const auto* vt = *reinterpret_cast<const uintptr_t* const*>(name);
        const uintptr_t fn = vt[5]; // CPdxModifierName::CalcHash
        if (fn < g_modCodeBegin || fn >= g_modCodeEnd)
            return reinterpret_cast<uintptr_t>(name);
        return static_cast<uint64_t>(reinterpret_cast<uint32_t(__fastcall*)(void*)>(fn)(name)) + 1ull;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return reinterpret_cast<uintptr_t>(name);
    }
}

uint64_t HashModifierNodeSafe(const void* node) {
    constexpr size_t kNodeMod = 0x50;
    constexpr size_t kEntries = 0x38, kEntryCount = 0x44, kEntrySize = 0x10, kEntryType = 0x8;
    constexpr size_t kParents = 0x90, kParentCount = 0x9C, kParentSize = 0x20;
    constexpr size_t kParentMult = 0x8, kParentName = 0x10, kParentCat = 0x18;
    __try {
        const auto* m = static_cast<const uint8_t*>(node) + kNodeMod;
        const int n = *reinterpret_cast<const int32_t*>(m + kEntryCount);
        const uint8_t* e = *reinterpret_cast<const uint8_t* const*>(m + kEntries);
        uint64_t h = modifiercascade::Mix64(static_cast<uint64_t>(n) * 0x9E3779B97F4A7C15ull);
        for (int i = 0; i < n; ++i) {
            const uint64_t val = *reinterpret_cast<const uint64_t*>(e + static_cast<size_t>(i) * kEntrySize);
            const uint32_t ty = *reinterpret_cast<const uint32_t*>(e + static_cast<size_t>(i) * kEntrySize + kEntryType);
            h += modifiercascade::Mix64(val * 0x9E3779B97F4A7C15ull + ty);
        }
        const int pn = *reinterpret_cast<const int32_t*>(m + kParentCount);
        const uint8_t* pr = *reinterpret_cast<const uint8_t* const*>(m + kParents);
        h += modifiercascade::Mix64(static_cast<uint64_t>(pn) * 0xC2B2AE3D27D4EB4Full);
        for (int i = 0; i < pn; ++i) {
            const uint8_t* p = pr + static_cast<size_t>(i) * kParentSize;
            uint64_t r = modifiercascade::Mix64(*reinterpret_cast<const uint64_t*>(p + kParentMult) + 0x1234567ull);
            r = modifiercascade::Mix64(r ^ ModNameHashSafe(*reinterpret_cast<void* const*>(p + kParentName)));
            r = modifiercascade::Mix64(r ^ *reinterpret_cast<const uint32_t*>(p + kParentCat));
            h += r;
        }
        return h;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void __fastcall ModInvChildHook(void* node, uint32_t mask) {
    if (node == t_cascadeRebuildingNode) {
        // Masked cascade fired by our synchronous rebuild of a held node: let the content hash decide.
        g_cascadeMasked.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (mask == 0xFFFFFFFFu && t_cascadeHeldNode == nullptr) {
        void* ret = _ReturnAddress();
        if (ret == g_modCascade.gateReturn[0] || ret == g_modCascade.gateReturn[1] ||
            ret == g_modCascade.gateReturn[2]) {
            t_cascadePreHash = HashModifierNodeSafe(node);
            t_cascadeHeldNode = node;
            g_cascadeHeld.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    g_origModInvChild(node, mask);
}

void __fastcall ModAddInvalidHook(void* mgr, uint32_t nodeId, uint32_t cat) {
    g_origModAddInvalid(mgr, nodeId, cat);
    if (void* node = t_cascadeHeldNode) {
        const uint64_t preHash = t_cascadePreHash;
        t_cascadeHeldNode = nullptr;
        void* prevRebuilding = t_cascadeRebuildingNode;
        t_cascadeRebuildingNode = node;
        reinterpret_cast<ModNodeUpdateFn>(g_modCascade.nodeUpdate)(node);
        t_cascadeRebuildingNode = prevRebuilding;
        const uint64_t postHash = HashModifierNodeSafe(node);
        if (postHash != preHash || preHash == 0) {
            g_cascadeChanged.fetch_add(1, std::memory_order_relaxed);
            g_origModInvChild(node, 0xFFFFFFFFu);
        } else {
            g_cascadeUnchanged.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

void InstallModifierCascade(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "gameplay", "modifier_cascade_gate", false)) {
        Log(LogLevel::Info, "modifier_cascade", "off (modifier_cascade_gate=0)");
        return;
    }
    if (!img.code.empty()) {
        g_modCodeBegin = reinterpret_cast<uintptr_t>(img.code.front().begin);
        g_modCodeEnd = reinterpret_cast<uintptr_t>(img.code.front().end);
    }
    std::string error;
    if (!locate::LocateModifierCascade(img, g_modCascade, error)) {
        Log(LogLevel::Error, "modifier_cascade", "%s; off", error.c_str());
        return;
    }
    const uint32_t gid = g_hooks.BeginGroup("modifier_cascade");
    if (!RegisterJumpHook("modifier_cascade", g_modCascade.invalidateHookAt, locate::kInvChildStolenBytes,
                          reinterpret_cast<void*>(&ModInvChildHook), reinterpret_cast<void**>(&g_origModInvChild),
                          hooks::Role::Filter, hooks::kFlagNeedsReturnAddress, 0, gid) ||
        !RegisterJumpHook("modifier_cascade", g_modCascade.addInvalid, locate::kAddInvalidStolenBytes,
                          reinterpret_cast<void*>(&ModAddInvalidHook), reinterpret_cast<void**>(&g_origModAddInvalid),
                          hooks::Role::Around, hooks::kFlagNone, 0, gid)) {
        g_hooks.AbortGroup(gid);
        Log(LogLevel::Error, "modifier_cascade", "failed to install hooks; off");
        return;
    }
    g_modCascadeOn = true;
    Log(LogLevel::Info, "modifier_cascade",
        "hooks installed (InvalidateChildren +%llX, AddInvalid +%llX, Update +%llX)",
        Rva(g_modCascade.invalidateChildren), Rva(g_modCascade.addInvalid), Rva(g_modCascade.nodeUpdate));
}

#ifdef SEF_DEV_STATS
void LogModifierCascadeStats() {
    if (!g_modCascadeOn)
        return;
    Log(LogLevel::Stats, "modifier_cascade", "held=%llu unchanged=%llu changed=%llu masked=%llu", g_cascadeHeld.load(),
        g_cascadeUnchanged.load(), g_cascadeChanged.load(), g_cascadeMasked.load());
}
#endif
