// [interface] outliner_wars: a Wars group in the outliner's Overview tab (re/outliner_wars.md).
// Included by dllmain.cpp inside its anonymous namespace.
//
// The group is the game's megastructure group (its constructor, GUI and entries) with copies of
// its vtables whose UpdateInternal, CreateSubEntry and the entries' clicks and tooltip are ours.
// COutlinerListViewBase::Reload creates each tab's groups; our hook adds ours after it.
//
// It is one of the game's outliner groups, value kOwGroupType: the Overview tab's default groups
// and the groups a custom tab may hold get it (when the settings are read), so the game's options
// window lists it, moves it and hides it, and settings.txt keeps it as `type=wars`. The calls that
// turn a group into a token or a title go through ours. The game without the mod drops the
// unknown token when it reads the settings. If any of that can't be located, the group goes in
// the Overview tab, first, as before, and the options don't know it.
//
// Every read of game memory happens in OwScan and OwName, under SEH; a fault turns the group
// off (it shows no rows) from the next call. The data is only displayed: nothing enters the
// multiplayer checksum.

namespace ow = outlinerwars;

ow::Locations g_ow;
bool g_owOn = false;
std::atomic<bool> g_owFailed{false};
uintptr_t g_owGroupVtbl[ow::kGroupSlots];
uintptr_t g_owMemberVtbl[ow::kMemberSlots];
constexpr int kOwGroupType = 0x40; // past the game's EOutLinerGroup values (27 in 4.6.1)
constexpr ULONGLONG kOwRefreshMs = 1000;

using OwReloadFn = bool(__fastcall*)(uint8_t* view);
using OwNewFn = uint8_t*(__cdecl*)(size_t size);
using OwGroupCtorFn = uint8_t*(__fastcall*)(uint8_t* self, uint8_t* idler);
using OwAppendFn = void(__fastcall*)(uint8_t* array, int index, uint8_t* const* item);
using OwCreateSubFn = uint8_t*(__fastcall*)(uint8_t* group);
using OwGetOrCreateFn = uint8_t*(__fastcall*)(uint8_t* group, int index);
using OwChangeStringFn = void(__fastcall*)(void* box, const game::String* text);
using OwGuiFn = void(__fastcall*)(void* object);
using OwFocusFn = void(__fastcall*)(uint8_t* idler, uint8_t* object);
using OwPlayerFn = uint8_t*(__fastcall*)(uint8_t* state);
using OwHostileFn = bool(__fastcall*)(uint8_t* country, uint8_t* other);
using OwBoolFn = bool(__fastcall*)(uint8_t* object);
using OwPowerFn = int64_t*(__fastcall*)(uint8_t* fleet, int64_t* out, int mode);
using OwRefOutFn = uint32_t*(__fastcall*)(void* object, uint32_t* out);
using OwBombardedFn = bool(__fastcall*)(uint8_t* planet, bool damaging);
using OwInvadedFn = bool(__fastcall*)(uint8_t* planet, uint32_t* attacker, bool);
using OwNameFn = game::String*(__fastcall*)(uint8_t* object, game::String* out);
using OwSystemNameFn = game::String*(__fastcall*)(uint8_t* system, game::String* out, int, int);

OwReloadFn g_owReload = nullptr;

// The options (see the top): what was located, and the outliner settings once the game read them.
ow::SettingsLocations g_owSet;
bool g_owOptions = false;
uint8_t* g_owSettings = nullptr; // COutlinerSettings*, from InitPostRead
constexpr int kOwOverviewTab = 0; // EOutlinerTabType: Overview ("government" in settings.txt)
constexpr int kOwPoliticsTab = 2; // EOutlinerTabType: Politics, the group's home
int g_owHomeTab = kOwOverviewTab; // the tab whose defaults hold the group
using OwTokenFn = int(__fastcall*)(const int* value);
using OwGroupStringFn = game::String*(__fastcall*)(game::String* out, int group);
using OwInitPostReadFn = void(__fastcall*)(uint8_t* settings);
using OwIncludeFn = bool(__fastcall*)(uint8_t* settings, int tab, int group);
OwInitPostReadFn g_owInitPostRead = nullptr;

// Where the last fault was, for the log: the stage the scan had reached and the faulting address.
int g_owStage = 0;
uintptr_t g_owFaultAt = 0;
DWORD g_owFaultCode = 0;
// The fault's call stack, unwound from its own context (the handler's stack is the scan's, not the
// fault's): the faulting address, then up to 15 return addresses.
uintptr_t g_owFaultStack[16] = {};
int g_owFaultFrames = 0;
int OwFault(EXCEPTION_POINTERS* info) {
    g_owFaultCode = info->ExceptionRecord->ExceptionCode;
    g_owFaultAt = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
    CONTEXT ctx = *info->ContextRecord;
    g_owFaultFrames = 0;
    for (int i = 0; i < 16 && ctx.Rip; ++i) {
        g_owFaultStack[g_owFaultFrames++] = ctx.Rip;
        DWORD64 imageBase = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &imageBase, nullptr);
        if (!fn) { // a leaf function: the return address is at rsp
            ctx.Rip = *reinterpret_cast<DWORD64*>(ctx.Rsp);
            ctx.Rsp += 8;
            continue;
        }
        void* handlerData = nullptr;
        DWORD64 establisher = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, fn, &ctx, &handlerData, &establisher, nullptr);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

// "f194b9 < f191eb < sef+1a2b3 ...": exe frames as RVAs, this DLL's as sef+offset.
std::string OwFaultStackText() {
    HMODULE selfModule = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(&OwFault), &selfModule);
    const uintptr_t self = reinterpret_cast<uintptr_t>(selfModule);
    std::string text;
    char buf[32];
    for (int i = 0; i < g_owFaultFrames; ++i) {
        const uintptr_t a = g_owFaultStack[i];
        HMODULE m = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(a), &m);
        if (reinterpret_cast<uintptr_t>(m) == self)
            snprintf(buf, sizeof(buf), "%ssef+%llx", i ? " < " : "", static_cast<unsigned long long>(a - self));
        else if (reinterpret_cast<uintptr_t>(m) == g_base)
            snprintf(buf, sizeof(buf), "%s%llx", i ? " < " : "", static_cast<unsigned long long>(a - g_base));
        else
            snprintf(buf, sizeof(buf), "%s?%llx", i ? " < " : "", static_cast<unsigned long long>(a));
        text += buf;
    }
    return text;
}

// What the scan reads, as plain data: no destructors run inside the SEH frame.
struct OwWar {
    uint32_t id;
    bool weAttack;
    int64_t ours, theirs; // war exhaustion, 1.0 = 100000
};
struct OwRaw {
    ow::Kind kind;
    size_t block;   // index into wars, or wars.size() for the hostile block
    uint32_t id;    // fleet or system id (what a click shows)
    uint32_t system;
    int64_t order;
    int64_t value;
    char name[96]; // planets' names, read during the scan
};
struct OwScanOut {
    std::vector<OwWar> wars;
    std::unordered_map<uint32_t, size_t> enemyWar; // enemy country id -> war index
    std::unordered_map<uint32_t, bool> hostile;    // country id -> hostile to us (cache)
    std::vector<OwRaw> items;
};

