// [bugfixes] total_war_shared_occupation=1: in a total war, planets you and your allies hold
// together are taken even when the game has lost track of them.
//
// The game annexes a wholly occupied system at once if its last piece was taken by whoever holds the
// starbase. Otherwise CStarbase::ValidateOccupation settles it the next day, and up to 4.6.1 that
// handed over the starbase alone: an ally's planet stayed the enemy's under occupation, with
// nothing left to trigger another check, so the enemy never ran out of planets and the war never
// ended. 4.6.2 hands over the planets too, but not those already stranded in a save, nor
// planets in a system whose starbase was never the enemy's.
//
// After each new day this looks for such planets (totalwar.h says which, and whose they become) and
// gives them over through the game's own iterator and lambda, so ownership, threat and events
// are the game's. It changes results, so it is part of the multiplayer checksum.

totalwar::Locations g_tw;
bool g_twOn = false;
constexpr int kTwMaxPlanets = 256; // of one system

using TwPairFn = uint8_t*(__fastcall*)(uint8_t*, uint8_t*);
using TwPairBoolFn = bool(__fastcall*)(uint8_t*, uint8_t*);
using TwValidFn = bool(__fastcall*)(uint8_t*);
using TwRefFn = uint32_t*(__fastcall*)(uint8_t*, uint32_t*);
using TwCedeFn = void(__fastcall*)(uint8_t* system, uint8_t* enemy, void* function);

// std::function<void(TPdxRef<CPlanet>)> holding the game's lambda, as CheckForFullOccupation builds it.
struct TwFunction {
    const void* vtbl;
    uint8_t* conqueror;
    int64_t threat;
    uint8_t flags;
    uint8_t pad[31];
    void* self;
};
static_assert(offsetof(TwFunction, self) == 0x38 && sizeof(TwFunction) == 0x40);

uint8_t* TwResolve(uint8_t** global, uint32_t id, uint32_t idOffset) {
    uint8_t* db = *global;
    const uint32_t slot = id & 0xFFFFFF;
    if (!db || slot >= *reinterpret_cast<uint32_t*>(db + 0x20))
        return nullptr;
    uint8_t* object = *reinterpret_cast<uint8_t**>(*reinterpret_cast<uint8_t**>(db + 0x18) + 8 + slot * 16ull);
    return object && *reinterpret_cast<uint32_t*>(object + idOffset) == id ? object : nullptr;
}

bool TwValid(uint8_t* part) {
    return (*reinterpret_cast<TwValidFn*>(*reinterpret_cast<uint8_t**>(part) + totalwar::kValidSlot))(part);
}

uint8_t* TwCountry(uint32_t id) {
    uint8_t* country = TwResolve(g_tw.countryDb, id, g_tw.countryId);
    return country && TwValid(country + g_tw.countryValid) ? country : nullptr;
}

