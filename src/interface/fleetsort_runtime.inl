// The military fleet header shares outliner_title_entry_window with other
// groups. Attach only from its UpdateInternal, never modify the shared type.
locate::FleetHeader g_fleetHeader;
game::AssignFn g_fleetTooltipAssign = nullptr;
GuiControl g_fleetSortControl;
bool g_fleetButtonOn = false;

void FleetSortClick(GuiControl*, const void*) {
    if (g_fleetButtonOn) {
        g_fleetMode = fleetsort::Next(g_fleetMode);
        g_fleetOrdersLogged = 0;
    }
}

const GuiControl::Callback kFleetSortObserver[] = {
    GuiControlIgnore, FleetSortClick, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore};

bool FleetSortTooltip(void*, const void*, game::String* instant) {
    __try {
        const char* text = g_fleetMode == fleetsort::Mode::Name
            ? "Sorted by name, then creation date.\nClick to sort by creation date, oldest first."
            : g_fleetMode == fleetsort::Mode::Date
            ? "Sorted by creation date, oldest first.\nClick to use the game's original order."
            : "Using the game's original fleet order.\nClick to sort by name.";
        g_fleetTooltipAssign(instant, text, strlen(text));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* FleetSortTooltipDestroy(void* self, unsigned) {
    return self;
}

const void* const kFleetSortTooltipVtable[] = {reinterpret_cast<const void*>(&FleetSortTooltip),
                                               reinterpret_cast<const void*>(&FleetSortTooltipDestroy)};
struct {
    const void* const* vtable;
} g_fleetSortTooltip{kFleetSortTooltipVtable};

bool FleetSortButton(uint8_t* group) {
    using namespace uinavigation;
    if (group[g_fleetHeader.ownership] != 0) // leased-out group bypasses the sort
        return true;
    auto* window = Field<uint8_t*>(group, g_fleetHeader.window);
    if (!window)
        return true;

    // Look up the live control by name on every pass. A reload can reuse the same
    // window address. The observer is shared and never uses a cached object pointer.
    constexpr char name[] = "sef_fleet_sort";
    if (auto* existing = GuiWindowButton(window, name)) {
        if (existing != g_fleetSortControl.button || g_fleetSortControl.action != static_cast<int>(g_fleetMode)) {
            GuiButtonText(existing, fleetsort::Label(g_fleetMode));
            g_fleetSortControl.button = existing;
            g_fleetSortControl.action = static_cast<int>(g_fleetMode);
        }
        return true;
    }
    auto* gui = Field<uint8_t*>(window, 0xb10);
    auto* panel = gui ? GuiType(gui + 0x110, "select_new_tenet_view") : nullptr;
    auto* type = panel ? GuiType(panel + 0x2d0, "reroll_button") : nullptr; // resizable, cg_16b
    if (!type || Method<void (*)()>(type, 0x68) != reinterpret_cast<void (*)()>(g_navigation.locations.buttonFactory))
        return false;
    Point size{};
    g_guiWindowGetSize(window, &size);
    if (size.x < 210 || size.y < 24)
        return false;
    // Vanilla title ends at x=144 and amount starts at x=210.
    auto* button = GuiCreateButton(type, window, size, {146, 3, 62, 22}, name, fleetsort::Label(g_fleetMode),
                                   g_fleetSortControl, nullptr, nullptr, static_cast<int>(g_fleetMode),
                                   nullptr, 0, kFleetSortObserver);
    if (!button)
        return false;
    Method<PointerMethod>(button, guislots::Slot(guislots::kSetTooltipHandler))(
        button, reinterpret_cast<uint8_t*>(&g_fleetSortTooltip));
    Log(LogLevel::Debug, "fleets", "sort button attached to %dx%d header", size.x, size.y);
    return true;
}

void UpdateFleetSortButton(uint8_t* group) {
    if (!g_fleetButtonOn)
        return;
    __try {
        if (FleetSortButton(group))
            return;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    g_fleetButtonOn = false;
    Log(LogLevel::Warn, "fleets", "could not attach the sort button; keeping the configured order");
}

void InstallFleetSorting(HMODULE self, const locate::Image& img) {
    g_fleetDefault = g_fleetMode = fleetsort::Parse(ini::LowerAscii(IniText(self, "interface", "fleet_sort", "name")));
    if (!g_origCompare || !g_fleet.fleetGroupVtblSlot)
        return;
    std::string error;
    locate::FleetHistoryLocations history;
    // With script storage disabled still reset on a load or new game. Its store
    // listeners return immediately and no disk writer is installed in that case.
    if ((!SaveHubReady() && !InstallSaves(img)) || !g_bench.stateDate ||
        !locate::LocateFleetHistory(img, g_fleet, g_bench.gameState, history, error)) {
        Log(LogLevel::Warn, "fleets", "fleet history unavailable (%s); using ship dates", error.c_str());
    } else {
        const uint32_t gid = g_hooks.BeginGroup("fleet_dates");
        if (!RegisterJumpHook("fleet_dates", history.create, history.createStolen,
                              reinterpret_cast<void*>(&FleetCreateHook), reinterpret_cast<void**>(&g_origFleetCreate),
                              hooks::Role::Around, hooks::kFlagNone, 0, gid) ||
            !RegisterJumpHook("fleet_dates", history.merge, history.mergeStolen,
                              reinterpret_cast<void*>(&FleetMergeHook), reinterpret_cast<void**>(&g_origFleetMerge),
                              hooks::Role::Around, hooks::kFlagNone, 0, gid)) {
            g_hooks.AbortGroup(gid);
            Log(LogLevel::Warn, "fleets", "creation and merge hooks unavailable; using ship dates");
        } else {
            Log(LogLevel::Info, "fleets", "creation +%llX, merge +%llX, %s", Rva(history.create), Rva(history.merge),
                g_storeOn && g_origZipAndWrite ? "per-save dates" : "session dates");
        }
    }

    locate::LexerLocations lexer;
    if (!locate::LocateFleetHeader(img, g_fleet, g_fleetHeader, error) ||
        !EnsureGuiReloadHub(img, &error) || !EnsureGuiWidgets(img, error) || !g_guiWindowGetSize ||
        !locate::LocateLexer(img, lexer, error)) {
        Log(LogLevel::Warn, "fleets", "sort button unavailable (%s); keeping the configured order", error.c_str());
        return;
    }
    g_fleetTooltipAssign = reinterpret_cast<game::AssignFn>(lexer.assign);
    g_fleetButtonOn = true;
}