struct OwState {
    std::vector<ow::Row> rows;
    std::set<uint64_t> collapsed; // ow::CollapseKey: closed wars and sections
    ULONGLONG built = 0;
    bool dirty = true;
    bool logged = false; // the rows were logged since the last Reload
    std::unordered_map<uint8_t*, size_t> entryRow;
    std::unordered_map<uint8_t*, std::string> entryText; // last text set, name + '\n' + detail
};
OwState g_owState;

template <typename T> T OwRead(const uint8_t* p, size_t offset) { return *reinterpret_cast<const T*>(p + offset); }

uint8_t* OwResolve(uint8_t** db, uint32_t id, size_t idOffset) {
    return db && id != 0xFFFFFFFF ? ResolveRef(*db, id, idOffset) : nullptr;
}

// A planet's owner (slot 0) or controller (slot 1), from its carrier's getters.
uint32_t OwPlanetCountry(uint8_t* planet, bool controller) {
    uint8_t* carrier = planet + g_ow.planetCarrier;
    auto vtbl = *reinterpret_cast<uintptr_t**>(carrier);
    size_t slot = controller ? g_ow.carrierControllerSlot : g_ow.carrierOwnerSlot;
    uint32_t out = 0xFFFFFFFF;
    uint32_t* r = reinterpret_cast<OwRefOutFn>(vtbl[slot / 8])(carrier, &out);
    return r ? *r : 0xFFFFFFFF;
}

// CPlanet::GetLocalName is a method of the carrier sub-object (its vtable's slot 0x158), not of the
// planet: it reads the owner at carrier+0xb0 and ends with the carrier vtable's name call. Given the
// planet itself it read the wrong owner and called the planet vtable's slot 0x70, past its end: the
// thunk to CPlanet's deleting destructor (re/outliner_wars.md, "The planet name crash"). Before the
// first call, check that the carrier's owner getter (`mov eax,[rcx+N]`) reads the field the name
// function reads (`mov r8d,[rcx+N]` at +36 of kPlanetName); 1 ok, -1 not, 0 not checked yet.
int g_owPlanetNameOk = 0;
uint8_t* OwPlanetNameThis(uint8_t* planet) {
    uint8_t* carrier = planet + g_ow.planetCarrier;
    if (g_owPlanetNameOk == 0) {
        auto vtbl = *reinterpret_cast<uint8_t***>(carrier);
        const uint8_t* getter = vtbl[g_ow.carrierOwnerSlot / 8];
        const bool ok = getter[0] == 0x8B && getter[1] == 0x81 &&
                        *reinterpret_cast<const uint32_t*>(getter + 2) ==
                            *reinterpret_cast<const uint32_t*>(g_ow.planetName + 36);
        g_owPlanetNameOk = ok ? 1 : -1;
        if (ok)
            Log(LogLevel::Info, "outliner_wars", "planet names: the carrier's owner getter (+%llx) reads +%x, "
                "as the name function does", Rva(getter), *reinterpret_cast<const uint32_t*>(getter + 2));
        else
            Log(LogLevel::Error, "outliner_wars", "the planet name function and the owner getter (+%llx) read "
                "different fields; planet names are off", Rva(getter));
    }
    return g_owPlanetNameOk > 0 ? carrier : nullptr;
}

void OwCopyName(game::String& s, char* out, size_t size) { TakeString(s, out, size); }

// Reads a game name into `out`: what = 0 fleet, 1 system, 2 war, 3 planet. False on a fault.
bool OwName(int what, uint8_t* object, char* out, size_t size) {
    out[0] = '\0';
    if (!object)
        return true;
    __try {
        game::String s{};
        s.cap = 0xF;
        switch (what) {
        case 0:
            reinterpret_cast<OwNameFn>(g_ow.fleetName)(object, &s);
            break;
        case 1:
            reinterpret_cast<OwSystemNameFn>(g_ow.systemName)(object, &s, 0, 0);
            break;
        case 2:
            reinterpret_cast<OwNameFn>(g_str.buildString)(object + g_ow.warName, &s);
            break;
        default:
            if (uint8_t* self = OwPlanetNameThis(object))
                reinterpret_cast<OwNameFn>(g_ow.planetName)(self, &s);
            break;
        }
        OwCopyName(s, out, size);
        return true;
    } __except (OwFault(GetExceptionInformation())) {
        g_owStage = 100 + what;
        out[0] = '\0';
        return false;
    }
}

size_t OwWarOf(OwScanOut* s, uint32_t country) {
    auto it = s->enemyWar.find(country);
    return it == s->enemyWar.end() ? SIZE_MAX : it->second;
}

// Whether `country` is hostile to us but in none of our wars (pirates, monsters, ...).
bool OwHostile(OwScanOut* s, uint8_t* me, uint32_t country) {
    auto it = s->hostile.find(country);
    if (it != s->hostile.end())
        return it->second;
    uint8_t* other = OwResolve(g_ow.countryDb, country, g_ow.countryId);
    bool hostile = other && other != me && reinterpret_cast<OwHostileFn>(g_ow.isHostile)(me, other);
    s->hostile[country] = hostile;
    return hostile;
}

// The block an enemy country's things go to, or SIZE_MAX if it is not an enemy.
size_t OwBlockOf(OwScanOut* s, uint8_t* me, uint32_t meId, uint32_t country) {
    if (country == meId || country == 0xFFFFFFFF)
        return SIZE_MAX;
    size_t w = OwWarOf(s, country);
    if (w != SIZE_MAX)
        return w;
    return OwHostile(s, me, country) ? s->wars.size() : SIZE_MAX;
}

void OwAdd(OwScanOut* s, ow::Kind kind, size_t block, uint32_t id, uint32_t system, int64_t order, int64_t value) {
    OwRaw raw{};
    raw.kind = kind;
    raw.block = block;
    raw.id = id;
    raw.system = system;
    raw.order = order;
    raw.value = value;
    s->items.push_back(raw);
}

