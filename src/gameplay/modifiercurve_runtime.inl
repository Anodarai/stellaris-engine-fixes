// [gameplay] multiplicative_modifiers=1: the listed modifier keys combine their sources by multiplying.
//
// Normally every source of a key adds to one total (-50% and -50% make -100%), so stacked reductions
// reach or pass zero. With this on, each source of a listed key applies to what the others left:
// (1 + total) * (1 + value) - 1, so -50% twice is -75%, three times -87.5%, and the total never
// reaches -100% unless one source alone does. Increases on those keys compound the same way
// (+20% twice is +44%). The arithmetic is modifiercurve.h; the three functions that add a source into
// a modifier are hooked (modifiercurve_patterns.h), and every other key goes to the game's own code.
// The game's modifier tree adds a country's total into each planet's and so on; multiplying gives
// the same answer however that tree groups the sources.
//
// Known limits (re/modifier_curve.md): sources that a few functions first add into a temporary
// modifier (a starbase's built-ship modifiers, a system's job and building triggered modifiers,
// federation perks, holdings' jobs) add up among themselves before their sum joins the product; and
// where a reader adds several keys together (as an economic category's upkeep may read its parent
// category's key too; not yet traced), each key is a product but the reader still adds them. Tooltips
// list each source's own value; the totals they show are the products.
//
// It changes the game's results: opt-in, and part of the multiplayer checksum with its key list.

modifiercurve::Locations g_mc;
std::vector<std::string> g_mcKeys;
long g_mcKeysHash = 0; // for the multiplayer checksum, once installed
std::atomic<bool> g_mcOn{false}; // turned off from the next call after a fault
// Vanilla 4.5.2 has about 45,600 modifier keys (most of them shipsize_*), and mods add more; a key
// past this is looked up by name on every add, still correctly. 256 KB.
constexpr uint32_t kMcTypes = 1u << 18;
std::atomic<uint8_t> g_mcState[kMcTypes]; // per key: 0 not looked at yet, 1 listed, 2 not listed

// CPdxModifierEntry: an entry of a modifier's entry array.
struct McEntry {
    int64_t value;
    int32_t type;
    int32_t pad;
};
static_assert(sizeof(McEntry) == 16, "CPdxModifierEntry layout");
using McAddEntryFn = void(__fastcall*)(uint8_t* mod, const McEntry* entry);
using McAddScaledFn = void(__fastcall*)(uint8_t* mod, const McEntry* entry, int64_t scale);
using McAddValueOnlyFn = void(__fastcall*)(uint8_t* mod, const uint8_t* source, int64_t scale);
McAddEntryFn g_mcOrigAdd = nullptr;
McAddScaledFn g_mcOrigScaled = nullptr;
McAddValueOnlyFn g_mcOrigValueOnly = nullptr;

