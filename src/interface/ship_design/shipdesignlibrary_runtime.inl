// Included by dllmain.cpp after guihelpers_runtime.inl, whose button cloning, placement and naming
// dialog it shares (independently of starbase_templates).
// Everything runs on the game's main thread (clicks, the frame hook).
//
// The ship designer gets a "Design library" button. It opens a panel of buttons: Save current,
// Load selected, a paged list of saved designs, Delete (two clicks) and Close. Saved designs live in
// the global sefdata store (shipdesignlibrary::kStoreKey), so every game and empire sees them.
// Loading starts a new design of the saved hull the way the hull picker does, then places the saved
// sections, components and required components through the designer, checking each the way the
// designer does; whatever can't be placed is left empty and listed in a popup.
//
// Look and place: the content mod mods/sef_ship_design_library_ui defines the window type
// kDesignSkinWindow with one button type per role (kDesignSkinNames). The "toggle" and "background"
// types keep their .gui position, orientation and size, so the mod places the button and the panel;
// the other roles only lend their look. Without the mod, or for a role it leaves out, a control is a
// clone of a vanilla button with a resizable sprite (kDesignBuiltIn); the toggle then sits right of
// the tabs below the window and the panel just right of it (sdl::DefaultToggle, DefaultPanel). The
// panel's backdrop ends below the status line, which follows the last row shown.
//
// The code is in parts this file includes: shipdesignlibrary_read.inl (reading the open design),
// shipdesignlibrary_load.inl (loading a saved one) and shipdesignlibrary_panel.inl (the panel and its
// clicks). This file keeps the state, the frame hook, adding the controls and the installer.
namespace sdl = shipdesignlibrary;
sdl::Locations g_designLib;
std::atomic<bool> g_designLibOn{false};
sdl::Library g_designLibrary; // main thread only; written to the global store under g_storeLock
GuiControl g_designControls[sdl::kControls];
GuiControl g_designBackground; // inert; none without the content mod
enum DesignSkinRole { kDesignToggle, kDesignAction, kDesignPager, kDesignLabel, kDesignRow, kDesignBack, kDesignRoles };
constexpr const char* kDesignSkinWindow = "sef_ship_design_library_skin";
constexpr const char* kDesignSkinNames[kDesignRoles] = {"toggle", "action", "pager", "label", "row", "background"};
struct DesignPanel {
    uint8_t* view = nullptr;                  // the CShipDesigner
    uint8_t* root = nullptr;                  // its window when the controls were made
    uintptr_t viewVtable = 0, rootVtable = 0; // to recognise a destroyed view or window
    bool built = false, open = false, follow = true, shown = false;
    bool rowIndent = false;                   // the content mod's rows are left-aligned
    int layoutRows = -1;                      // rows Delete/Close and the backdrop are placed for
    int page = 0;
    sdl::Geometry geometry;
    std::string selected;
    std::string rows[sdl::kMaxRows];
    std::string deleteName;
    ULONGLONG deleteAt = 0;
    std::string notice;
    ULONGLONG noticeAt = 0;
};
DesignPanel g_designPanel;
sdl::Design g_designPending; // the design being named in the Save dialog

using starbasetemplates::ReadField;
using starbasetemplates::CopyMemoryChecked;

void DesignFitRows(int shown);

#include "shipdesignlibrary_read.inl"
#include "shipdesignlibrary_load.inl"
#include "shipdesignlibrary_panel.inl"

// Every frame: showing a window re-shows all of its children, including a closed panel's buttons,
// so the panel's visibility is applied again while the designer is shown.
void ShipDesignLibraryFrameCpp() {
    auto& p = g_designPanel;
    if (!g_designLibOn || !p.built || !p.view)
        return;
    // The designer and its window die with the game session (or a GUI reload) without telling us.
    // A destroyed object no longer has its class's vftable, so nothing below runs on a dead one;
    // the controls are made again when the new designer's window loads.
    uintptr_t viewTable = 0, rootTable = 0;
    uint8_t* root = nullptr;
    uint8_t shownByte = 0;
    if (!CopyMemoryChecked(&viewTable, p.view, sizeof(viewTable)) || viewTable != p.viewVtable ||
        !CopyMemoryChecked(&root, p.view + 0x78, sizeof(root)) || root != p.root ||
        !CopyMemoryChecked(&rootTable, root, sizeof(rootTable)) || rootTable != p.rootVtable ||
        !CopyMemoryChecked(&shownByte, root + starbasetemplates::kWindowShown, 1)) {
        p.built = false;
        p.view = nullptr;
        return;
    }
    const bool shown = shownByte != 0;
    // Applied when the designer appears and twice a second while it is shown; this also expires
    // notices and the Delete confirmation.
    static ULONGLONG refreshed = 0;
    const auto now = GetTickCount64();
    if (shown && (!p.shown || now - refreshed > 500)) {
        refreshed = now;
        DesignRefresh();
    }
    p.shown = shown;
}
void ShipDesignLibraryFrameGuarded() {
    try {
        ShipDesignLibraryFrameCpp();
    } catch (...) {
        DesignOff("error refreshing the library panel");
    }
}
void ShipDesignLibraryFrame() {
    __try {
        ShipDesignLibraryFrameGuarded();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        DesignOff("fault refreshing the library panel");
    }
}