// The scan of one system that we own or that an enemy owns.
void OwScanSystem(OwScanOut* s, uint8_t* me, uint32_t meId, uint8_t* sys) {
    g_owStage = 10;
    const uint32_t sysId = OwRead<uint32_t>(sys, g_ow.systemId);
    const uint32_t owner = OwRead<uint32_t>(sys, g_ow.systemOwner);
    const bool ours = owner == meId;

    // Fleets here: ours in combat, enemies (in our territory, or fighting us anywhere).
    int64_t ourPower = 0, theirPower = 0;
    bool ourCombat = false, theirCombat = false;
    // The fleet a battle row selects (its combat window): our strongest ship fleet there, else theirs.
    // A station is never chosen: selecting it opens the starbase, not the battle. Mode 0 of
    // GetMilitaryPower leaves stations out, so a fleet with mode-0 power is a ship fleet.
    uint32_t ourFleet = 0xFFFFFFFF, theirFleet = 0xFFFFFFFF;
    int64_t ourBest = 0, theirBest = 0;
    size_t combatBlock = SIZE_MAX, presentBlock = SIZE_MAX;
    int n = OwRead<int32_t>(sys, g_ow.presenceCount);
    const uint32_t* ids = OwRead<uint32_t*>(sys, g_ow.presence);
    for (int i = 0; ids && i < n && i < 100000; ++i) {
        uint8_t* fleet = OwResolve(g_ow.fleetDb, ids[i], g_ow.fleetId);
        if (!fleet)
            continue;
        g_owStage = 11;
        const uint32_t fo = OwRead<uint32_t>(fleet, g_ow.fleetOwner);
        const bool combat = reinterpret_cast<OwBoolFn>(g_ow.hasCombat)(fleet);
        g_owStage = 12;
        int64_t power = 0;
        if (fo == meId) {
            if (combat) {
                ourCombat = true;
                ourPower += *reinterpret_cast<OwPowerFn>(g_ow.militaryPower)(fleet, &power, 1);
                int64_t ships = 0;
                reinterpret_cast<OwPowerFn>(g_ow.militaryPower)(fleet, &ships, 0);
                if (ships > ourBest) {
                    ourBest = ships;
                    ourFleet = ids[i];
                }
            }
            continue;
        }
        g_owStage = 13;
        const size_t block = OwBlockOf(s, me, meId, fo);
        g_owStage = 14;
        if (block == SIZE_MAX)
            continue;
        if (combat) {
            theirCombat = true;
            theirPower += *reinterpret_cast<OwPowerFn>(g_ow.militaryPower)(fleet, &power, 1);
            int64_t ships = 0;
            reinterpret_cast<OwPowerFn>(g_ow.militaryPower)(fleet, &ships, 0);
            if (ships > theirBest || theirFleet == 0xFFFFFFFF) {
                if (ships > theirBest)
                    theirBest = ships;
                theirFleet = ids[i];
            }
            if (combatBlock == SIZE_MAX || block < combatBlock)
                combatBlock = block;
        }
        if (!ours)
            continue;
        power = 0;
        reinterpret_cast<OwPowerFn>(g_ow.militaryPower)(fleet, &power, 0);
        if (power > 0) {
            OwAdd(s, ow::Kind::Fleet, block, ids[i], sysId, power, 0);
            if (presentBlock == SIZE_MAX || block < presentBlock)
                presentBlock = block;
        }
    }
    if (theirCombat && (ourCombat || ours))
        OwAdd(s, ow::Kind::Battle, combatBlock, ourFleet != 0xFFFFFFFF ? ourFleet : theirFleet, sysId, theirPower,
              ourPower);
    g_owStage = 20;
    if (!ours) {
        // Our claims on an enemy's system we don't hold.
        const size_t block = OwWarOf(s, owner);
        if (block == SIZE_MAX)
            return;
        n = OwRead<int32_t>(sys, g_ow.claimCount);
        const uint8_t* claims = OwRead<uint8_t*>(sys, g_ow.claims);
        bool claimed = false;
        for (int i = 0; claims && i < n && i < 1000 && !claimed; ++i)
            claimed = OwRead<uint32_t>(claims, i * 0x18 + 8) == meId;
        if (!claimed)
            return;
        const uint32_t* starbases = OwRead<uint32_t*>(sys, g_ow.starbases);
        uint8_t* starbase = starbases ? OwResolve(g_ow.starbaseDb, starbases[0], g_ow.starbaseId) : nullptr;
        if (starbase) {
            uint32_t ref = 0xFFFFFFFF;
            const uint32_t* occupier = reinterpret_cast<OwRefOutFn>(g_ow.getOccupier)(starbase, &ref);
            if (occupier && *occupier == meId)
                return;
        }
        OwAdd(s, ow::Kind::Claim, block, sysId, sysId, 0, 0);
        return;
    }

    // Enemy fleets on their way here.
    g_owStage = 30;
    n = OwRead<int32_t>(sys, g_ow.incomingCount);
    ids = OwRead<uint32_t*>(sys, g_ow.incoming);
    for (int i = 0; ids && i < n && i < 100000; ++i) {
        uint8_t* fleet = OwResolve(g_ow.fleetDb, ids[i], g_ow.fleetId);
        if (!fleet)
            continue;
        const size_t block = OwBlockOf(s, me, meId, OwRead<uint32_t>(fleet, g_ow.fleetOwner));
        int64_t power = 0;
        reinterpret_cast<OwPowerFn>(g_ow.militaryPower)(fleet, &power, 0);
        if (block != SIZE_MAX && power > 0)
            OwAdd(s, ow::Kind::Incoming, block, ids[i], sysId, power, 0);
    }

    // Our starbase held by an enemy.
    g_owStage = 40;
    const uint32_t* starbases = OwRead<uint32_t*>(sys, g_ow.starbases);
    uint8_t* starbase = starbases ? OwResolve(g_ow.starbaseDb, starbases[0], g_ow.starbaseId) : nullptr;
    if (starbase) {
        uint32_t ref = 0xFFFFFFFF;
        const uint32_t* occupier = reinterpret_cast<OwRefOutFn>(g_ow.getOccupier)(starbase, &ref);
        if (occupier && *occupier != 0xFFFFFFFF && *occupier != meId) {
            size_t block = OwBlockOf(s, me, meId, *occupier);
            OwAdd(s, ow::Kind::OccupiedSystem, block == SIZE_MAX ? s->wars.size() : block, sysId, sysId, 0, 0);
        }
    }

    // Our planets: occupied, invaded or bombarded.
    g_owStage = 50;
    n = OwRead<int32_t>(sys, g_ow.planetCount);
    ids = OwRead<uint32_t*>(sys, g_ow.planets);
    for (int i = 0; ids && i < n && i < 1000; ++i) {
        uint8_t* planet = OwResolve(g_ow.planetDb, ids[i], g_ow.planetId);
        if (!planet || OwPlanetCountry(planet, false) != meId)
            continue;
        g_owStage = 51;
        const uint32_t controller = OwPlanetCountry(planet, true);
        g_owStage = 52;
        size_t block = SIZE_MAX;
        ow::Kind kind = ow::Kind::Ground;
        int64_t how = 0;
        if (controller != meId && controller != 0xFFFFFFFF) {
            kind = ow::Kind::OccupiedPlanet;
            block = OwBlockOf(s, me, meId, controller);
            if (block == SIZE_MAX)
                block = s->wars.size();
        } else {
            uint32_t attacker = 0xFFFFFFFF;
            if (reinterpret_cast<OwInvadedFn>(g_ow.invaded)(planet, &attacker, false)) {
                how |= 1;
                block = OwBlockOf(s, me, meId, attacker);
            }
            if (OwRead<uint8_t*>(planet, g_ow.planetBombardment) &&
                reinterpret_cast<OwBombardedFn>(g_ow.bombarded)(planet, false))
                how |= 2;
            if (!how)
                continue;
            if (block == SIZE_MAX)
                block = presentBlock != SIZE_MAX ? presentBlock : combatBlock;
            if (block == SIZE_MAX)
                block = s->wars.size();
        }
        g_owStage = 53;
        OwAdd(s, kind, block, sysId, sysId, 0, how);
        // The planet's name now, while we have it.
        OwRaw& raw = s->items.back();
        game::String name{};
        name.cap = 0xF;
        g_owStage = 54;
        if (uint8_t* self = OwPlanetNameThis(planet)) {
            reinterpret_cast<OwNameFn>(g_ow.planetName)(self, &name);
            TakeString(name, raw.name, sizeof(raw.name));
            static bool loggedFirst = false;
            if (!loggedFirst) {
                loggedFirst = true;
                Log(LogLevel::Info, "outliner_wars", "first planet row: %s (kind %d)", raw.name,
                    static_cast<int>(kind));
            }
        }
        g_owStage = 55; // the next planet's owner check
    }
}

