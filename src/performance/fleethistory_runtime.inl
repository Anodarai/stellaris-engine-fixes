// Included after the tick locations and before the save callbacks. The game's
// simulation never reads these dates. Lock order is store, then fleet dates.
using FleetCreateFn = uint8_t* (__fastcall*)(uint8_t*, uint8_t*, uint8_t*);
using FleetMergeFn = void (__fastcall*)(uint8_t*, uint8_t*);
FleetCreateFn g_origFleetCreate = nullptr;
FleetMergeFn g_origFleetMerge = nullptr;
std::mutex g_fleetDateLock;
fleetsort::Dates g_fleetDates;
constexpr char kFleetDatesKey[] = "sef.fleets.dates.v1";
constexpr char kFleetModeKey[] = "sef.fleets.sort.v1";

int32_t FleetCreationDate(uint32_t id, uint8_t* fleet) {
    std::lock_guard<std::mutex> lock(g_fleetDateLock);
    const int32_t date = g_fleetDates.Get(id);
    return date != INT_MAX ? date : static_cast<int32_t>(FleetAgeRaw(fleet));
}

uint32_t FleetRef(uint8_t* fleet) {
    return *reinterpret_cast<uint32_t*>(fleet + g_fleet.fleetIdOffset);
}

int FleetShipCount(uint8_t* fleet) {
    return *reinterpret_cast<int*>(fleet + g_fleet.fleetShipCountOffset);
}

bool ReadFleetBirth(uint8_t* state, uint8_t* fleet, uint32_t& id, int32_t& now) {
    __try {
        id = FleetRef(fleet);
        now = *reinterpret_cast<int32_t*>(state + g_bench.stateDate);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint8_t* __fastcall FleetCreateHook(uint8_t* state, uint8_t* design, uint8_t* country) {
    auto* fleet = g_origFleetCreate(state, design, country);
    uint32_t id;
    int32_t now;
    if (fleet && ReadFleetBirth(state, fleet, id, now)) {
        std::lock_guard<std::mutex> lock(g_fleetDateLock);
        g_fleetDates.Created(id, now);
    }
    return fleet;
}

// The source moves into the argument. MergeWith can return early or leave
// ships behind. Re-resolve both references after the call, never dereference
// the old source pointer (it may already be gone).
struct FleetMerge {
    uint32_t from, to;
    int before;

    bool Read(uint8_t* source, uint8_t* target) {
        __try {
            from = FleetRef(source);
            to = FleetRef(target);
            before = FleetShipCount(target);
            return from != to && FleetShipCount(source) > 0 && before >= 0;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    bool Completed() const {
        __try {
            auto* source = ResolveRef(*g_fleet.fleetDb, from, g_fleet.fleetIdOffset);
            auto* target = ResolveRef(*g_fleet.fleetDb, to, g_fleet.fleetIdOffset);
            return target && FleetShipCount(target) > before && (!source || FleetShipCount(source) == 0);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }
};

void __fastcall FleetMergeHook(uint8_t* source, uint8_t* target) {
    FleetMerge merge{};
    const bool track = merge.Read(source, target);
    g_origFleetMerge(source, target);
    if (track && merge.Completed()) {
        std::lock_guard<std::mutex> lock(g_fleetDateLock);
        g_fleetDates.Merged(merge.from, merge.to);
    }
}

// One database walk after loading, including fleets hidden from the outliner.
// Use the oldest ship only to seed an old save. Starting fleets get the start date.
bool SeedFleetDatesRaw(uint8_t* state, bool newGame) {
    __try {
        auto* db = *g_fleet.fleetDb;
        if (!db)
            return false;
        const auto now = *reinterpret_cast<int32_t*>(state + g_bench.stateDate);
        const auto count = *reinterpret_cast<uint32_t*>(db + game::kDbCountOffset);
        auto* table = *reinterpret_cast<uint8_t**>(db + game::kDbEntriesOffset);
        if (count > 0x1000000)
            return false;
        for (uint32_t i = 0; i < count; ++i) {
            auto* fleet = *reinterpret_cast<uint8_t**>(table + 8 + size_t(i) * 16);
            if (!fleet)
                continue;
            uint32_t id = FleetRef(fleet);
            if ((id & 0xffffff) != i || g_fleetDates.Get(id) != INT_MAX)
                continue;
            int32_t oldest = newGame ? now : static_cast<int32_t>(FleetAgeRaw(fleet));
            g_fleetDates.Created(id, oldest > 0 && oldest < now ? oldest : now);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SeedFleetDates(uint8_t* state, bool newGame) {
    if (!g_origFleetCreate)
        return;
    std::lock_guard<std::mutex> lock(g_fleetDateLock);
    if (!SeedFleetDatesRaw(state, newGame))
        Log(LogLevel::Warn, "fleets", "could not initialize all fleet dates");
}

void ResetFleetHistory() {
    std::lock_guard<std::mutex> lock(g_fleetDateLock);
    g_fleetDates = {};
    g_fleetMode = g_fleetDefault;
    g_fleetOrdersLogged = 0;
}

// Keep UI data out of script-visible stores and multiplayer snapshots. It is
// inserted only in the pending disk copy and removed immediately on disk read.
void RestoreFleetHistory(pdxstore::Store& store) {
    std::lock_guard<std::mutex> lock(g_fleetDateLock);
    if (auto* text = store.Get(kFleetDatesKey); text && !g_fleetDates.Restore(*text))
        Log(LogLevel::Warn, "fleets", "invalid fleet dates; estimating from surviving ships");
    if (auto* mode = store.Get(kFleetModeKey))
        g_fleetMode = fleetsort::Parse(*mode);
    store.Remove(kFleetDatesKey);
    store.Remove(kFleetModeKey);
}

bool FleetStillAlive(uint32_t id) {
    __try {
        return ResolveRef(*g_fleet.fleetDb, id, g_fleet.fleetIdOffset) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true; // preserve the recorded date on a read fault
    }
}

void CaptureFleetHistory(pdxstore::Store& snapshot) {
    if (!g_origFleetCreate)
        return;
    std::lock_guard<std::mutex> lock(g_fleetDateLock);
    g_fleetDates.Prune(FleetStillAlive);
    const char* mode = g_fleetMode == fleetsort::Mode::Date ? "date" :
                       g_fleetMode == fleetsort::Mode::Vanilla ? "vanilla" : "name";
    if (!snapshot.Set(kFleetDatesKey, g_fleetDates.Serialize()) || !snapshot.Set(kFleetModeKey, mode))
        Log(LogLevel::Warn, "fleets", "save store full; fleet history incomplete");
}
