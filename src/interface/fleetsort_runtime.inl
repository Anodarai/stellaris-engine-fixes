// Reorder Fleets belongs to the tab, beside its native controls. The tab owns the
// widgets, so changing UI mods, reloading or leaving the game also clears them.
locate::FleetTabs g_fleetTabs;
using FleetListUpdate = void (*)(uint8_t*, bool);
FleetListUpdate g_fleetListUpdate = nullptr;
game::AssignFn g_fleetTooltipAssign = nullptr;

enum FleetControl { kFleetToggle, kFleetTitle, kFleetClose, kFleetName, kFleetDate, kFleetGame, kFleetControlCount };
struct FleetPane {
    uint8_t* root = nullptr;
    GuiControl controls[kFleetControlCount]{};
    fleetsort::Mode applied = fleetsort::Mode::Name;
    int left = 0;
    bool open = false;
};
FleetPane g_fleetPanes[2]; // Government (Overview) and Ships

const char* const kFleetNames[] = {
    "sef_reorder_fleets", "sef_fleet_title", "sef_fleet_close",
    "sef_fleet_name", "sef_fleet_date", "sef_fleet_game"};
const char* const kFleetLabels[] = {"", "Reorder Fleets", "Close", "Name", "Oldest first", "Game order"};
const char* const kFleetSelectedLabels[] = {"[Name]", "[Oldest first]", "[Game order]"};

void ShowFleetPane(FleetPane& pane, bool open) {
    pane.open = open;
    for (int i = kFleetTitle; i < kFleetControlCount; ++i)
        GuiButtonShow(pane.controls[i].button, open);
    if (open) {
        for (int i = kFleetName; i <= kFleetGame; ++i)
            GuiButtonText(pane.controls[i].button, i - kFleetName == static_cast<int>(g_fleetMode)
                                                     ? kFleetSelectedLabels[i - kFleetName] : kFleetLabels[i]);
    }
}

// Existing native popups also sit to the left of the tab. Leave room for one
// that is already open instead of covering it or dismissing the player's options.
int FleetPopupWidth(uint8_t* tab) {
    using namespace uinavigation;
    int width = 0;
    for (auto offsets : {std::pair{g_fleetTabs.options, g_fleetTabs.optionsWindow},
                         std::pair{g_fleetTabs.colonies, g_fleetTabs.coloniesWindow}}) {
        auto* popup = Field<uint8_t*>(tab, offsets.first);
        auto* window = popup ? Field<uint8_t*>(popup, offsets.second) : nullptr;
        if (window && Field<uint8_t>(window, 0x41)) {
            Point size{};
            g_guiWindowGetSize(window, &size);
            if (size.x > 0 && size.x <= 800)
                width = (std::max)(width, size.x + 8);
        }
    }
    return width;
}

void PlaceFleetPane(FleetPane& pane, uint8_t* tab) {
    const int left = -298 - FleetPopupWidth(tab);
    if (pane.left == left)
        return;
    pane.left = left;
    GuiButtonPlace(pane.controls[kFleetTitle].button, {left, 0, 222, 28});
    GuiButtonPlace(pane.controls[kFleetClose].button, {left + 222, 0, 68, 28});
    constexpr int widths[] = {82, 102, 106};
    int x = left;
    for (int i = kFleetName; i <= kFleetGame; ++i) {
        const int width = widths[i - kFleetName];
        GuiButtonPlace(pane.controls[i].button, {x, 28, width, 27});
        x += width;
    }
}