// Reads the player's wars and everything the group lists into `s`. False on a fault.
bool OwScan(OwScanOut* s) {
    uint8_t* flag = g_ow.allowGetPlayer;
    const uint8_t allow = *flag;
    __try {
        g_owStage = 1;
        *flag = 1;
        uint8_t* me = reinterpret_cast<OwPlayerFn>(g_ow.accessLocalObserved)(*g_ow.gameState);
        *flag = allow;
        if (!me)
            return true;
        const uint32_t meId = OwRead<uint32_t>(me, g_ow.countryId);
        static uint32_t loggedId = 0xFFFFFFFE;
        if (meId != loggedId) {
            loggedId = meId;
            Log(LogLevel::Info, "outliner_wars", "local country %08x", meId);
        }
        // No played country (observer mode may hand back the null instance): its id would match every
        // unowned planet and system, so list nothing.
        if (meId == 0xFFFFFFFF)
            return true;

        // Our wars, and which side each enemy is on.
        const int wars = OwRead<int32_t>(me, g_ow.countryWarCount);
        const uint32_t* warIds = OwRead<uint32_t*>(me, g_ow.countryWars);
        for (int w = 0; warIds && w < wars && w < 256; ++w) {
            uint8_t* war = OwResolve(g_ow.warDb, warIds[w], g_ow.warId);
            if (!war)
                continue;
            auto side = [&](size_t offset, int* count) {
                *count = OwRead<int32_t>(war, offset + 0x14);
                return OwRead<uint8_t*>(war, offset + 8);
            };
            int na = 0, nd = 0;
            uint8_t* attackers = side(g_ow.warAttackers, &na);
            uint8_t* defenders = side(g_ow.warDefenders, &nd);
            bool weAttack = false;
            for (int i = 0; attackers && i < na && i < 256; ++i)
                weAttack |= OwRead<uint32_t>(attackers, i * g_ow.participantStride + g_ow.participantCountry) == meId;
            const size_t index = s->wars.size();
            OwWar entry{};
            entry.id = warIds[w];
            entry.weAttack = weAttack;
            entry.ours = OwRead<int64_t>(war, g_ow.warExhaustion[weAttack ? 0 : 1]);
            entry.theirs = OwRead<int64_t>(war, g_ow.warExhaustion[weAttack ? 1 : 0]);
            s->wars.push_back(entry);
            uint8_t* enemies = weAttack ? defenders : attackers;
            const int ne = weAttack ? nd : na;
            for (int i = 0; enemies && i < ne && i < 256; ++i) {
                uint32_t id = OwRead<uint32_t>(enemies, i * g_ow.participantStride + g_ow.participantCountry);
                s->enemyWar.emplace(id, index);
            }

            g_owStage = 3;
            // The war's last battles: won if a winner is on our side.
            const uint8_t* battles = OwRead<uint8_t*>(war, g_ow.warBattles + 8);
            const int nb = OwRead<int32_t>(war, g_ow.warBattles + 0x14);
            uint8_t* ourSide = weAttack ? attackers : defenders;
            const int ns = weAttack ? na : nd;
            for (int b = nb - 1; battles && b >= 0 && b >= nb - static_cast<int>(ow::kMaxPerSection); --b) {
                const uint8_t* battle = battles + static_cast<size_t>(b) * g_ow.battleStride;
                const uint32_t system = OwRead<uint32_t>(battle, 0x40);
                if (!OwResolve(g_ow.systemDb, system, g_ow.systemId))
                    continue;
                const uint32_t* winners = OwRead<uint32_t*>(battle, 0x18);
                const int nw = OwRead<int32_t>(battle, 0x24);
                bool won = false;
                for (int i = 0; winners && i < nw && i < 64 && !won; ++i)
                    for (int j = 0; ourSide && j < ns && j < 256 && !won; ++j)
                        won = winners[i] ==
                              OwRead<uint32_t>(ourSide, j * g_ow.participantStride + g_ow.participantCountry);
                OwAdd(s, ow::Kind::PastBattle, index, system, system, OwRead<int32_t>(battle, 0x58), won);
            }
        }

        g_owStage = 5;
        // Every system we or an enemy own.
        uint8_t* db = *g_ow.systemDb;
        const uint32_t count = db ? OwRead<uint32_t>(db, game::kDbCountOffset) : 0;
        const uint8_t* entries = db ? OwRead<uint8_t*>(db, game::kDbEntriesOffset) : nullptr;
        for (uint32_t i = 0; entries && i < count; ++i) {
            uint8_t* sys = OwRead<uint8_t*>(entries, 8 + static_cast<size_t>(i) * 16);
            if (!sys || (OwRead<uint32_t>(sys, g_ow.systemId) & 0xFFFFFF) != i)
                continue;
            const uint32_t owner = OwRead<uint32_t>(sys, g_ow.systemOwner);
            const bool relevant = owner == meId || OwWarOf(s, owner) != SIZE_MAX;
            // Elsewhere only our fleets' battles matter: check for one cheaply first.
            if (!relevant) {
                const int n = OwRead<int32_t>(sys, g_ow.presenceCount);
                const uint32_t* ids = OwRead<uint32_t*>(sys, g_ow.presence);
                bool ourFight = false;
                for (int f = 0; ids && f < n && f < 100000 && !ourFight; ++f) {
                    uint8_t* fleet = OwResolve(g_ow.fleetDb, ids[f], g_ow.fleetId);
                    ourFight = fleet && OwRead<uint32_t>(fleet, g_ow.fleetOwner) == meId &&
                               reinterpret_cast<OwBoolFn>(g_ow.hasCombat)(fleet);
                }
                if (!ourFight)
                    continue;
            }
            OwScanSystem(s, me, meId, sys);
        }
        return true;
    } __except (OwFault(GetExceptionInformation())) {
        *flag = allow;
        return false;
    }
}

std::string OwText(int what, uint32_t id, uint8_t** db, size_t idOffset) {
    char buf[160];
    if (!OwName(what, OwResolve(db, id, idOffset), buf, sizeof(buf))) {
        if (!g_owFailed.exchange(true))
            Log(LogLevel::Error, "outliner_wars", "a fault reading a name (stage %d, code %lx at %llx); off; stack %s",
                g_owStage, g_owFaultCode, Rva(reinterpret_cast<void*>(g_owFaultAt)), OwFaultStackText().c_str());
        return std::string();
    }
    return buf;
}

