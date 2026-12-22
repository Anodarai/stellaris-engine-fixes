// [speed] fast_modifier_clone (4.6.0+, off by default): every parent record a modifier rebuild adds
// holds a deep copy of its source (CPdxModifier::Clone, Steam 4.6.2 +2D87C0). One country modifier
// is copied once for each of its planets, pops, fleets, ships and leaders, at each rebuild. The copy
// is a CPdxRefCountedModifier that nothing writes to after AddModifierInternal stores it, and the
// game already shares such copies (a record's own records are copied by raising their refcount).
//
// The hook shares one copy per source and thread: when AddModifierInternal's two record calls copy
// a source whose fields (modifierclone.h) still equal what they were when the snapshot was made, it
// raises the snapshot's refcount and returns it instead of a new copy. The snapshot holds a reference
// to every object it copied, so equal bytes mean equal objects. Other callers of Clone are untouched.
//
// fast_modifier_clone_verify=1: the game always gets its own fresh copy; each copy that would have
// been shared is compared with the snapshot (header, types, entries, records). The first difference
// logs an ERROR and turns the sharing off. Included by dllmain.cpp.

modclone::Locations g_modClone;
const modclone::Layout g_modCloneLayout{};
using ModCloneFn = uint8_t*(__fastcall*)(const uint8_t* src, void* alloc);
using ModRefFn = void*(__fastcall*)(uint8_t* mod, void* alloc);
ModCloneFn g_origModClone = nullptr;
ModRefFn g_modBump = nullptr, g_modRelease = nullptr;
bool g_modCloneVerify = false;
std::atomic<bool> g_modCloneOff{false};
std::atomic<uint32_t> g_modCloneEpoch{1};
// Totals, added to from each thread's own counts every few thousand copies (no shared cache line
// written per copy). `verified` and `mismatches` are exact; the verify mode acts on them.
std::atomic<uint64_t> g_modCloneShared{0}, g_modCloneMade{0}, g_modCloneStale{0}, g_modCloneKept{0},
    g_modCloneOther{0}, g_modCloneVerified{0}, g_modCloneMismatches{0};

struct ModCloneSlot {
    const uint8_t* src;
    uint8_t* snap; // holds one reference
    modclone::State state;
    modclone::Shape shape;
    uint32_t epoch;
    bool used; // shared (or verified) since it was made or last kept its slot
};

struct ModCloneThread {
    ModCloneSlot slots[modclone::kSlots];
    uint64_t shared, made, stale, kept, pending;
};

thread_local ModCloneThread* t_modClone = nullptr;

void ModCloneFlush(ModCloneThread& t) {
    g_modCloneShared.fetch_add(t.shared, std::memory_order_relaxed);
    g_modCloneMade.fetch_add(t.made, std::memory_order_relaxed);
    g_modCloneStale.fetch_add(t.stale, std::memory_order_relaxed);
    g_modCloneKept.fetch_add(t.kept, std::memory_order_relaxed);
    t.shared = t.made = t.stale = t.kept = t.pending = 0;
}

void ModCloneDisable(const char* why) {
    if (!g_modCloneOff.exchange(true))
        Log(LogLevel::Error, "modifier_clone", "%s; sharing off, every copy is the game's again", why);
}

// A copy we may share: the refcounted modifier, whose vtable raises and drops the count.
inline bool ModCloneShareable(const uint8_t* mod) {
    const auto* vt = *reinterpret_cast<uint8_t* const* const*>(mod);
    return vt[modclone::kBumpSlot / 8] == g_modClone.bump && vt[modclone::kReleaseSlot / 8] == g_modClone.release;
}