// The ship designer's choose_role button type: a text button in vanilla and in UI mods.
uint8_t* DesignButtonType(uint8_t* gui) {
    using namespace uinavigation;
    auto* window = gui ? GuiType(gui + 0x110, "ship_designer") : nullptr;
    auto* controls = window ? GuiType(window + 0x2d0, "controls") : nullptr;
    auto* type = controls ? GuiType(controls + 0x2d0, "choose_role") : nullptr;
    return type && Method<void (*)()>(type, 0x68) == reinterpret_cast<void (*)()>(g_navigation.locations.buttonFactory)
               ? type
               : nullptr;
}

// Vanilla button types that lend each role a resizable look when the content mod defines none: the
// first of each list that exists and is a standard button. UI mods that restyle these sprites restyle
// the panel too. The designer's own choose_role (a fixed 150x24 sprite) is the last resort.
struct DesignSkinPath {
    const char* window;
    const char* button;
};
constexpr DesignSkinPath kDesignBuiltIn[kDesignRoles][2] = {
    // toggle, action: GFX_tiling_button_standard
    {{"select_new_tenet_view", "reroll_button"}, {"trait_selection_entry", "assign_trait_button"}},
    {{"select_new_tenet_view", "reroll_button"}, {"trait_selection_entry", "assign_trait_button"}},
    // pager, row: GFX_tiling_button_standard_seethrough (the designer's role picker's rows)
    {{"ship_role_entry", "select_role_button"}, {"subclass_selection_entry", "assign_trait_button"}},
    // label: GFX_invisible
    {{"mp_game_setup", "version_button"}, {"ingame_lobby_chat_text", "select"}},
    {{"ship_role_entry", "select_role_button"}, {"subclass_selection_entry", "assign_trait_button"}},
    // background: GFX_tile_outliner_bg_solid, else GFX_tiles_dark_area_cut_8
    {{"ideologies_view", "background"}, {"category_entry", "bg"}},
};

uint8_t* DesignStandardButton(uint8_t* type) {
    using namespace uinavigation;
    return type && Method<void (*)()>(type, 0x68) == reinterpret_cast<void (*)()>(g_navigation.locations.buttonFactory)
               ? type
               : nullptr;
}

// The content mod's button type for each role (`fromMod`), else a vanilla one, else nullptr.
void DesignLoadSkin(uint8_t* gui, uint8_t* (&types)[kDesignRoles], bool (&fromMod)[kDesignRoles],
                    const char* component = "ship_design_library") {
    using namespace uinavigation;
    auto* window = gui ? GuiType(gui + 0x110, kDesignSkinWindow) : nullptr;
    int mod = 0, builtIn = 0;
    for (int role = 0; role < kDesignRoles; ++role) {
        auto* type = window ? DesignStandardButton(GuiType(window + 0x2d0, kDesignSkinNames[role])) : nullptr;
        fromMod[role] = type != nullptr;
        for (const auto& path : kDesignBuiltIn[role]) {
            if (type)
                break;
            auto* parent = gui ? GuiType(gui + 0x110, path.window) : nullptr;
            type = parent ? DesignStandardButton(GuiType(parent + 0x2d0, path.button)) : nullptr;
        }
        mod += fromMod[role];
        builtIn += type && !fromMod[role];
        types[role] = type;
    }
    Log(LogLevel::Info, component, "panel look: %d of %d button types from the content mod%s, %d vanilla",
        mod, static_cast<int>(kDesignRoles), window ? "" : " (not loaded)", builtIn);
}

// Where the game's loader put a button cloned with an empty rect: its type's position for its
// orientation (CButtonStandard::_position, after orientation and centring), at its type's size.
bool DesignPlacedRect(uint8_t* button, sdl::Rect& rect) {
    using namespace uinavigation;
    using namespace starbasetemplates;
    Point size{};
    if (!button || !GuiButtonMeasureSize(button, size, 4000))
        return false;
    const auto at = Field<Point>(button, kButtonPosition);
    rect = {at.x, at.y, size.x, size.y};
    return true;
}