// Rebuilds the rows from the game.
void OwRebuild() {
    OwState& st = g_owState;
    OwScanOut scan;
    if (!OwScan(&scan)) {
        g_owFailed = true;
        st.rows.clear();
        Log(LogLevel::Error, "outliner_wars",
            "a fault reading the game (stage %d, code %lx at %llx); the Wars group is off; stack %s", g_owStage,
            g_owFaultCode, Rva(reinterpret_cast<void*>(g_owFaultAt)), OwFaultStackText().c_str());
        return;
    }
    std::vector<ow::Block> blocks(scan.wars.size() + 1);
    for (size_t w = 0; w < scan.wars.size(); ++w) {
        blocks[w].warId = scan.wars[w].id;
        blocks[w].title = OwText(2, scan.wars[w].id, g_ow.warDb, g_ow.warId);
        if (blocks[w].title.empty())
            blocks[w].title = "War";
        blocks[w].summary = ow::Summary(scan.wars[w].ours, scan.wars[w].theirs);
    }
    blocks.back().warId = ow::kHostileBlock;
    blocks.back().title = "Hostile";
    for (const OwRaw& raw : scan.items) {
        if (raw.block >= blocks.size())
            continue;
        ow::Item item;
        item.kind = raw.kind;
        item.id = raw.id;
        item.system = raw.system;
        item.order = raw.order;
        item.value = raw.value;
        item.text = raw.name;
        item.target = raw.kind == ow::Kind::Fleet || raw.kind == ow::Kind::Incoming ? ow::Target::Fleet
                      : raw.kind == ow::Kind::Battle                                 ? ow::Target::Combat
                                                                                     : ow::Target::System;
        blocks[raw.block].items.push_back(std::move(item));
    }
    if (blocks.back().items.empty())
        blocks.pop_back();

    std::unordered_map<uint32_t, std::string> systemNames;
    auto systemName = [&](uint32_t id) -> const std::string& {
        auto it = systemNames.find(id);
        if (it == systemNames.end())
            it = systemNames.emplace(id, OwText(1, id, g_ow.systemDb, g_ow.systemId)).first;
        return it->second;
    };
    for (auto& block : blocks) {
        ow::TrimItems(block);
        for (auto& item : block.items) {
            const std::string& where = systemName(item.system);
            // Left: about 18 characters; right: a few (see ow::TitleRow).
            switch (item.kind) {
            case ow::Kind::Fleet: // where the fleet is, and its strength
                item.text = where;
                item.detail = ow::FormatPower(item.order);
                break;
            case ow::Kind::Incoming:
                item.text = "to " + where;
                item.detail = ow::FormatPower(item.order);
                break;
            case ow::Kind::Battle: // their strength there
                item.text = where;
                item.detail = ow::FormatPower(item.order);
                break;
            case ow::Kind::Ground:
                item.detail = item.value == 3 ? "both" : item.value == 1 ? "inv" : "bomb";
                break;
            case ow::Kind::OccupiedSystem:
            case ow::Kind::Claim:
                item.text = where;
                break;
            case ow::Kind::PastBattle:
                item.text = where;
                item.detail = item.value ? "won" : "lost";
                break;
            default:
                break;
            }
        }
    }
    st.rows = ow::BuildRows(std::move(blocks), st.collapsed);
    if (!st.logged) {
        // Once per GUI reload (a load, a resize): what the group shows, for checking it from the log.
        st.logged = true;
        Log(LogLevel::Info, "outliner_wars", "%zu wars, %zu items, %zu rows", scan.wars.size(), scan.items.size(),
            st.rows.size());
        for (const OwWar& war : scan.wars)
            Log(LogLevel::Debug, "outliner_wars", "  war %08x: %s, exhaustion %lld/%lld", war.id,
                war.weAttack ? "attacking" : "defending", static_cast<long long>(war.ours),
                static_cast<long long>(war.theirs));
        for (size_t i = 0; i < st.rows.size() && i < 40; ++i)
            Log(LogLevel::Debug, "outliner_wars", "  %-16s | %s", ow::Plain(st.rows[i].text).c_str(),
                ow::Plain(st.rows[i].detail).c_str());
    }
}

void OwSetText(void* box, const std::string& text) {
    if (!box)
        return;
    game::String s = game::Borrow(text);
    reinterpret_cast<OwChangeStringFn>(g_ow.changeString)(box, &s);
}

void OwHide(void* object) {
    if (object) {
        auto vtbl = *reinterpret_cast<uintptr_t**>(object);
        reinterpret_cast<OwGuiFn>(vtbl[ow::kGuiHideFirst / 8])(object);
        reinterpret_cast<OwGuiFn>(vtbl[ow::kGuiHide / 8])(object);
    }
}

void OwStyle(uint8_t* entry, ow::Kind kind); // the UI mods' header backgrounds (below)

// Fills entry `entry` with row `i`. No game reads beyond the entry's own GUI objects.
void OwFill(uint8_t* entry, size_t i) {
    OwState& st = g_owState;
    const ow::Row& row = st.rows[i];
    st.entryRow[entry] = i;
    std::string key = row.text + '\n' + row.detail;
    auto& last = st.entryText[entry];
    if (last != key) {
        last = std::move(key);
        OwSetText(OwRead<void*>(entry, g_ow.nameBox), row.text);
        OwSetText(OwRead<void*>(entry, g_ow.systemBox), row.detail);
    }
    OwHide(OwRead<void*>(entry, g_ow.icon));
    OwHide(OwRead<void*>(entry, g_ow.upgradeIcon));
    OwHide(OwRead<void*>(entry, g_ow.progressBar));
    OwStyle(entry, row.kind);
}

int __fastcall OwUpdateInternal(uint8_t* group, bool countOnly) {
    if (g_owFailed)
        return 0;
    OwState& st = g_owState;
    const ULONGLONG now = GetTickCount64();
    if (st.dirty || now - st.built >= kOwRefreshMs) {
        st.dirty = false;
        st.built = now;
        OwRebuild();
        if (g_owFailed)
            return 0;
    }
    const int n = static_cast<int>(st.rows.size());
    if (countOnly)
        return n;
    auto getOrCreate = reinterpret_cast<OwGetOrCreateFn>(g_owGroupVtbl[ow::kGroupGetOrCreate]);
    for (int i = 0; i < n; ++i) {
        uint8_t* entry = getOrCreate(group, i);
        if (entry)
            OwFill(entry, static_cast<size_t>(i));
    }
    return n;
}

// --- The entry's own window ----------------------------------------------------------------------
// A UI mod (stellaris-engine-fixes/mods/sef_outliner_wars_ui_*) may define the GUI type
// ow::kEntryWindow: our entries are then built from it instead of the megastructure entry's. It
// must have the same children (name, system, icon, upgrade_icon, progress_bar, background,
// selected_overlay); the entry's constructor looks them up by name.

ow::WindowLocations g_owWin;
ow::WarWindowLocations g_owWar; // showForWar is cleared after a fault
bool g_owStyles = false;        // the header backgrounds: the window was located, no fault since
struct OwHeaders {
    void* war = nullptr;
    void* section = nullptr;
    int shown = -1; // 0 none, 1 war, 2 section
};
std::unordered_map<uint8_t*, OwHeaders> g_owHeaders; // cleared on each Reload, with the entries
std::unordered_set<uint8_t*> g_owModEntries;          // entries built from the mod's window
bool g_owCreating = false;   // our CreateSubEntry is running
int g_owWindowLogged = -1;   // what the log last said: 0 the game's window, 1 the mod's
using OwMemberBaseFn = uint8_t*(__fastcall*)(uint8_t* self, uint8_t* idler, const game::String* type);
using OwFindTypeFn = void*(__fastcall*)(void* types, const game::String* name);
OwMemberBaseFn g_owMemberBase = nullptr;