// The planets of the system in database slot `slot`, or 0 if none of them is occupied; -1 on a fault.
int TwPlanetsSeh(uint32_t slot, uint8_t** systemOut, uint32_t* starbaseOwner, totalwar::Planet* out) {
    __try {
        uint8_t* db = *g_tw.systemDb;
        uint8_t* system = *reinterpret_cast<uint8_t**>(*reinterpret_cast<uint8_t**>(db + 0x18) + 8 + slot * 16ull);
        if (!system || (*reinterpret_cast<uint32_t*>(system + g_tw.systemId) & 0xFFFFFF) != slot)
            return 0;
        const auto* ids = *reinterpret_cast<const uint32_t* const*>(system + g_tw.systemPlanets);
        const int count = *reinterpret_cast<const int32_t*>(system + g_tw.systemPlanetCount);
        if (count <= 0 || count > kTwMaxPlanets)
            return 0;
        int n = 0;
        bool occupied = false;
        for (int i = 0; i < count; ++i) {
            uint8_t* planet = TwResolve(g_tw.planetDb, ids[i], g_tw.planetId);
            if (!planet)
                continue;
            uint8_t* carrier = planet + g_tw.planetCarrier;
            uint8_t* vtbl = *reinterpret_cast<uint8_t**>(carrier);
            uint32_t ref = totalwar::kNone;
            out[n].owner = *(*reinterpret_cast<TwRefFn*>(vtbl + totalwar::kOwnerSlot))(carrier, &ref);
            if (out[n].owner == totalwar::kNone)
                continue;
            out[n].controller = *(*reinterpret_cast<TwRefFn*>(vtbl + totalwar::kControllerSlot))(carrier, &ref);
            occupied |= out[n].controller != out[n].owner;
            ++n;
        }
        *systemOut = system;
        *starbaseOwner = *reinterpret_cast<const uint32_t*>(system + g_tw.systemOwner);
        return occupied ? n : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

uint8_t* TwTotalWar(uint8_t* country, uint8_t* enemy) {
    uint8_t* war = reinterpret_cast<TwPairFn>(g_tw.getWarWith)(country, enemy);
    return war && TwValid(war + g_tw.warValid) && reinterpret_cast<TwPairBoolFn>(g_tw.isTotalWar)(war, country) ? war
                                                                                                               : nullptr;
}

bool TwAtTotalWarSeh(uint32_t country, uint32_t enemy, bool* fault) {
    __try {
        uint8_t* a = TwCountry(country);
        uint8_t* b = TwCountry(enemy);
        return a && b && TwTotalWar(a, b) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *fault = true;
        return false;
    }
}

bool TwTogetherSeh(uint32_t a, uint32_t b, bool* fault) {
    __try {
        uint8_t* first = TwCountry(a);
        uint8_t* second = TwCountry(b);
        return first && second && reinterpret_cast<TwPairBoolFn>(g_tw.together)(first, second);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *fault = true;
        return false;
    }
}

bool TwCedeSeh(uint8_t* system, uint32_t enemyId, uint32_t conquerorId) {
    __try {
        uint8_t* enemy = TwCountry(enemyId);
        uint8_t* conqueror = TwCountry(conquerorId);
        uint8_t* war = enemy && conqueror ? TwTotalWar(conqueror, enemy) : nullptr;
        if (!war)
            return true;
        // The war goal of the conqueror's side, as the game picks it: the attackers' if it is among them.
        const uint8_t* attackers = *reinterpret_cast<uint8_t* const*>(war + g_tw.attackers);
        const int count = *reinterpret_cast<const int32_t*>(war + g_tw.attackerCount);
        uint32_t goal = g_tw.defenderGoal;
        for (int i = 0; i < count; ++i) {
            if (*reinterpret_cast<const uint32_t*>(attackers + i * static_cast<size_t>(totalwar::kSideStride) +
                                                   totalwar::kSideCountry) == conquerorId)
                goal = g_tw.attackerGoal;
        }
        const uint8_t* type = *reinterpret_cast<uint8_t* const*>(war + goal);
        TwFunction f{};
        f.vtbl = g_tw.lambdaVtbl;
        f.conqueror = conqueror;
        f.threat = *reinterpret_cast<const int64_t*>(type + g_tw.threat);
        f.flags = totalwar::kSetOwnerFlags;
        f.self = &f;
        reinterpret_cast<TwCedeFn>(g_tw.cedePlanets)(system, enemy, &f);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TwSystemCountSeh(uint32_t* count) {
    __try {
        uint8_t* db = *g_tw.systemDb;
        *count = db ? *reinterpret_cast<uint32_t*>(db + 0x20) : 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void TwOff(const char* where) {
    g_twOn = false;
    Log(LogLevel::Error, "total_war", "fault %s; off", where);
}

void TwAfterNewDayCb(uint8_t*, int32_t, void*) {
    uint32_t systems = 0;
    if (!g_twOn)
        return;
    if (!TwSystemCountSeh(&systems)) {
        TwOff("reading the systems");
        return;
    }
    static std::vector<totalwar::Planet> buffer(kTwMaxPlanets);
    for (uint32_t slot = 0; slot < systems; ++slot) {
        uint8_t* system = nullptr;
        uint32_t starbaseOwner = totalwar::kNone;
        const int n = TwPlanetsSeh(slot, &system, &starbaseOwner, buffer.data());
        if (n < 0) {
            TwOff("reading a system's planets");
            return;
        }
        if (n == 0)
            continue;
        bool fault = false;
        const auto transfers = totalwar::Transfers(
            std::vector<totalwar::Planet>(buffer.begin(), buffer.begin() + n), starbaseOwner,
            [&](uint32_t a, uint32_t b) { return TwAtTotalWarSeh(a, b, &fault); },
            [&](uint32_t a, uint32_t b) { return TwTogetherSeh(a, b, &fault); });
        if (fault) {
            TwOff("reading the wars");
            return;
        }
        for (const auto& t : transfers) {
            Log(LogLevel::Info, "total_war", "system %u: country %u's occupied planets go to country %u", slot, t.enemy,
                t.conqueror);
            if (!TwCedeSeh(system, t.enemy, t.conqueror)) {
                TwOff("handing over a system's planets");
                return;
            }
        }
    }
}

void InstallTotalWar(HMODULE self, const locate::Image& img) {
    if (!BugFix(self, "total_war_shared_occupation", "total_war"))
        return;
    std::string error;
    if (!totalwar::Locate(img, g_tw, error)) {
        Log(LogLevel::Error, "total_war", "%s; off", error.c_str());
        return;
    }
    if (!TurnTickHubReady()) {
        Log(LogLevel::Error, "total_war", "the tick hook is not in; off");
        return;
    }
    g_twOn = true;
    g_hubs.SubscribeAfterNewDay("total_war", &TwAfterNewDayCb);
    Log(LogLevel::Info, "total_war",
        "on: ForEachCedeablePlanet +%llX, GetWarWith +%llX, IsTotalWar +%llX, IsInWarTogetherWith +%llX; planets +0x%X, "
        "starbase owner +0x%X, threat +0x%X",
        Rva(g_tw.cedePlanets), Rva(g_tw.getWarWith), Rva(g_tw.isTotalWar), Rva(g_tw.together), g_tw.systemPlanets,
        g_tw.systemOwner, g_tw.threat);
}
