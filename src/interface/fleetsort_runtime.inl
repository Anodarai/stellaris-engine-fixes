// Reorder Fleets belongs to the tab, beside its native controls. The tab owns the
// widgets, so changing UI mods, reloading or leaving the game also clears them.
locate::FleetTabs g_fleetTabs;
using FleetListUpdate = void (*)(uint8_t*, bool);
FleetListUpdate g_fleetListUpdate = nullptr;
game::AssignFn g_fleetTooltipAssign = nullptr;

// One button that steps through the orders. A panel of buttons can't live in the tab window: the
// window clips what lies outside it, and showing it shows every child again, hidden ones included.
struct FleetToggle {
    uint8_t* root = nullptr;
    GuiControl control{};
    fleetsort::Mode applied = fleetsort::Mode::Name;
};
FleetToggle g_fleetToggles[2]; // Government (Overview) and Ships

constexpr char kFleetToggleName[] = "sef_reorder_fleets";

void FleetSortClick(GuiControl* control, const void*) {
    __try {
        if (g_fleetFailed)
            return;
        auto* view = control->view;
        const int tab = uinavigation::Field<int>(view, g_fleetTabs.tabType);
        if (tab < 0 || tab >= static_cast<int>(std::size(g_fleetToggles)))
            return;
        auto& toggle = g_fleetToggles[tab];
        if (control->root != toggle.root)
            return;
        g_fleetMode = fleetsort::Next(g_fleetMode);
        g_fleetOrdersLogged = 0;
        Log(LogLevel::Debug, "fleets", "order set to %s", fleetsort::Label(g_fleetMode));
        // Force the full native update. Its ordinary path can count rows
        // without rebuilding them, in particular while paused.
        g_fleetListUpdate(view, true);
        toggle.applied = g_fleetMode;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log(LogLevel::Warn, "fleets", "could not apply the outliner control");
    }
}

const GuiControl::Callback kFleetSortObserver[] = {
    GuiControlIgnore, FleetSortClick, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore};

bool FleetSortTooltip(void*, const void*, game::String* instant) {
    char text[128];
    const int length = snprintf(text, sizeof(text), "Reorder Fleets\nCurrent order: %s\nClick for: %s",
                                fleetsort::Label(g_fleetMode), fleetsort::Label(fleetsort::Next(g_fleetMode)));
    __try {
        g_fleetTooltipAssign(instant, text, static_cast<size_t>(length));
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

bool FleetButtonType(uint8_t* type) {
    return type && uinavigation::Method<void (*)()>(type, 0x68) ==
                       reinterpret_cast<void (*)()>(g_navigation.locations.buttonFactory);
}

bool BuildFleetToggle(uint8_t* tab, int index, uint8_t* root, FleetToggle& out) {
    using namespace uinavigation;
    using namespace starbasetemplates;
    auto* colonyButton = GuiWindowButton(root, "rearrange");
    auto* optionsButton = GuiWindowButton(root, "options");
    auto* gui = Field<uint8_t*>(root, 0xb10);
    auto* colonyType = colonyButton ? Field<uint8_t*>(colonyButton, kButtonType) : nullptr;
    auto* nativePane = gui ? GuiType(gui + 0x110, "outliner_rearrange_window") : nullptr;
    auto* textType = nativePane ? GuiType(nativePane + 0x2d0, "sort_name") : nullptr;
    // Some layouts omit the rearrange control on Ships. Derive a text
    // button position from Options in that case.
    auto* anchor = colonyButton ? colonyButton : optionsButton;
    Point anchorSize{}, size{};
    const bool icon = FleetButtonType(colonyType);
    if (!anchor || !(icon || FleetButtonType(textType)) || !GuiButtonMeasureSize(anchor, anchorSize))
        return false;
    g_guiWindowGetSize(root, &size);
    if (size.x < 160)
        return false;

    const auto at = Field<Point>(anchor, kButtonPosition);
    const int width = icon ? anchorSize.x : 46;
    const bool reserveColonySlot = index == 0 || !colonyButton || Field<uint8_t>(colonyButton, 0x41);
    const int shift = reserveColonySlot ? width + 5 : 0;
    const PanelRect toggle{at.x - shift, at.y, width, anchorSize.y};
    if (toggle.x < 0 || toggle.x + toggle.w > size.x)
        return false;

    out = {};
    out.root = root;
    out.applied = g_fleetMode;
    if (auto* existing = GuiWindowButton(root, kFleetToggleName)) {
        out.control = {kFleetSortObserver, tab, root, existing, 0};
        return true;
    }
    auto* button = GuiCreateButton(icon ? colonyType : textType, root, size, toggle, kFleetToggleName,
                                   icon ? "" : "Sort", out.control, tab, root, 0,
                                   icon ? colonyButton : nullptr, shift, kFleetSortObserver);
    if (!button)
        return false;
    Method<PointerMethod>(button, guislots::Slot(guislots::kSetTooltipHandler))(
        button, reinterpret_cast<uint8_t*>(&g_fleetSortTooltip));
    // A new widget starts hidden and the window is already on screen: only its next Show would reach it.
    GuiButtonShow(button, true);
    Log(LogLevel::Debug, "fleets", "Reorder Fleets attached to tab %d at %d,%d", index, toggle.x, toggle.y);
    return true;
}

// The original call runs even if a GUI was reloaded or a layout has no suitable
// controls. Inactive tabs get the new order when next shown.
void FleetTabUpdate(uint8_t* tab, bool force) {
    using namespace uinavigation;
    const int index = Field<int>(tab, g_fleetTabs.tabType);
    if (index < 0 || index >= static_cast<int>(std::size(g_fleetToggles)) || g_fleetFailed) {
        g_fleetListUpdate(tab, force);
        return;
    }
    auto& toggle = g_fleetToggles[index];
    auto* root = Field<uint8_t*>(tab, 0x78); // CGuiView::_pWindow
    const bool visible = root && Field<uint8_t>(root, 0x41);
    g_fleetListUpdate(tab, force || (visible && toggle.applied != g_fleetMode));
    if (!visible)
        return;
    __try {
        auto* live = GuiWindowButton(root, kFleetToggleName);
        if (toggle.root != root || toggle.control.button != live) {
            if (!BuildFleetToggle(tab, index, root, toggle)) {
                toggle.root = root;
                Log(LogLevel::Warn, "fleets", "could not attach Reorder Fleets to tab %d", index);
            }
        }
        toggle.applied = g_fleetMode;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        toggle = {};
        toggle.root = root;
        Log(LogLevel::Warn, "fleets", "failed to attach the outliner controls on tab %d", index);
    }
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
    if (!locate::LocateFleetTabs(img, g_fleetTabs, error) ||
        !EnsureGuiReloadHub(img, &error) || !EnsureGuiWidgets(img, error) || !g_guiWindowGetSize ||
        !g_guiButtonMoveTo || !locate::LocateLexer(img, lexer, error)) {
        Log(LogLevel::Warn, "fleets", "sort button unavailable (%s); keeping the configured order", error.c_str());
        return;
    }
    g_fleetTooltipAssign = reinterpret_cast<game::AssignFn>(lexer.assign);
    g_fleetListUpdate = reinterpret_cast<FleetListUpdate>(g_fleetTabs.listUpdate);
    if (!RedirectCall(g_fleetTabs.updateCall, reinterpret_cast<const void*>(&FleetTabUpdate)))
        Log(LogLevel::Warn, "fleets", "could not hook the outliner tab update; keeping the configured order");
}
