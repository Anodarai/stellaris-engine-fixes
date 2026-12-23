// Part of mpstore_runtime_test.cpp. Use fake full-generation TPdxRefs to
// exercise the actual callbacks and the disk copy without a game process.
void CheckFleetSorting() {
    using namespace fleetsort;
    const Key alpha{"Fleet 2", 150}, beta{"Fleet 10", 50}, older{"Fleet 2", 90};
    Check(Less(Mode::Name, alpha, beta) && Less(Mode::Date, beta, alpha), "natural name vs creation order");
    Check(Less(Mode::Name, older, alpha) && !Less(Mode::Name, alpha, older), "same name uses creation date");
    Check(!Less(Mode::Name, alpha, alpha) && !Less(Mode::Date, alpha, alpha), "ties stable");
    Check(Less(Mode::Date, alpha, {"Fleet 10", 150}), "same date uses natural name");
    Check(Parse("date") == Mode::Date && Parse("vanilla") == Mode::Vanilla && Parse("?") == Mode::Name,
          "default order");
    Dates invalid;
    Check(!invalid.Restore("1 120\n1 125\n") && invalid.Get(1) == INT_MAX &&
          !invalid.Restore("1 50\n2 -1\n") && !invalid.Restore("3 2147483648\n"), "reject corrupt history");

    struct Object {
        uint32_t id;
        int count;
        uint32_t* ships;
    };
    struct Entry {
        uint64_t unused;
        Object* pointer;
    };
    struct Db {
        uint64_t padding[3];
        Entry* entries;
        uint32_t count;
    };
    uint32_t ships[] = {0, 1};
    Object parent{0, 2, ships}, child{0xfe000001, 0, ships};
    Object shipA{0, 90, nullptr}, shipB{1, 120, nullptr};
    Entry fleets[] = {{0, &parent}, {0, nullptr}}, vessels[] = {{0, &shipA}, {0, &shipB}};
    Db db{ {}, fleets, 2 }, shipDb{ {}, vessels, 2 };
    auto* fleetDbPtr = reinterpret_cast<uint8_t*>(&db);
    auto* shipDbPtr = reinterpret_cast<uint8_t*>(&shipDb);
    auto* source = reinterpret_cast<uint8_t*>(&parent);
    auto* target = reinterpret_cast<uint8_t*>(&child);
    g_fleet.fleetDb = &fleetDbPtr;
    g_fleet.shipDb = &shipDbPtr;
    g_fleet.fleetShipCountOffset = offsetof(Object, count);
    g_fleet.fleetShipsOffset = offsetof(Object, ships);
    g_fleet.shipDateOffset = offsetof(Object, count);
    int32_t state[] = {0, 150};
    auto* gameState = reinterpret_cast<uint8_t*>(state);
    g_bench.stateDate = sizeof(int32_t);
    g_origFleetCreate = [](uint8_t*, uint8_t* result, uint8_t*) { return result; };
    SeedFleetDates(gameState, false);
    shipA.count = 130;
    Check(FleetCreationDate(0, source) == 90, "old save seeded once, replacing oldest ship keeps date");
    fleets[1].pointer = &child;
    FleetCreateHook(gameState, target, nullptr);
    parent.count = child.count = 1;
    Check(FleetCreationDate(child.id, target) == 150 && FleetCreationDate(0, source) == 90,
          "split keeps original and stamps child with current date");

    // Click a sort choice without advancing the simulation or dispatching a frame.
    struct MockButton {
        uintptr_t* vtable;
        std::string label;
    };
    uintptr_t buttonTable[0x100 / sizeof(void*)]{};
    buttonTable[starbasetemplates::kButtonShowSlot / 8] =
        reinterpret_cast<uintptr_t>(+[](uint8_t*) {});
    MockButton buttons[] = {{buttonTable, {}}, {buttonTable, {}}, {buttonTable, {}}};
    int32_t tabType = 1;
    auto* view = reinterpret_cast<uint8_t*>(&tabType);
    uint8_t root{};
    auto& pane = g_fleetPanes[1];
    pane.root = &root;
    for (int i = kFleetName; i <= kFleetGame; ++i)
        pane.controls[i] = {kFleetSortObserver, view, &root,
                            reinterpret_cast<uint8_t*>(&buttons[i - kFleetName]), i};
    static int refreshes = 0;
    g_fleetListUpdate = [](uint8_t* v, bool force) {
        Check(force && uinavigation::Field<int>(v, 0) == 1, "sort click forces the native Ships list update");
        ++refreshes;
    };
    g_guiButtonText = reinterpret_cast<uint8_t*>(+[](uint8_t* b, const game::String* text, void*) {
        reinterpret_cast<MockButton*>(b)->label.assign(text->data(), text->size);
    });
    FleetSortClick(&pane.controls[kFleetDate], nullptr);
    Check(refreshes == 1 && g_fleetMode == Mode::Date && buttons[1].label == "[Oldest first]",
          "click updates the sort order and selection immediately");

    // Delay the writer until after changing mode and merging. Only the disk
    // snapshot should include fleet history, frozen at save acceptance.
    uint8_t* noSession = nullptr;
    g_mp.session = &noSession;
    g_origZipAndWrite = [](void*, const game::String*) {};
    g_storeOn = true;
    g_saveStore.Set("other", "value");
    auto path = game::Borrow("save games/test/fleets.sav");
    StoreSaveStarted(&path);
    Check(g_saveStore.Count() == 1 && g_saveStore.Get("other"), "UI data stays out of script state");
    g_saveStore = {};
    g_origZipAndWrite = nullptr;
    g_storeOn = false;
    g_mp.session = nullptr;
    FleetSortClick(&pane.controls[kFleetGame], nullptr);
    g_origCompare = [](void*, uint32_t a, uint32_t b) { return a > b; };
    g_origFleetUpdate = [](void*, bool) { return CompareHook(nullptr, 2, 1) ? 42 : 0; };
    Check(refreshes == 2 && g_fleetMode == Mode::Vanilla && FleetGroupUpdateHook(nullptr, false) == 42 &&
          g_fleetCompares == 0, "vanilla delegates to native comparator");
    pane = {};
    g_fleetListUpdate = nullptr;
    g_guiButtonText = nullptr;

    g_origFleetMerge = [](uint8_t*, uint8_t*) {};
    FleetMergeHook(source, target);
    Check(g_fleetDates.Get(child.id) == 150, "failed merge leaves dates intact");
    g_origFleetMerge = [](uint8_t* a, uint8_t* b) {
        --reinterpret_cast<Object*>(a)->count;
        ++reinterpret_cast<Object*>(b)->count;
    };
    parent.count = 2;
    FleetMergeHook(source, target);
    Check(g_fleetDates.Get(child.id) == 150 && g_fleetDates.Get(0) == 90, "partial transfer keeps both dates");
    FleetMergeHook(source, target);
    Check(g_fleetDates.Get(child.id) == 90 && g_fleetDates.Get(0) == INT_MAX, "old source merges into young target");
    state[1] = 180;
    FleetCreateHook(gameState, source, nullptr);
    parent.count = 1;
    FleetMergeHook(source, target);
    Check(g_fleetDates.Get(child.id) == 90, "old target keeps date");
    ResetFleetHistory();
    std::string error;
    pdxstore::Store disk;
    auto pending = TakeStoreSave(&path, &path);
    Check(pending.key == "test/fleets.sav" &&
          pdxstore::Deserialize(pdxstore::Serialize(pending.snapshot), disk, error), "load accepted date snapshot");
    RestoreFleetHistory(disk);
    SeedFleetDates(gameState, false);
    Check(g_fleetDates.Get(child.id) == 150 && g_fleetDates.Get(0) == 90 && g_fleetMode == Mode::Date &&
          disk.Count() == 1 && disk.Get("other"), "restore pre-merge snapshot and isolate UI data");
    child.id = 0xff000001;
    FleetCreateHook(gameState, target, nullptr);
    CaptureFleetHistory(disk);
    Check(g_fleetDates.Get(0xfe000001) == INT_MAX && g_fleetDates.Get(child.id) == 180, "slot reuse and pruning");
    ResetFleetHistory();
    SeedFleetDates(gameState, true);
    Check(g_fleetDates.Get(0) == 180 && g_fleetMode == Mode::Name, "new campaign clears history and sort mode");
    ResetFleetHistory();
    g_origFleetCreate = nullptr;
    g_origFleetMerge = nullptr;
    g_origFleetUpdate = nullptr;
    g_origCompare = nullptr;
    g_fleet = {};
    g_bench.stateDate = 0;
}