// Copies key `type`'s name (its definition's _Tag) and reads its _Settings flags; false on a fault.
bool McKeyInfo(int32_t type, char (&out)[128], size_t& length, uint32_t& settings) {
    __try {
        const uint8_t* defs = *g_mc.definitions;
        if (!defs || type < 0)
            return false;
        const uint8_t* def = defs + static_cast<size_t>(type) * g_mc.stride;
        const auto* tag = reinterpret_cast<const game::String*>(def);
        size_t n = tag->size < sizeof(out) - 1 ? tag->size : sizeof(out) - 1;
        memcpy(out, tag->data(), n);
        out[n] = 0;
        length = n;
        settings = *reinterpret_cast<const uint32_t*>(def + g_mc.settings);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Whether key `type` is in the list and eligible to multiply. Keys are looked up by name once each,
// on whichever thread first adds one (the modifier tree rebuilds on worker threads); the answer never
// changes, so threads that race on the same key store the same byte.
bool McListed(int32_t type) {
    const uint32_t index = static_cast<uint32_t>(type);
    uint8_t state = index < kMcTypes ? g_mcState[index].load(std::memory_order_relaxed) : 0;
    if (state)
        return state == 1;
    char name[128];
    size_t length = 0;
    uint32_t settings = 0;
    const bool listed = McKeyInfo(type, name, length, settings) &&
                        modifiercurve::Eligible(name, length, settings) &&
                        modifiercurve::Listed(g_mcKeys, name, length);
    if (index < kMcTypes) {
        uint8_t expected = 0;
        if (g_mcState[index].compare_exchange_strong(expected, listed ? 1 : 2, std::memory_order_relaxed) && listed)
            Log(LogLevel::Info, "modifier_curve", "%s (key %d) multiplies its sources", name, type);
    }
    return listed;
}

void McFault(const char* where) {
    if (g_mcOn.exchange(false))
        Log(LogLevel::Error, "modifier_curve", "fault in %s; modifiers add up as the game's from now on", where);
}

// Combines a listed key's source into the modifier's entry for that key. Returns 1 when done (or when
// the key's category is not one this modifier takes, as the game's functions skip it), 0 when the
// modifier has no entry for the key yet, -1 on a fault (nothing written).
int McCombineInPlace(uint8_t* mod, int32_t type, int64_t value, int64_t scale) {
    __try {
        const uint8_t* defs = *g_mc.definitions;
        const uint32_t category =
            *reinterpret_cast<const uint32_t*>(defs + static_cast<size_t>(type) * g_mc.stride + g_mc.category);
        if ((*reinterpret_cast<const uint32_t*>(mod + g_mc.mask) & category) == 0)
            return 1;
        const int32_t* types = *reinterpret_cast<int32_t* const*>(mod + g_mc.types);
        const int32_t count = *reinterpret_cast<const int32_t*>(mod + g_mc.count);
        for (int32_t i = 0; i < count; ++i) {
            if (types[i] != type)
                continue;
            auto* slot = reinterpret_cast<int64_t*>(*reinterpret_cast<uint8_t* const*>(mod + g_mc.entries) +
                                                    static_cast<size_t>(i) * sizeof(McEntry));
            *slot = modifiercurve::Combine(*slot, value, scale);
            return 1;
        }
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// A listed key's source: into its entry, or a new entry holding (1 + value)^scale - 1, appended by
// the game's own function (which also marks the key's definition as used).
bool McAddListed(uint8_t* mod, int32_t type, int64_t value, int64_t scale) {
    const int done = McCombineInPlace(mod, type, value, scale);
    if (done < 0)
        return false;
    if (done == 0) {
        const McEntry fresh{modifiercurve::Combine(0, value, scale), type, 0};
        g_mcOrigAdd(mod, &fresh);
    }
    return true;
}

void __fastcall McAddEntryHook(uint8_t* mod, const McEntry* entry) {
    if (g_mcOn.load(std::memory_order_relaxed) && McListed(entry->type)) {
        if (McAddListed(mod, entry->type, entry->value, modifiercurve::kOne))
            return;
        McFault("AddModifierEntry");
    }
    g_mcOrigAdd(mod, entry);
}

void __fastcall McAddScaledHook(uint8_t* mod, const McEntry* entry, int64_t scale) {
    if (g_mcOn.load(std::memory_order_relaxed) && McListed(entry->type)) {
        if (McAddListed(mod, entry->type, entry->value, scale))
            return;
        McFault("AddModifierEntry (scaled)");
    }
    g_mcOrigScaled(mod, entry, scale);
}

// Each of the source's entries, scaled. The game's function does for each entry exactly what the
// scaled AddModifierEntry does, so a source with a listed key goes entry by entry through that hook.
void __fastcall McAddValueOnlyHook(uint8_t* mod, const uint8_t* source, int64_t scale) {
    if (g_mcOn.load(std::memory_order_relaxed)) {
        const int32_t count = *reinterpret_cast<const int32_t*>(source + g_mc.entryCount);
        const auto* entries = *reinterpret_cast<const McEntry* const*>(source + g_mc.entries);
        bool any = false;
        for (int32_t i = 0; i < count && !any; ++i)
            any = McListed(entries[i].type);
        if (any) {
            for (int32_t i = 0; i < count; ++i)
                McAddScaledHook(mod, &entries[i], scale);
            return;
        }
    }
    g_mcOrigValueOnly(mod, source, scale);
}

constexpr char kMcDefaultKeys[] = "*empire_size*_mult, *_upkeep_mult";

void InstallModifierCurve(HMODULE self, const locate::Image& img) {
    if (!IniOnLogged(self, "gameplay", "multiplicative_modifiers", false, "modifier_curve"))
        return;
    g_mcKeys = modifiercurve::ParseKeys(IniText(self, "gameplay", "multiplicative_modifier_keys", kMcDefaultKeys));
    if (g_mcKeys.empty()) {
        Log(LogLevel::Warn, "modifier_curve", "multiplicative_modifier_keys lists no keys; modifiers add up as the game's");
        return;
    }
    std::string error;
    if (!modifiercurve::Locate(img, g_mc, error)) {
        Log(LogLevel::Error, "modifier_curve", "%s; modifiers add up as the game's", error.c_str());
        return;
    }
    const JumpHook hooks[] = {
        {g_mc.addEntry, modifiercurve::kAddEntryStolen, reinterpret_cast<void*>(&McAddEntryHook)},
        {g_mc.addEntryScaled, modifiercurve::kAddEntryScaledStolen, reinterpret_cast<void*>(&McAddScaledHook)},
        {g_mc.addValueOnly, modifiercurve::kAddValueOnlyStolen, reinterpret_cast<void*>(&McAddValueOnlyHook)},
    };
    uint8_t* tramps[3] = {};
    // From DllMain, before any game code runs: the originals are set before a hook is reached.
    if (!InstallJumpHooks(hooks, 3, tramps)) {
        Log(LogLevel::Error, "modifier_curve", "could not hook the modifier add functions; modifiers add up as the game's");
        return;
    }
    g_mcOrigAdd = reinterpret_cast<McAddEntryFn>(tramps[0]);
    g_mcOrigScaled = reinterpret_cast<McAddScaledFn>(tramps[1]);
    g_mcOrigValueOnly = reinterpret_cast<McAddValueOnlyFn>(tramps[2]);
    g_mcKeysHash = modifiercurve::KeysHash(g_mcKeys);
    g_mcOn = true;
    std::string keys;
    for (const std::string& k : g_mcKeys)
        keys += (keys.empty() ? "" : ", ") + k;
    Log(LogLevel::Info, "modifier_curve", "on: %s multiply their sources (add functions at +%llX, +%llX, +%llX)",
        keys.c_str(), Rva(g_mc.addEntry), Rva(g_mc.addEntryScaled), Rva(g_mc.addValueOnly));
}