// Whether the GUI type `name` exists: the idler's CGui asked the way GetGuiType does,
// without its error and stand-in.
bool OwHasGuiType(uint8_t* idler, const game::String* name) {
    __try {
        uint8_t* types = OwRead<uint8_t*>(idler, g_owWin.idlerGui) + g_owWin.guiTypes;
        auto vtbl = *reinterpret_cast<uintptr_t**>(types);
        return reinterpret_cast<OwFindTypeFn>(vtbl[1])(types, name) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The call to COutlinerMember::COutlinerMember in the megastructure entry's constructor.
uint8_t* __fastcall OwMemberBase(uint8_t* self, uint8_t* idler, const game::String* type) {
    if (g_owCreating) {
        const game::String mine = game::Borrow(ow::kEntryWindow);
        const int found = OwHasGuiType(idler, &mine) ? 1 : 0;
        if (found != g_owWindowLogged) {
            g_owWindowLogged = found;
            Log(LogLevel::Info, "outliner_wars", found ? "entries use %s (a UI mod)" : "entries use the game's window "
                                                                                      "(no UI mod defines %s)",
                ow::kEntryWindow);
            if (!found && !OwHasGuiType(idler, type))
                Log(LogLevel::Error, "outliner_wars", "the GUI type lookup doesn't find the game's own window");
        }
        if (found) {
            g_owModEntries.insert(self);
            return g_owMemberBase(self, idler, &mine);
        }
    }
    return g_owMemberBase(self, idler, type);
}

void InstallOutlinerWarsWindow(const locate::Image& image) {
    std::string error;
    if (!ow::LocateEntryWindow(image, g_ow, g_owWin, error)) {
        Log(LogLevel::Warn, "outliner_wars", "entry window: %s; the game's window only", error.c_str());
        return;
    }
    uint8_t* call = g_owWin.memberBaseCall;
    g_owMemberBase = reinterpret_cast<OwMemberBaseFn>(locate::RelTarget(call + 1, call + 5));
    if (!RedirectCall(call, reinterpret_cast<const void*>(&OwMemberBase))) {
        g_owMemberBase = nullptr;
        Log(LogLevel::Error, "outliner_wars", "entry window: could not redirect the call at %llx", Rva(call));
        return;
    }
    g_owStyles = true;
}

// The header backgrounds of an entry built from the UI mod's window (kWarHeader, kSectionHeader),
// found once per entry; a window without them has none.

void OwShowGui(void* object, bool show) {
    if (!object)
        return;
    if (!show)
        return OwHide(object);
    auto vtbl = *reinterpret_cast<uintptr_t**>(object);
    reinterpret_cast<OwGuiFn>(vtbl[ow::kGuiShowFirst / 8])(object);
    reinterpret_cast<OwGuiFn>(vtbl[ow::kGuiShow / 8])(object);
}

void* OwFindChild(uint8_t* entry, const game::String* name) {
    uint8_t* window = OwRead<uint8_t*>(entry, g_owWin.memberWindow);
    if (!window)
        return nullptr;
    auto vtbl = *reinterpret_cast<uintptr_t**>(window);
    return reinterpret_cast<void*(__fastcall*)(uint8_t*, const game::String*)>(vtbl[ow::kGuiFindButton / 8])(window,
                                                                                                          name);
}

bool OwStyleSeh(uint8_t* entry, int want, OwHeaders& h, bool find, const game::String* war,
                const game::String* section) {
    __try {
        if (find) {
            h.war = OwFindChild(entry, war);
            h.section = OwFindChild(entry, section);
        }
        if (want != h.shown) {
            OwShowGui(h.war, want == 1);
            OwShowGui(h.section, want == 2);
            h.shown = want;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void OwStyle(uint8_t* entry, ow::Kind kind) {
    if (!g_owStyles || !g_owModEntries.count(entry))
        return;
    auto found = g_owHeaders.find(entry);
    const bool find = found == g_owHeaders.end();
    OwHeaders& h = find ? g_owHeaders[entry] : found->second;
    const int want = kind == ow::Kind::War ? 1 : kind == ow::Kind::Section ? 2 : 0;
    const game::String war = game::Borrow(ow::kWarHeader), section = game::Borrow(ow::kSectionHeader);
    if (!OwStyleSeh(entry, want, h, find, &war, &section)) {
        g_owStyles = false;
        Log(LogLevel::Error, "outliner_wars", "a fault showing the header backgrounds; off");
    }
    static int diag = 0;
    if (find && diag < 3) {
        ++diag;
        Log(LogLevel::Info, "outliner_wars", "style diag: entry %p window %p kind %d headers %p %p", entry,
            OwRead<void*>(entry, g_owWin.memberWindow), static_cast<int>(kind), h.war, h.section);
    }
}

uint8_t* __fastcall OwCreateSubEntry(uint8_t* group) {
    g_owCreating = true;
    uint8_t* entry = reinterpret_cast<OwCreateSubFn>(g_ow.groupVtbl[ow::kGroupCreateSub])(group);
    g_owCreating = false;
    if (entry)
        *reinterpret_cast<uintptr_t*>(entry) = reinterpret_cast<uintptr_t>(g_owMemberVtbl);
    return entry;
}

game::String* __fastcall OwGetTitle(uint8_t*, game::String* out) {
    *out = game::Borrow("Wars");
    return out;
}

// --- The options ---------------------------------------------------------------------------------

// TokenToEnum<EOutLinerGroup> for the two readers of settings.txt.
int __fastcall OwTokenToEnum(const int* token) {
    if (*token == static_cast<int>(g_owSet.warsToken))
        return kOwGroupType;
    return reinterpret_cast<OwTokenFn>(g_owSet.tokenToEnum)(token);
}

// EnumToToken<EOutLinerGroup> for the two writers.
int __fastcall OwEnumToToken(const int* group) {
    if (*group == kOwGroupType)
        return static_cast<int>(g_owSet.warsToken);
    return reinterpret_cast<OwTokenFn>(g_owSet.enumToToken)(group);
}

// GetOutlinerGroupString, the localisation key of a group's title, for COutlinerGroup::GetTitle
// and the options window's rows: "Wars" in the player's language.
game::String* __fastcall OwGroupString(game::String* out, int group) {
    if (group != kOwGroupType)
        return reinterpret_cast<OwGroupStringFn>(g_owSet.groupString)(out, group);
    *out = game::Borrow("concept_wars");
    return out;
}

// Adds `value` to a CPdxArray<EOutLinerGroup> (data +8, capacity +0x10, size +0x14) at `index`
// (clamped), unless it holds it. A new buffer from the game's allocator; the old one is left.
bool OwArrayInsert(uint8_t* array, int index, int value) {
    __try {
        int* data = OwRead<int*>(array, 8);
        const int n = OwRead<int32_t>(array, 0x14);
        if (n < 0 || n > 256 || (n && !data))
            return false;
        for (int i = 0; i < n; ++i)
            if (data[i] == value)
                return true;
        auto fresh = reinterpret_cast<int*>(reinterpret_cast<OwNewFn>(g_ow.gameNew)((n + 1) * sizeof(int)));
        if (!fresh)
            return false;
        index = index < 0 || index > n ? n : index;
        for (int i = 0, j = 0; i <= n; ++i)
            fresh[i] = i == index ? value : data[j++];
        *reinterpret_cast<int**>(array + 8) = fresh;
        *reinterpret_cast<int32_t*>(array + 0x10) = n + 1;
        *reinterpret_cast<int32_t*>(array + 0x14) = n + 1;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The Politics tab's default groups (first; the Overview tab's if the game has no Politics
// defaults), and the groups a custom tab may hold (last). DefaultTabToGroupsMap is an
// unordered_map: its list at +8, nodes {next, prev, tab +0x10, CPdxArray +0x18}.
bool OwAddDefaults() {
    uint8_t* politics = nullptr;
    uint8_t* overview = nullptr;
    __try {
        uint8_t* head = OwRead<uint8_t*>(g_owSet.tabMap, 8);
        int guard = 0;
        for (uint8_t* node = OwRead<uint8_t*>(head, 0); node && node != head && guard < 64;
             node = OwRead<uint8_t*>(node, 0), ++guard) {
            const int tab = OwRead<int32_t>(node, 0x10);
            if (tab == kOwPoliticsTab)
                politics = node + 0x18;
            else if (tab == kOwOverviewTab)
                overview = node + 0x18;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    g_owHomeTab = politics ? kOwPoliticsTab : kOwOverviewTab;
    uint8_t* home = politics ? politics : overview;
    return home && OwArrayInsert(home, 0, kOwGroupType) && OwArrayInsert(g_owSet.customGroups, INT_MAX, kOwGroupType);
}

// A custom tab holds only what the player picked: like SOutlinerTabSettings::SetIsCutomTab does
// for groups outside the tab's defaults, the group starts hidden there ({group, disabled = yes}
// appended to the tab's group settings) unless the tab has a setting for it. The home tab keeps
// it, as SetIsCutomTab keeps a tab's own defaults. COutlinerSettings: tabs at +0x10, count +0x1c,
// 0x48 each; a tab's type at +0x20, custom flag at +0x45 and its CPdxArray<SOutlinerGroupSettings>
// at +8 (data +0x10, capacity +0x18, size +0x1c); an element is {vtable, group +8, disabled +0xc},
// 0x10 bytes.
bool OwHideInCustomTabs(uint8_t* settings) {
    __try {
        uint8_t* tabs = OwRead<uint8_t*>(settings, 0x10);
        const int count = OwRead<int32_t>(settings, 0x1c);
        for (int t = 0; tabs && t < count && t < 16; ++t) {
            uint8_t* tab = tabs + t * 0x48;
            if (!OwRead<uint8_t>(tab, 0x45) || OwRead<int32_t>(tab, 0x20) == g_owHomeTab)
                continue;
            uint8_t* data = OwRead<uint8_t*>(tab, 0x10);
            const int n = OwRead<int32_t>(tab, 0x1c);
            if (n <= 0 || n > 256 || !data)
                continue; // no element to copy the vtable from; the group shows there
            bool has = false;
            for (int i = 0; i < n && !has; ++i)
                has = OwRead<int32_t>(data, i * 0x10 + 8) == kOwGroupType;
            if (has)
                continue;
            auto fresh = reinterpret_cast<uint8_t*>(reinterpret_cast<OwNewFn>(g_ow.gameNew)((n + 1) * 0x10));
            if (!fresh)
                return false;
            memcpy(fresh, data, static_cast<size_t>(n) * 0x10);
            memcpy(fresh + n * 0x10, data, 8); // the vtable
            *reinterpret_cast<int32_t*>(fresh + n * 0x10 + 8) = kOwGroupType;
            *reinterpret_cast<uint32_t*>(fresh + n * 0x10 + 0xc) = 1; // disabled, padding zero
            *reinterpret_cast<uint8_t**>(tab + 0x10) = fresh;
            *reinterpret_cast<int32_t*>(tab + 0x18) = n + 1;
            *reinterpret_cast<int32_t*>(tab + 0x1c) = n + 1;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// COutlinerSettings::InitPostRead: once settings.txt was read (or wasn't there). The defaults get
// the group first; the game then adds it to the tabs' settings as it does any new group.
void __fastcall OwInitPostRead(uint8_t* settings) {
    static bool added = false;
    if (!added) {
        added = true;
        if (OwAddDefaults()) {
            g_owSettings = settings;
            Log(LogLevel::Info, "outliner_wars", "options: the group's home is the %s tab",
                g_owHomeTab == kOwPoliticsTab ? "Politics" : "Overview");
        } else {
            Log(LogLevel::Error, "outliner_wars",
                "could not add the group to the outliner's defaults; it goes in the Overview tab, without options");
        }
    }
    g_owInitPostRead(settings);
    if (g_owSettings == settings && !OwHideInCustomTabs(settings))
        Log(LogLevel::Error, "outliner_wars", "a fault hiding the group in custom tabs");
}

// Whether the list view of tab `tab` shows the group.
bool OwIncluded(int tab) {
    if (!g_owSettings)
        return tab == kOwOverviewTab;
    return reinterpret_cast<OwIncludeFn>(g_ow.includeGroup)(g_owSettings, tab, kOwGroupType);
}

// The redirects first (each answers only for our value), then the hook that adds the group to
// the defaults. False if any of it could not be installed.
bool InstallOutlinerWarsOptions(const locate::Image& image) {
    std::string error;
    if (!ow::LocateSettings(image, g_owSet, g_ow.groupType, error)) {
        Log(LogLevel::Warn, "outliner_wars", "options: %s; the group stays in the Overview tab", error.c_str());
        return false;
    }
    if (reinterpret_cast<uint8_t*>(g_ow.groupVtbl[ow::kGroupGetTitle]) != g_owSet.groupTitle) {
        Log(LogLevel::Warn, "outliner_wars", "options: the megastructure group has its own title; off");
        return false;
    }
    bool ok = true;
    for (uint8_t* call : g_owSet.readCalls)
        ok = ok && RedirectCall(call, reinterpret_cast<const void*>(&OwTokenToEnum));
    for (uint8_t* call : g_owSet.writeCalls)
        ok = ok && RedirectCall(call, reinterpret_cast<const void*>(&OwEnumToToken));
    for (uint8_t* call : g_owSet.titleCalls)
        ok = ok && RedirectCall(call, reinterpret_cast<const void*>(&OwGroupString));
    if (ok)
        g_owInitPostRead = reinterpret_cast<OwInitPostReadFn>(
            InstallJumpHook(g_owSet.initPostRead, ow::kInitPostReadStolenBytes, &OwInitPostRead));
    if (!ok || !g_owInitPostRead) {
        Log(LogLevel::Error, "outliner_wars",
            "options: could not redirect the settings' calls; the group stays in the Overview tab");
        return false;
    }
    Log(LogLevel::Info, "outliner_wars", "options: group %d, token `wars` %u, InitPostRead %llx", kOwGroupType,
        g_owSet.warsToken, Rva(g_owSet.initPostRead));
    return true;
}

// Centres the camera on a fleet or a system; a battle's fleet is first selected (on a click), as
// the fleet outliner does, so the game shows its combat window. False on a fault.
bool OwFocus(uint8_t* entry, ow::Target target, uint32_t id, bool click) {
    __try {
        uint8_t* idler = OwRead<uint8_t*>(entry, g_ow.memberIdler);
        if (target == ow::Target::Fleet || target == ow::Target::Combat) {
            if (uint8_t* fleet = OwResolve(g_ow.fleetDb, id, g_ow.fleetId)) {
                if (target == ow::Target::Combat && click)
                    reinterpret_cast<OwFocusFn>(g_ow.select)(fleet + g_ow.fleetSelectable, idler);
                reinterpret_cast<OwFocusFn>(g_ow.focusObject)(idler, fleet + g_ow.fleetSpatial);
            }
        } else if (target == ow::Target::System) {
            if (uint8_t* sys = OwResolve(g_ow.systemDb, id, g_ow.systemId))
                reinterpret_cast<OwFocusFn>(g_ow.focusSystem)(idler, sys);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Opens war `warId`'s window, as the diplomacy view's war list does. False on a fault.
bool OwOpenWar(uint32_t warId) {
    __try {
        uint8_t* war = OwResolve(g_ow.warDb, warId, g_ow.warId);
        uint8_t* idler = *g_owWar.idler;
        if (!war || !idler)
            return true;
        uint8_t* check = war + g_owWar.warCheck;
        auto vtbl = *reinterpret_cast<uintptr_t**>(check);
        if (!reinterpret_cast<OwBoolFn>(vtbl[g_owWar.warCheckSlot / 8])(check))
            return true;
        reinterpret_cast<void(__fastcall*)(uint8_t*)>(g_owWar.closeTopBar)(idler);
        if (uint8_t* view = OwRead<uint8_t*>(idler, g_owWar.overview))
            reinterpret_cast<void(__fastcall*)(uint8_t*, uint8_t*)>(g_owWar.showForWar)(view, war);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

enum class OwInput { Left, Right, Focus };

// A left click on a war's title or a section's heading opens or closes it; a right click on a
// war's title, or a click on its exhaustion or "more" rows, opens the war's window; anything
// else centres the camera on it.
void OwClick(uint8_t* entry, OwInput input) {
    OwState& st = g_owState;
    auto it = st.entryRow.find(entry);
    if (it == st.entryRow.end() || it->second >= st.rows.size())
        return;
    const ow::Row& row = st.rows[it->second];
    const bool summary = row.kind == ow::Kind::Summary;
    if (row.kind == ow::Kind::War || row.kind == ow::Kind::Section || summary) {
        const bool openWar = summary ? input != OwInput::Focus : input == OwInput::Right && row.kind == ow::Kind::War;
        if (input == OwInput::Left && !summary) {
            const ow::Kind what = row.kind == ow::Kind::War ? ow::Kind::War : static_cast<ow::Kind>(row.id);
            const uint64_t key = ow::CollapseKey(row.warId, what);
            if (!st.collapsed.erase(key))
                st.collapsed.insert(key);
            st.dirty = true;
        } else if (openWar && row.warId != ow::kHostileBlock && g_owWar.showForWar && !OwOpenWar(row.warId)) {
            g_owWar.showForWar = nullptr;
            Log(LogLevel::Error, "outliner_wars", "a fault opening a war's window; off");
        }
        return;
    }
    if (!OwFocus(entry, row.target, row.id, input == OwInput::Left))
        g_owFailed = true;
}

void __fastcall OwOnLeftClick(uint8_t* entry) { OwClick(entry, OwInput::Left); }
void __fastcall OwOnRightClick(uint8_t* entry) { OwClick(entry, OwInput::Right); }
void __fastcall OwFocusCamera(uint8_t* entry) { OwClick(entry, OwInput::Focus); }
bool __fastcall OwToolTip(uint8_t*, void*, void*) { return false; }

// Adds the Wars group to the Overview tab after the game created the tab's groups.
bool OwAddGroup(uint8_t* view) {
    __try {
        if (!OwIncluded(OwRead<int32_t>(view, g_ow.listType)))
            return true;
        uint8_t* idler = OwRead<uint8_t*>(view, g_ow.listIdler);
        uint8_t* group = reinterpret_cast<OwNewFn>(g_ow.gameNew)(g_ow.groupSize);
        if (!group)
            return true;
        reinterpret_cast<OwGroupCtorFn>(g_ow.groupCtor)(group, idler);
        *reinterpret_cast<uintptr_t*>(group) = reinterpret_cast<uintptr_t>(g_owGroupVtbl);
        *reinterpret_cast<int32_t*>(group + g_ow.groupType) = kOwGroupType;
        uint8_t* groups = view + g_ow.listGroups;
        reinterpret_cast<OwAppendFn>(g_ow.appendGroup)(groups, OwRead<int32_t>(groups, 0x14), &group);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool __fastcall OwReload(uint8_t* view) {
    const bool result = g_owReload(view);
    if (!g_owFailed) {
        g_owState.entryRow.clear(); // the old group and its entries are gone
        g_owState.entryText.clear();
        g_owHeaders.clear();
        g_owModEntries.clear();
        g_owState.dirty = true;
        g_owState.logged = false;
        if (!OwAddGroup(view)) {
            g_owFailed = true;
            Log(LogLevel::Error, "outliner_wars", "a fault adding the group; off");
        }
    }
    return result;
}

void InstallOutlinerWars(HMODULE self, const locate::Image& image) {
    if (!IniOnLogged(self, "interface", "outliner_wars", true, "outliner_wars"))
        return;
    if (!g_str.buildString || !g_str.gameFree) {
        Log(LogLevel::Warn, "outliner_wars", "the game's name functions were not found; off");
        return;
    }
    std::string error;
    if (!ow::Locate(image, g_ow, error, g_mega.groupVtblSlot ? &g_mega : nullptr,
                    g_ai.warDb ? &g_ai : nullptr)) {
        Log(LogLevel::Warn, "outliner_wars", "%s; off", error.c_str());
        return;
    }
    memcpy(g_owGroupVtbl, g_ow.groupVtbl, sizeof(g_owGroupVtbl));
    memcpy(g_owMemberVtbl, g_ow.memberVtbl, sizeof(g_owMemberVtbl));
    g_owGroupVtbl[ow::kGroupCreateSub] = reinterpret_cast<uintptr_t>(&OwCreateSubEntry);
    g_owGroupVtbl[ow::kGroupGetTitle] = reinterpret_cast<uintptr_t>(&OwGetTitle);
    g_owGroupVtbl[ow::kGroupUpdate] = reinterpret_cast<uintptr_t>(&OwUpdateInternal);
    g_owMemberVtbl[ow::kMemberLeftClick] = reinterpret_cast<uintptr_t>(&OwOnLeftClick);
    g_owMemberVtbl[ow::kMemberFocus] = reinterpret_cast<uintptr_t>(&OwFocusCamera);
    std::string warError;
    if (ow::LocateWarWindow(image, g_ow, g_owWar, warError))
        g_owMemberVtbl[ow::kMemberRightClick] = reinterpret_cast<uintptr_t>(&OwOnRightClick);
    else
        Log(LogLevel::Warn, "outliner_wars", "war window: %s; right clicks focus only", warError.c_str());
    g_owMemberVtbl[ow::kMemberTooltip] = reinterpret_cast<uintptr_t>(&OwToolTip);
    g_owReload = reinterpret_cast<OwReloadFn>(InstallJumpHook(g_ow.listReload, ow::kListReloadStolenBytes, &OwReload));
    if (!g_owReload) {
        Log(LogLevel::Error, "outliner_wars", "could not hook COutlinerListViewBase::Reload at %llx; off",
            Rva(g_ow.listReload));
        return;
    }
    g_owOptions = InstallOutlinerWarsOptions(image);
    InstallOutlinerWarsWindow(image);
    if (g_owOptions) // the game's GetTitle, through OwGroupString
        g_owGroupVtbl[ow::kGroupGetTitle] = g_ow.groupVtbl[ow::kGroupGetTitle];
    g_owOn = true;
    Log(LogLevel::Info, "outliner_wars", "installed the outliner's Wars group (Reload %llx)", Rva(g_ow.listReload));
}