void DesignPlace(uint8_t* button, const sdl::Rect& r) {
    if (button)
        GuiButtonPlace(button, {r.x, r.y, r.w, r.h});
}

// Delete/Close, the status line and the backdrop follow the last row shown.
void DesignFitRows(int shown) {
    auto& p = g_designPanel;
    if (shown == p.layoutRows)
        return;
    p.layoutRows = shown;
    for (int control : {sdl::kDelete, sdl::kClose, sdl::kStatus})
        DesignPlace(g_designControls[control].button, sdl::Layout(control, p.geometry, shown));
    DesignPlace(g_designBackground.button, sdl::Backdrop(p.geometry, shown));
}

void AddShipDesignControlsImpl(uint8_t* view, bool reloaded) {
    using namespace uinavigation;
    const auto& name = Field<game::String>(view, 0x48);
    if (!reloaded || !g_designLibOn || std::string_view(name.data(), name.size) != "ship_designer")
        return;
    if (Field<int>(view, sdl::kDesignerType) != 0)
        return; // the creature designer shares the window
    auto* root = Field<uint8_t*>(view, 0x78);
    auto* gui = root ? Field<uint8_t*>(root, 0xb10) : nullptr;
    auto* basic = DesignButtonType(gui);
    if (!basic) {
        Log(LogLevel::Warn, "ship_design_library", "the designer's button type wasn't found; no library button");
        return;
    }
    uint8_t* skin[kDesignRoles] = {};
    bool fromMod[kDesignRoles] = {};
    DesignLoadSkin(gui, skin, fromMod);
    auto& p = g_designPanel;
    const std::string selected = p.selected; // a reload keeps the selection, nothing else
    p = {};
    p.selected = selected;
    p.view = view;
    p.root = root;
    p.viewVtable = Field<uintptr_t>(view, 0);
    p.rootVtable = Field<uintptr_t>(root, 0);
    Point size{1272, 642};
    if (g_guiWindowGetSize)
        g_guiWindowGetSize(root, &size);
    const auto window = sdl::WindowRect(size.x, size.y);
    size = {window.w, window.h};

    // The backdrop first, so everything else draws over it. Where the mod put it bounds the panel.
    g_designBackground = {};
    auto panel = sdl::DefaultPanel(window);
    bool panelFromMod = false;
    if (skin[kDesignBack]) {
        auto* back = GuiCreateButton(skin[kDesignBack], root, size, {0, 0, 0, 0}, "sef_design_background", "",
                                     g_designBackground, view, root, -1, nullptr, 0, kGuiInertObserver);
        sdl::Rect placed{};
        if (back && fromMod[kDesignBack] && DesignPlacedRect(back, placed) &&
            sdl::Plausible(placed, window, sdl::kMinPanelWidth, 100)) {
            panel = placed;
            panelFromMod = true;
        }
        if (back)
            GuiButtonShow(back, false);
        else
            g_designBackground = {}; // the panel works without it
    }
    p.geometry = sdl::MakeGeometry(sdl::DefaultToggle(window), panel);

    static const char* const names[sdl::kControls] = {
        "sef_design_library", "sef_design_save",   "sef_design_load",  "sef_design_prev",   "sef_design_page",
        "sef_design_next",    "sef_design_delete", "sef_design_close", "sef_design_status", "sef_design_row00",
        "sef_design_row01",   "sef_design_row02",  "sef_design_row03", "sef_design_row04",  "sef_design_row05",
        "sef_design_row06",   "sef_design_row07",  "sef_design_row08", "sef_design_row09",  "sef_design_row10",
        "sef_design_row11",   "sef_design_row12",  "sef_design_row13", "sef_design_row14",  "sef_design_row15"};
    static const char* const labels[sdl::kRow0] = {
        "Design Library", "Save current", "Load selected", "<", "", ">", "Delete", "Close", ""};
    static_assert(sdl::kRow0 == 9 && sdl::kMaxRows == 16, "names and labels follow Control");
    auto roleOf = [](int control) {
        switch (control) {
        case sdl::kToggle:
            return kDesignToggle;
        case sdl::kPrev:
        case sdl::kNext:
            return kDesignPager;
        case sdl::kPage:
        case sdl::kStatus:
            return kDesignLabel;
        default:
            return control >= sdl::kRow0 ? kDesignRow : kDesignAction;
        }
    };
    bool toggleFromMod = false;
    for (int i = 0; i < sdl::kControls; ++i) {
        auto* type = skin[roleOf(i)] ? skin[roleOf(i)] : basic;
        // The mod's toggle stays where its type says; read back where that is.
        const bool own = i == sdl::kToggle && fromMod[kDesignToggle];
        const auto rect = own ? sdl::Rect{0, 0, 0, 0} : sdl::Layout(i, p.geometry, p.geometry.rows);
        const GuiLendFont font(type, skin[kDesignAction] ? skin[kDesignAction] : basic); // rows, labels
        auto* button = GuiCreateButton(type, root, size, {rect.x, rect.y, rect.w, rect.h}, names[i],
                                       i < sdl::kRow0 ? labels[i] : "", g_designControls[i], view, root, i, nullptr, 0,
                                       kDesignObserver);
        if (!button) {
            Log(LogLevel::Warn, "ship_design_library", "could not create the library buttons");
            return;
        }
        if (own) {
            sdl::Rect placed{};
            if (DesignPlacedRect(button, placed) && sdl::Plausible(placed, window, 20, 10)) {
                p.geometry.toggle = placed;
                toggleFromMod = true;
            } else {
                DesignPlace(button, p.geometry.toggle);
            }
        }
        if (i != sdl::kToggle)
            GuiButtonShow(button, false);
    }
    p.layoutRows = -1;
    DesignFitRows(p.geometry.rows);
    p.rowIndent = fromMod[kDesignRow];
    p.built = true;
    const auto& g = p.geometry;
    Log(LogLevel::Info, "ship_design_library",
        "in the %dx%d designer: button at %d,%d (%s), panel up to %dx%d at %d,%d (%s), %d rows, %zu designs", size.x,
        size.y, g.toggle.x, g.toggle.y, toggleFromMod ? "content mod" : "default", g.panel.w, g.panel.h, g.panel.x,
        g.panel.y, panelFromMod ? "content mod" : "default", g.rows, g_designLibrary.size());
}
void AddShipDesignControlsCpp(uint8_t* view, bool reloaded) {
    try {
        AddShipDesignControlsImpl(view, reloaded);
    } catch (...) {
        DesignOff("error adding the library button");
    }
}
void AddShipDesignControls(uint8_t* view, bool reloaded) {
    __try {
        AddShipDesignControlsCpp(view, reloaded);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        DesignOff("fault adding the library button");
    }
}