uint8_t* ModCloneRun(const uint8_t* src, void* alloc) {
    const auto& L = g_modCloneLayout;
    uint8_t* fresh = nullptr;
    __try {
        if (!t_modClone) {
            t_modClone = static_cast<ModCloneThread*>(calloc(1, sizeof(ModCloneThread)));
            if (!t_modClone)
                return g_origModClone(src, alloc);
        }
        ModCloneThread& t = *t_modClone;
        if (++t.pending >= 4096)
            ModCloneFlush(t);
        ModCloneSlot& s = t.slots[modclone::SlotOf(src)];
        const uint32_t epoch = g_modCloneEpoch.load(std::memory_order_acquire);
        if (s.snap && s.epoch != epoch) // made before a load: leave it alone (never touch it again)
            s.snap = nullptr;
        if (s.snap && s.src == src) {
            if (modclone::Unchanged(s.state, src, L)) {
                if (!modclone::SameShape(modclone::ShapeOf(s.snap, L), s.shape)) {
                    ModCloneDisable("a shared modifier copy was changed after it was handed out");
                    s.snap = nullptr; // keep our reference: someone else may still read it
                    return g_origModClone(src, alloc);
                }
                s.used = true;
                if (g_modCloneVerify) {
                    fresh = g_origModClone(src, alloc);
                    const auto d = modclone::Compare(fresh, s.snap, L);
                    g_modCloneVerified.fetch_add(1, std::memory_order_relaxed);
                    if (d != modclone::kEqual) {
                        g_modCloneMismatches.fetch_add(1, std::memory_order_relaxed);
                        if (!g_modCloneOff.exchange(true))
                            Log(LogLevel::Error, "modifier_clone",
                                "MISMATCH: copy of %p differs from its snapshot in %s (entries %d, records %d); "
                                "sharing off",
                                src, modclone::DiffName(d), s.state.entryCount, s.state.recordCount);
                    }
                    return fresh;
                }
                g_modBump(s.snap, alloc);
                ++t.shared;
                return s.snap;
            }
            ++t.stale;
        } else if (s.snap && s.used) {
            // Second chance: another source maps here, but this snapshot is being reused (a country's,
            // copied for each of its children). Keep it once; a source seen only now and then (a
            // fleet's, copied for its few ships) gets the game's copy instead of evicting it.
            s.used = false;
            ++t.kept;
            return g_origModClone(src, alloc);
        }
        if (s.snap) {
            g_modRelease(s.snap, alloc);
            s.snap = nullptr;
        }
        fresh = g_origModClone(src, alloc);
        if (!fresh || !ModCloneShareable(fresh)) {
            if (fresh)
                ModCloneDisable("CPdxModifier::Clone returned an unexpected type");
            return fresh;
        }
        uint8_t* snap = fresh;
        if (g_modCloneVerify) {
            snap = g_origModClone(src, alloc); // the game never sees the snapshot
            if (!snap || !ModCloneShareable(snap))
                return fresh;
        } else {
            g_modBump(snap, alloc);
        }
        if (!modclone::Save(s.state, src, L)) {
            g_modRelease(snap, alloc);
            return fresh;
        }
        s.src = src;
        s.snap = snap;
        s.shape = modclone::ShapeOf(snap, L);
        s.epoch = epoch;
        s.used = false;
        ++t.made;
        return fresh;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ModCloneDisable("fault reading a modifier");
        return fresh ? fresh : g_origModClone(src, alloc);
    }
}

__declspec(noinline) uint8_t* __fastcall ModCloneHook(const uint8_t* src, void* alloc) {
    const void* ret = _ReturnAddress();
    if ((ret != g_modClone.returns[0] && ret != g_modClone.returns[1]) ||
        g_modCloneOff.load(std::memory_order_relaxed)) {
        if constexpr (devstats::kOn)
            g_modCloneOther.fetch_add(1, std::memory_order_relaxed);
        return g_origModClone(src, alloc);
    }
    return ModCloneRun(src, alloc);
}

// A loaded or new game: snapshots made before it are never used again (nor released: leaking a few
// hundred copies is safer than dropping references across the game's teardown).
void ModCloneNewEpoch() {
    g_modCloneEpoch.fetch_add(1, std::memory_order_release);
}
void ModCloneOnNewGame(uint8_t*, void*) {
    ModCloneNewEpoch();
}
void ModCloneOnLoad(const char*, void*) {
    ModCloneNewEpoch();
}

void InstallModifierClone(HMODULE self, const locate::Image& img) {
    if (!IniOnLogged(self, "speed", "fast_modifier_clone", false, "modifier_clone"))
        return;
    g_modCloneVerify = IniOn(self, "speed", "fast_modifier_clone_verify", false);
    std::string error;
    if (!modclone::Locate(img, g_modClone, error)) {
        if (!locate::IsLoadRequestBuild(img))
            Log(LogLevel::Info, "modifier_clone", "off: needs Stellaris 4.6.0 or later");
        else
            Log(LogLevel::Error, "modifier_clone", "%s; off", error.c_str());
        return;
    }
    g_modBump = reinterpret_cast<ModRefFn>(g_modClone.bump);
    g_modRelease = reinterpret_cast<ModRefFn>(g_modClone.release);
    auto orig = InstallJumpHook(g_modClone.clone, modclone::kCloneStolenBytes, reinterpret_cast<void*>(&ModCloneHook));
    if (!orig) {
        Log(LogLevel::Error, "modifier_clone", "failed to hook CPdxModifier::Clone; off");
        return;
    }
    g_origModClone = reinterpret_cast<ModCloneFn>(orig);
    g_hubs.SubscribeNewGame("modifier_clone", &ModCloneOnNewGame);
    g_hubs.SubscribeLoadSave("modifier_clone", &ModCloneOnLoad);
    Log(LogLevel::Info, "modifier_clone", "on: Clone +%llX, record calls return to +%llX and +%llX%s",
        Rva(g_modClone.clone), Rva(g_modClone.returns[0]), Rva(g_modClone.returns[1]),
        g_modCloneVerify ? ", verifying every shared copy against a fresh one" : "");
}

#ifdef SEF_DEV_STATS
void LogModifierCloneStats() {
    if (!g_origModClone)
        return;
    Log(LogLevel::Stats, "modifier_clone",
        "shared=%llu made=%llu stale=%llu kept=%llu other=%llu verified=%llu mismatches=%llu off=%d (per-thread "
        "counts lag by up to 4096 each)",
        g_modCloneShared.load(), g_modCloneMade.load(), g_modCloneStale.load(), g_modCloneKept.load(),
        g_modCloneOther.load(),
        g_modCloneVerified.load(), g_modCloneMismatches.load(), g_modCloneOff.load());
}
#endif