void FleetSortClick(GuiControl* control, const void*) {
    __try {
        if (g_fleetFailed)
            return;
        auto* view = control->view;
        const int tab = uinavigation::Field<int>(view, g_fleetTabs.tabType);
        if (tab < 0 || tab >= static_cast<int>(std::size(g_fleetPanes)))
            return;
        auto& pane = g_fleetPanes[tab];
        if (control->root != pane.root)
            return;
        if (control->action == kFleetToggle) {
            if (!pane.open)
                PlaceFleetPane(pane, view);
            ShowFleetPane(pane, !pane.open);
        } else if (control->action == kFleetClose) {
            ShowFleetPane(pane, false);
        } else if (control->action >= kFleetName && control->action <= kFleetGame) {
            const auto mode = static_cast<fleetsort::Mode>(control->action - kFleetName);
            if (g_fleetMode == mode)
                return;
            g_fleetMode = mode;
            g_fleetOrdersLogged = 0;
            // Force the full native update. Its ordinary path can count rows
            // without rebuilding them, in particular while paused.
            g_fleetListUpdate(view, true);
            pane.applied = g_fleetMode;
            ShowFleetPane(pane, true);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log(LogLevel::Warn, "fleets", "could not apply the outliner control");
    }
}

const GuiControl::Callback kFleetSortObserver[] = {
    GuiControlIgnore, FleetSortClick, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore};

bool FleetSortTooltip(void*, const void*, game::String* instant) {
    constexpr char text[] = "Reorder Fleets";
    __try {
        g_fleetTooltipAssign(instant, text, sizeof(text) - 1);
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

bool BuildFleetPane(uint8_t* tab, int index, uint8_t* root, FleetPane& pane) {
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
    if (!anchor || !FleetButtonType(textType) || !GuiButtonMeasureSize(anchor, anchorSize))
        return false;
    g_guiWindowGetSize(root, &size);
    if (size.x < 160)
        return false;

    const auto at = Field<Point>(anchor, kButtonPosition);
    const bool icon = FleetButtonType(colonyType);
    const int width = icon ? anchorSize.x : 46;
    const bool reserveColonySlot = index == 0 || !colonyButton || Field<uint8_t>(colonyButton, 0x41);
    const int shift = reserveColonySlot ? width + 5 : 0;
    const PanelRect toggle{at.x - shift, at.y, width, anchorSize.y};
    if (toggle.x < 0 || toggle.x + toggle.w > size.x)
        return false;

    pane = {};
    pane.root = root;
    pane.applied = g_fleetMode;
    for (int i = kFleetTitle; i < kFleetControlCount; ++i) {
        const auto* observer = i == kFleetTitle ? kGuiInertObserver : kFleetSortObserver;
        if (auto* existing = GuiWindowButton(root, kFleetNames[i])) {
            pane.controls[i] = {observer, tab, root, existing, i};
        } else if (!GuiCreateButton(textType, root, size, {}, kFleetNames[i], kFleetLabels[i], pane.controls[i], tab,
                                    root, i, nullptr, 0, observer)) {
            ShowFleetPane(pane, false);
            return false;
        }
    }
    ShowFleetPane(pane, false);
    if (auto* existing = GuiWindowButton(root, kFleetNames[kFleetToggle])) {
        pane.controls[kFleetToggle] = {kFleetSortObserver, tab, root, existing, kFleetToggle};
        return true;
    }
    auto* button = GuiCreateButton(icon ? colonyType : textType, root, size, toggle, kFleetNames[kFleetToggle],
                                   icon ? "" : "Sort", pane.controls[kFleetToggle], tab, root, kFleetToggle,
                                   icon ? colonyButton : nullptr, shift, kFleetSortObserver);
    if (!button)
        return false;
    Method<PointerMethod>(button, guislots::Slot(guislots::kSetTooltipHandler))(
        button, reinterpret_cast<uint8_t*>(&g_fleetSortTooltip));
    Log(LogLevel::Debug, "fleets", "Reorder Fleets attached to tab %d at %d,%d", index, toggle.x, toggle.y);
    return true;
}

// The original call runs even if a GUI was reloaded or a layout has no suitable
// controls. Inactive tabs get the new order when next shown.
void FleetTabUpdate(uint8_t* tab, bool force) {
    using namespace uinavigation;
    const int index = Field<int>(tab, g_fleetTabs.tabType);
    if (index < 0 || index >= static_cast<int>(std::size(g_fleetPanes)) || g_fleetFailed) {
        g_fleetListUpdate(tab, force);
        return;
    }
    auto& pane = g_fleetPanes[index];
    auto* root = Field<uint8_t*>(tab, 0x78); // CGuiView::_pWindow
    const bool visible = root && Field<uint8_t>(root, 0x41);
    g_fleetListUpdate(tab, force || (visible && pane.applied != g_fleetMode));
    if (!visible)
        return;
    __try {
        auto* live = GuiWindowButton(root, kFleetNames[kFleetToggle]);
        if (pane.root != root || pane.controls[kFleetToggle].button != live) {
            if (!BuildFleetPane(tab, index, root, pane)) {
                pane.root = root;
                Log(LogLevel::Warn, "fleets", "could not attach Reorder Fleets to tab %d", index);
            }
        }
        if (pane.open) {
            PlaceFleetPane(pane, tab);
            if (pane.applied != g_fleetMode)
                ShowFleetPane(pane, true);
        }
        pane.applied = g_fleetMode;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        pane = {};
        pane.root = root;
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