void ShipDesignReloadCb(uint8_t* view, bool reloaded, void*) {
    AddShipDesignControls(view, reloaded);
}

void ShipDesignFrameCb(uint8_t*, void*) {
    ShipDesignLibraryFrame();
}

// Uses the shared GUI button/dialog helpers (guihelpers_runtime.inl) and the script storage's global store.
void InstallShipDesignLibrary(HMODULE self, const locate::Image& image) {
    if (!IniOnLogged(self, "interface", "ship_design_library", true, "ship_design_library"))
        return;
    if (!g_storeOn || !EnsureGuiReloadHub(image) || !FrameHubReady() || !g_str.buildString || !g_str.gameFree) {
        Log(LogLevel::Warn, "ship_design_library", "needs [script_storage] enabled=1 and the GUI hooks; off");
        return;
    }
    std::string error;
    if (!sdl::Locate(image, g_designLib, error)) {
        Log(LogLevel::Warn, "ship_design_library", "%s; off", error.c_str());
        return;
    }
    if (!EnsureGuiWidgets(image, error) || !EnsureGuiTextDialog(image, error) || !EnsureGameSelection(image, error)) {
        Log(LogLevel::Warn, "ship_design_library", "%s; off", error.c_str());
        return;
    }
    {
        std::lock_guard<std::mutex> storeLock(g_storeLock);
        const auto* payload = StoreFor(pdxstore::Which::Global).Get(sdl::kStoreKey);
        if (payload && !sdl::Deserialize(*payload, g_designLibrary)) {
            Log(LogLevel::Error, "ship_design_library",
                "the stored design library is invalid; off, and the stored data is kept");
            return;
        }
    }
    g_designLibOn = true;
    g_hubs.SubscribeGuiReload("ship_design_library", &ShipDesignReloadCb, nullptr, 15);
    g_hubs.SubscribeFrame("ship_design_library", &ShipDesignFrameCb);
    Log(LogLevel::Info, "ship_design_library",
        "installed the ship designer's Design library button (%zu saved designs)", g_designLibrary.size());
}
