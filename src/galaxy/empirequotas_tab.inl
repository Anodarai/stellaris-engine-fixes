// [empire_quotas] setup_tab: the galaxy setup screens' third tab, "Empire Quotas".
//
// CGameSetupGalaxyView (single player, window gamesetup_setupview) and CMPGameSetupView (the multiplayer
// lobby, mp_game_setup) have two tab buttons over settings_container, whose
// list the game fills for the chosen tab. This adds a third button, a clone of the second one, and a
// panel over the container's place: with our tab open the container is hidden and the panel shows the
// screens of empirequotas::Editor (empirequotas_editor.h). Its controls are clones of the button
// types the ship design library uses (DesignLoadSkin), kept in a pool per role and laid out again
// after each click. The two game tabs and the Reset button lead back to the game's settings.
//
// Every change is applied to the next galaxy at once (eqrt::g_liveRules; in a lobby the host sends it to
// the players, empirequotas_mp.inl) and written to stellaris-engine-fixes.ini, whose other lines stay as
// they are. The other players of a lobby see the host's quotas and can't change them.
//
// Everything runs on the main thread: clicks, CGuiView::Reload and the view's Update, which is hooked
// because showing a window shows all of its children again. Included by dllmain.cpp after
// shipdesignlibrary_runtime.inl.

namespace eqtab {

namespace eq = empirequotas;

constexpr int kMaxRows = 80, kMaxActions = 12, kMaxLabels = 12;
constexpr int kInset = 14;
constexpr size_t kShownByte = 9;     // CGuiObject::_bIsShown
constexpr size_t kWindowObject = 0x38; // CContainerWindow's CGuiObject
constexpr size_t kSetFrameSlot = 0xb0, kGetPositionSlot = 0x98;
constexpr size_t kGetScaleSlot = guislots::kSetScale + 8;
enum { kInertAction = -1, kTabAction = -2, kLeaveAction = -3 }; // else a pool's index

struct Control {
    GuiControl gui;
    eq::CellRole role = eq::CellRole::Label;
    int cell = -1; // of the tab's cells; -1: not used by this screen
    std::string text;
    eq::EditorRect rect;
};

constexpr int kMaxControls = kMaxRows + kMaxActions + kMaxLabels;

// One screen's tab. The game has one single-player screen and two lobbies (multiplayer and cooperative
// are two views of one window), and makes new ones each time it comes back to the main menu.
struct Tab {
    bool lobby = false;
    unsigned loaded = 0; // when, counted in loads; the longest unused slot is taken for a new screen
    bool built = false, active = false;
    bool close = false; // go back to the game's settings at the next Update, which only a live screen gets
    uint8_t* view = nullptr;
    uint8_t* root = nullptr;
    uint8_t* container = nullptr; // settings_container
    uint8_t* general = nullptr;
    uint8_t* advanced = nullptr;
    uint8_t* last = nullptr; // the one of the two the container shows
    eq::EditorRect panel;
    std::vector<eq::Cell> cells;
    GuiControl tabButton{}, backdrop{}, leave[3]{}; // the game's buttons that leave our tab
    Control controls[kMaxControls];
    char names[kMaxControls][12] = {}; // the buttons' names
    int controlCount = 0;
    int shownVersion = -1; // of the host's quotas, on a player's machine
};

using UpdateFn = void(__fastcall*)(uint8_t* view);

HMODULE g_self = nullptr;
bool g_on = false;
UpdateFn g_nextUpdate = nullptr, g_nextLobbyUpdate = nullptr;
Tab g_tabs[6];
unsigned g_loads = 0;
bool g_lobbyOn = false; // the lobbies' Update is hooked
eq::LobbyLocations g_lobby;
eq::Editor g_editor; // the player's own quotas; both screens show them, one at a time
eq::Editor g_guest;  // the host's, in a lobby of another player's
eq::Catalog g_catalog;

// --- What can be chosen ---------------------------------------------------------------------

using Check1 = bool(__fastcall*)(const uint8_t* object);
using Check2 = bool(__fastcall*)(const uint8_t* object, const uint8_t* country);

// The game's own check; an object whose check faults is left in the list.
bool AllowedRaw(int part, const uint8_t* object) {
    __try {
        const empirequotas::TabLocations& l = g_eqTabLoc;
        switch (part) {
        case eq::kEthics:
            return reinterpret_cast<Check2>(l.ethicPlayable)(object, nullptr);
        case eq::kAuthority:
            return !object[l.hidden] && reinterpret_cast<Check1>(l.authorityPlayable)(object);
        case eq::kSpeciesClass:
            return reinterpret_cast<Check2>(l.classRandomized)(object, nullptr);
        default:
            return ((object[l.civicIsOrigin] & 1) != 0) == (part == eq::kOrigin) && !object[l.hidden] &&
                   reinterpret_cast<Check1>(l.civicPlayable)(object);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

// Whether a list of country types (0x70 bytes per entry: a CPdxArray<CCountryType*> at +0x50) has "default".
bool ListsDefaultRaw(const uint8_t* entry) {
    auto types = *reinterpret_cast<const uint8_t* const* const*>(entry + 0x58);
    const int n = *reinterpret_cast<const int*>(entry + 0x64);
    for (int i = 0; types && i < n && i < 256; ++i) {
        auto key = reinterpret_cast<const game::String*>(types[i] + 0x10);
        if (key->size == 7 && memcmp(key->data(), "default", 7) == 0)
            return true;
    }
    return false;
}

// Whether a civic's or authority's `potential` keeps it from ordinary empires (fallen empires', enclaves'):
// its country type component, at +0x10, has the excluded entries at +8 and the required ones at +0x20.
bool OtherCountriesOnlyRaw(const uint8_t* object, uint32_t potential) {
    __try {
        auto restrictions = *reinterpret_cast<const uint8_t* const*>(object + potential);
        if (!restrictions)
            return false;
        for (size_t list : {size_t(0x18), size_t(0x30)}) {
            const bool required = list == 0x30;
            auto entries = *reinterpret_cast<const uint8_t* const*>(restrictions + list + 8);
            const int n = *reinterpret_cast<const int*>(restrictions + list + 0x14);
            for (int i = 0; entries && i < n && i < 64; ++i)
                if (ListsDefaultRaw(entries + i * size_t(0x70)) != required)
                    return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// PdxLocalize's text for a key, copied out; the key again when it has none.
size_t LocalizeRaw(const char* key, size_t size, char* buf, size_t cap) {
    __try {
        FaLocView view{key, static_cast<uint32_t>(size), 0, {}};
        game::String out{};
        out.cap = 0xF;
        reinterpret_cast<FaLocalizeFn>(g_eqTabLoc.localize)(&out, &view);
        const size_t n = out.size < cap ? out.size : cap;
        memcpy(buf, out.data(), n);
        reinterpret_cast<FaDestroyStringFn>(g_eqTabLoc.destroyString)(&out);
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

std::string Localize(const std::string& key) {
    char buf[256];
    std::string text = natsort::StripMarkup(std::string_view(buf, LocalizeRaw(key.c_str(), key.size(), buf, sizeof(buf))));
    return text.empty() ? key : text;
}

void BuildCatalog() {
    g_catalog = {};
    int others = 0;
    std::vector<const uint8_t*> objects(20000);
    for (int part = 0; part < eq::kParts; ++part) {
        const int n = eqrt::ReadDatabaseRaw(eqrt::DatabaseOf(part), objects.data(), static_cast<int>(objects.size()));
        for (int i = 0; i < n; ++i) {
            const uint8_t* object = objects[i];
            if (!object || !eqrt::IsValid(object) || !AllowedRaw(part, object))
                continue;
            const uint32_t potential = part == eq::kAuthority ? g_eqTabLoc.authorityPotential
                                       : part == eq::kCivics || part == eq::kOrigin ? g_eqTabLoc.civicPotential
                                                                                    : 0;
            if (potential && OtherCountriesOnlyRaw(object, potential)) {
                ++others;
                continue;
            }
            std::string key = eqrt::Key(object);
            if (!key.empty())
                g_catalog.parts[part].push_back({key, Localize(key)});
        }
    }
    eq::FinishCatalog(g_catalog);
    Log(LogLevel::Info, "empire_quotas",
        "setup tab: %zu ethics, %zu authorities, %zu civics, %zu origins, %zu species classes to choose from (%d for "
        "other country types left out)",
        g_catalog.parts[eq::kEthics].size(), g_catalog.parts[eq::kAuthority].size(), g_catalog.parts[eq::kCivics].size(),
        g_catalog.parts[eq::kOrigin].size(), g_catalog.parts[eq::kSpeciesClass].size(), others);
}

// --- Saving ---------------------------------------------------------------------------------

bool WriteAll(const std::wstring& path, const std::string& text) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD wrote = 0;
    const bool ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &wrote, nullptr) &&
                    wrote == text.size() && FlushFileBuffers(file);
    return CloseHandle(file) && ok;
}

// Rewrites [empire_quotas] in the ini through a temporary file, so a failure leaves the old one.
bool SaveSettings(const eq::IniSettings& settings) {
    const std::wstring path = IniPathW(g_self);
    if (path.empty())
        return false;
    std::string text;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER size{};
        DWORD got = 0;
        bool ok = GetFileSizeEx(file, &size) && size.QuadPart <= 16 * 1024 * 1024;
        if (ok) {
            text.resize(static_cast<size_t>(size.QuadPart));
            ok = ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &got, nullptr) && got == text.size();
        }
        CloseHandle(file);
        if (!ok)
            return false;
    } else if (GetLastError() != ERROR_FILE_NOT_FOUND) {
        return false;
    }
    const std::wstring temp = path + L".new";
    if (!WriteAll(temp, eq::RewriteIni(ini::FromUtf16(text), settings)) ||
        !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

// The editor's settings become the next galaxy's rules and the ini's.
void ApplySettings(bool lobby) {
    const eq::IniSettings settings = g_editor.Settings();
    std::vector<eq::Rule> rules;
    if (settings.enabled)
        ParseEmpireQuotas(settings.rules, rules);
    Log(LogLevel::Info, "empire_quotas", "setup tab: quotas %s, %zu in all, %zu apply to the next galaxy",
        settings.enabled ? "on" : "off", settings.rules.size(), rules.size());
    eqrt::g_liveRules = {std::move(rules), settings.includePlayer};
    g_eqSettings = settings;
    if (lobby && eqmp::IsHost())
        eqmp::Send(settings, "changed in the lobby");
    if (!SaveSettings(settings)) {
        Log(LogLevel::Error, "empire_quotas", "could not write stellaris-engine-fixes.ini (error %lu)", GetLastError());
        g_editor.SetNotice("Could not save to stellaris-engine-fixes.ini: kept until you close the game.");
    }
}

// --- Drawing --------------------------------------------------------------------------------

void SetFrame(uint8_t* button, int frame) {
    if (button)
        uinavigation::Method<void (*)(uint8_t*, int)>(button, kSetFrameSlot)(button, frame);
}

void SetShown(uint8_t* object, bool shown) {
    if (object && (uinavigation::Field<uint8_t>(object, kShownByte) != 0) != shown)
        GuiButtonShow(object, shown); // Show and Hide are CGuiObject's: a window has them too
}

// The game's colour codes as they are in memory: \x11 and a letter, ended by \x11!.
std::string Coloured(const eq::Cell& cell) {
    const char* code = cell.colour == eq::CellColour::Good   ? "\x11G"
                       : cell.colour == eq::CellColour::Warn ? "\x11Y"
                       : cell.colour == eq::CellColour::Bad  ? "\x11R"
                                                             : nullptr;
    return code ? code + cell.text + "\x11!" : cell.text;
}

// Hides or shows what our tab needs; the game shows every child again with the screen.
void ApplyShown(const Tab& t) {
    SetShown(t.container + kWindowObject, !t.active);
    SetShown(t.backdrop.button, t.active);
    for (int i = 0; i < t.controlCount; ++i)
        SetShown(t.controls[i].gui.button, t.active && t.controls[i].cell >= 0);
}

// Whose quotas the tab shows now, and that editor with them loaded.
bool IsGuest(const Tab& t) { return t.lobby && !eqmp::IsHost(); }
eq::Editor& EditorOf(Tab& t) {
    if (!IsGuest(t)) {
        t.shownVersion = -1;
        g_editor.SetPlace(t.lobby ? eq::Place::Host : eq::Place::Single);
        return g_editor;
    }
    if (t.shownVersion != eqmp::g_version) {
        t.shownVersion = eqmp::g_version;
        g_guest.SetPlace(eq::Place::Guest);
        g_guest.Load(eqmp::g_received);
        if (!eqmp::g_any)
            g_guest.SetNotice("The host sets the quotas. They have not arrived yet.");
    }
    return g_guest;
}

// Hands the current screen's cells to the buttons of their roles.
void Refresh(Tab& t) {
    t.cells = EditorOf(t).Render(t.panel.w - 2 * kInset, t.panel.h - 2 * kInset, g_catalog);
    for (int i = 0; i < t.controlCount; ++i)
        t.controls[i].cell = -1;
    int next[3] = {};
    for (size_t c = 0; c < t.cells.size(); ++c) {
        const eq::Cell& cell = t.cells[c];
        int& i = next[static_cast<int>(cell.role)];
        while (i < t.controlCount && t.controls[i].role != cell.role)
            ++i;
        if (i >= t.controlCount) {
            Log(LogLevel::Warn, "empire_quotas", "setup tab: more controls than expected; '%s' left out", cell.text.c_str());
            continue;
        }
        Control& control = t.controls[i++];
        control.cell = static_cast<int>(c);
        const eq::EditorRect r = {t.panel.x + kInset + cell.rect.x, t.panel.y + kInset + cell.rect.y, cell.rect.w,
                                  cell.rect.h};
        if (r.x != control.rect.x || r.y != control.rect.y || r.w != control.rect.w || r.h != control.rect.h) {
            GuiButtonPlace(control.gui.button, {r.x, r.y, r.w, r.h});
            control.rect = r;
        }
        std::string text = Coloured(cell);
        if (text != control.text) {
            GuiButtonText(control.gui.button, text);
            control.text = std::move(text);
        }
    }
    ApplyShown(t);
}

// Back to the game's own settings.
void Close(Tab& t) {
    t.active = false;
    SetFrame(t.tabButton.button, 1);
    SetFrame(t.last, 2); // the game does so for its tabs, not for its reset button
    ApplyShown(t);
}

// --- Clicks ---------------------------------------------------------------------------------

void ClickImpl(GuiControl* control) {
    Tab* found = nullptr;
    for (Tab& t : g_tabs)
        if (t.built && control->root == t.root && control->view == t.view)
            found = &t;
    if (!g_on || !found)
        return;
    Tab& t = *found;
    if (control->action == kLeaveAction) {
        if (control->button == t.general || control->button == t.advanced)
            t.last = control->button;
        if (t.active)
            Close(t);
        return;
    }
    if (control->action == kTabAction) {
        if (t.active)
            return;
        BuildCatalog();
        for (Tab& other : g_tabs) // the editor's current page belongs to one screen
            if (&other != &t && other.active)
                other.close = true;
        t.close = false;
        g_editor.Home();
        t.active = true;
        SetFrame(t.general, 1);
        SetFrame(t.advanced, 1);
        SetFrame(t.tabButton.button, 2);
        Refresh(t);
        return;
    }
    if (!t.active || control->action < 0 || control->action >= t.controlCount)
        return;
    const int c = t.controls[control->action].cell;
    if (c < 0 || c >= static_cast<int>(t.cells.size()) || t.cells[c].action == eq::Do::Nothing)
        return;
    EditorOf(t).Click(t.cells[c].action, t.cells[c].arg, g_catalog);
    if (g_editor.Changed())
        ApplySettings(t.lobby);
    Refresh(t);
}

// The tab stops working for this run; the rules stay as they were last applied.
void Off(const char* why) {
    if (!g_on)
        return;
    g_on = false; // UpdateRaw brings the game's settings back
    Log(LogLevel::Error, "empire_quotas", "setup tab: %s; off until the game restarts", why);
}

void ClickCpp(GuiControl* control) {
    try {
        ClickImpl(control);
    } catch (...) {
        Off("error on a click");
    }
}
void Click(GuiControl* control, const void*) {
    __try {
        ClickCpp(control);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Off("fault on a click");
    }
}
const GuiControl::Callback kObserver[] = {
    GuiControlIgnore, Click,            GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore};

// --- The screen -----------------------------------------------------------------------------

// The host sends its quotas again soon after the number of players changed, for those who came. (A chat
// command of theirs before they are in is no sign of it.)
int g_humans = -1;
ULONGLONG g_sendAt = 0;
void LobbyFrame(Tab& t) {
    if (!eqmp::IsHost()) {
        g_humans = -1;
        g_sendAt = 0;
    } else {
        const uint8_t* state = *g_lobby.gameState;
        const int humans = state ? *reinterpret_cast<const int*>(state + g_lobby.humanCount) : -1;
        if (humans != g_humans) {
            g_humans = humans;
            g_sendAt = humans > 1 ? GetTickCount64() + 2000 : 0;
        } else if (g_sendAt && GetTickCount64() >= g_sendAt) {
            g_sendAt = 0;
            eqmp::Send(g_eqSettings, "players changed");
        }
    }
    // The host's quotas arrived, or this machine became host or player, while the tab is open.
    if (t.active && t.shownVersion != (IsGuest(t) ? eqmp::g_version : -1))
        Refresh(t);
}
void LobbyFrameCpp(Tab& t) {
    try {
        LobbyFrame(t);
    } catch (...) {
        Off("error updating the lobby");
    }
}

void UpdateRaw(uint8_t* view) {
    __try {
        Tab* found = nullptr;
        for (Tab& t : g_tabs)
            if (t.built && view == t.view)
                found = &t;
        if (!found || uinavigation::Field<uint8_t*>(view, 0x78) != found->root ||
            !uinavigation::Field<uint8_t>(found->root, starbasetemplates::kWindowShown))
            return;
        Tab& t = *found;
        if (!g_on) {
            t.active = false;
            ApplyShown(t);
            return;
        }
        if (t.close && t.active)
            Close(t);
        t.close = false;
        if (t.lobby)
            LobbyFrameCpp(t);
        ApplyShown(t);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Off("fault updating the screen");
    }
}
void __fastcall UpdateHook(uint8_t* view) {
    g_nextUpdate(view);
    UpdateRaw(view);
}
void __fastcall LobbyUpdateHook(uint8_t* view) {
    g_nextLobbyUpdate(view);
    UpdateRaw(view);
}

void MoveTab(uint8_t* button, int x, float scale) {
    using namespace uinavigation;
    using namespace starbasetemplates;
    if (scale < 1) {
        const float now = Method<float (*)(uint8_t*)>(button, guislots::Slot(kGetScaleSlot))(button);
        Method<void (*)(uint8_t*, float)>(button, guislots::Slot(guislots::kSetScale))(button, now * scale);
    }
    Point base = Field<Point>(button, kButtonBasePosition);
    base.x += x - Field<Point>(button, kButtonPosition).x;
    Field<Point>(button, kButtonBasePosition) = base;
    Method<void (*)(uint8_t*, Point)>(button, guislots::Slot(kButtonMoveToSlot))(button, base);
}

// The lobby has its reset button where a third tab goes: it moves up, over the tab.
void MoveAbove(uint8_t* reset, uint8_t* tab, int x, int width, int height) {
    using namespace uinavigation;
    using namespace starbasetemplates;
    Point size{};
    if (!reset || !GuiButtonMeasureSize(reset, size, 1000))
        return;
    const Point at = Field<Point>(reset, kButtonPosition);
    const int top = Field<Point>(tab, kButtonPosition).y;
    if (!eq::Overlap({at.x, at.y, size.x, size.y}, {x, top, width, height}))
        return;
    Point base = Field<Point>(reset, kButtonBasePosition);
    base.y -= (std::min)(at.y, at.y + size.y - top); // up to the screen's edge
    Field<Point>(reset, kButtonBasePosition) = base;
    Method<void (*)(uint8_t*, Point)>(reset, guislots::Slot(kButtonMoveToSlot))(reset, base);
}

void AddTab(uint8_t* view) {
    using namespace uinavigation;
    using namespace starbasetemplates;
    const auto& name = Field<game::String>(view, 0x48);
    const std::string_view shownWindow(name.data(), name.size);
    const bool lobby = g_lobbyOn && shownWindow == eq::kLobbyViewWindow;
    if (!lobby && shownWindow != eq::kSetupViewWindow)
        return;
    Tab* found = &g_tabs[0];
    for (Tab& t : g_tabs)
        if (t.loaded < found->loaded)
            found = &t;
    for (Tab& t : g_tabs)
        if (t.view == view)
            found = &t;
    Tab& t = *found;
    t.lobby = lobby;
    t.loaded = ++g_loads;
    t.built = t.active = t.close = false;
    t.cells.clear();
    t.shownVersion = -1;
    const char* const windowName = lobby ? eq::kLobbyViewWindow : eq::kSetupViewWindow;
    t.view = view;
    t.root = Field<uint8_t*>(view, 0x78);
    if (!t.root)
        return;
    auto give = [&](const char* what) {
        Log(LogLevel::Warn, "empire_quotas", "setup tab: %s; no Empire Quotas tab in %s", what, windowName);
    };
    t.general = GuiWindowButton(t.root, "general_settings_tab");
    t.advanced = GuiWindowButton(t.root, "advanced_settings_tab");
    const auto containerName = Text("settings_container");
    t.container = reinterpret_cast<NamedLookup>(g_navigation.locations.window)(t.root, &containerName);
    if (!t.general || !t.advanced || !t.container)
        return give("the setup screen has other tabs than expected");
    t.last = t.general;
    auto* tabType = DesignStandardButton(Field<uint8_t*>(t.advanced, kButtonType));
    auto* gui = Field<uint8_t*>(t.root, 0xb10);
    uint8_t* skin[kDesignRoles] = {};
    bool fromMod[kDesignRoles] = {};
    DesignLoadSkin(gui, skin, fromMod, "empire_quotas");
    // The dark area behind the game's own settings, where a UI mod leaves it.
    if (auto* entry = gui ? GuiType(gui + 0x110, "category_entry") : nullptr)
        if (auto* dark = DesignStandardButton(GuiType(entry + 0x2d0, "bg")))
            skin[kDesignBack] = dark;
    if (!tabType || !skin[kDesignAction] || !skin[kDesignRow] || !skin[kDesignLabel] || !skin[kDesignBack])
        return give("a button type is missing");

    Point window{}, size{}, at{}, tabSize{};
    g_guiWindowGetSize(t.root, &window);
    g_guiWindowGetSize(t.container, &size);
    uint8_t* object = t.container + kWindowObject;
    Method<Point* (*)(uint8_t*, Point*)>(object, kGetPositionSlot)(object, &at);
    if (at.x < 0 || at.y < 0 || size.x < 400 || size.y < eq::Editor::kMinHeight + 2 * kInset || at.x + size.x > window.x + 40 ||
        at.y + size.y > window.y + 40 || !GuiButtonMeasureSize(t.advanced, tabSize, 1000)) {
        Log(LogLevel::Warn, "empire_quotas", "setup tab: %dx%d screen, settings %dx%d at %d,%d", window.x, window.y, size.x,
            size.y, at.x, at.y);
        return give("the setup screen's layout is not one it fits");
    }
    // UI Overhaul Dynamic's lobby has its reset button on the settings: ours end above it.
    uint8_t* reset = GuiWindowButton(t.root, "reset_button");
    if (Point resetSize{}; reset && GuiButtonMeasureSize(reset, resetSize, 1000)) {
        const Point p = Field<Point>(reset, kButtonPosition);
        if (p.y > at.y + size.y / 2 && eq::Overlap({p.x, p.y, resetSize.x, resetSize.y}, {at.x, at.y, size.x, size.y}))
            size.y = (std::max)(p.y - at.y - kInset, eq::Editor::kMinHeight + 2 * kInset);
    }
    t.panel = {at.x, at.y, size.x, size.y};
    const int generalX = Field<Point>(t.general, kButtonPosition).x, advancedX = Field<Point>(t.advanced, kButtonPosition).x;
    const eq::TabPlaces places = eq::PlaceTabs(generalX, advancedX, tabSize.x, at.x, at.x + size.x);

    // The backdrop first: everything else draws over it.
    const PanelRect panel{t.panel.x, t.panel.y, t.panel.w, t.panel.h};
    bool ok = GuiCreateButton(skin[kDesignBack], t.root, window, panel, "sef_eq_back", "", t.backdrop, view, t.root,
                              kInertAction) != nullptr;
    uint8_t* tab = GuiCreateButton(tabType, t.root, window, {0, 0, 0, 0}, "sef_eq_tab", "Empire Quotas", t.tabButton, view,
                                   t.root, kTabAction, t.advanced, 0, kObserver);
    ok = ok && tab;
    const int rows = (std::min)(kMaxRows, (std::max)(8, 2 * (t.panel.h / 34)));
    t.controlCount = 0;
    auto pool = [&](eq::CellRole role, int count, uint8_t* type) {
        const GuiLendFont font(type, skin[kDesignAction]);
        for (int i = 0; ok && i < count; ++i) {
            const int index = t.controlCount;
            Control& c = t.controls[index];
            c = {};
            c.role = role;
            snprintf(t.names[index], sizeof(t.names[index]), "sef_eq_%d", index);
            ok = GuiCreateButton(type, t.root, window, {at.x, at.y, 100, 30}, t.names[index], "", c.gui, view, t.root, index,
                                 nullptr, 0, kObserver) != nullptr;
            t.controlCount += ok;
        }
    };
    pool(eq::CellRole::Action, kMaxActions, skin[kDesignAction]);
    pool(eq::CellRole::Row, rows, skin[kDesignRow]);
    pool(eq::CellRole::Label, kMaxLabels, skin[kDesignLabel]);
    for (int i = 0; i < t.controlCount; ++i)
        GuiButtonShow(t.controls[i].gui.button, false);
    GuiButtonShow(t.backdrop.button, false);
    if (!ok) {
        GuiButtonShow(tab, false);
        return give("could not create its buttons");
    }

    uint8_t* tabs[3] = {t.general, t.advanced, tab};
    for (int i = 0; i < 3; ++i)
        if (i == 2 || places.moved)
            MoveTab(tabs[i], places.x[i], places.scale);
    SetFrame(tab, 1);
    MoveAbove(reset, tab, places.x[2], static_cast<int>(static_cast<float>(tabSize.x) * places.scale), tabSize.y);
    int leaving = 0;
    for (uint8_t* button : {t.general, t.advanced, reset}) {
        GuiControl& c = t.leave[leaving++];
        c = {kObserver, view, t.root, button, kLeaveAction};
        if (button)
            Method<void (*)(uint8_t*, GuiControl*)>(button + 0xd8, 8)(button + 0xd8, &c);
    }
    t.built = true;
    Log(LogLevel::Info, "empire_quotas",
        "setup tab: in %s (%dx%d) at x=%d (tabs %d wide%s), panel %dx%d at %d,%d, %d controls", windowName, window.x, window.y,
        places.x[2], tabSize.x, places.moved ? ", all three moved" : "", size.x, size.y, at.x, at.y, t.controlCount);
}
void AddTabCpp(uint8_t* view) {
    try {
        AddTab(view);
    } catch (...) {
        Off("error adding it");
    }
}
void ReloadCb(uint8_t* view, bool reloaded, void*) {
    if (!g_on || !reloaded)
        return;
    __try {
        AddTabCpp(view);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        for (Tab& t : g_tabs)
            if (t.view == view)
                t.built = false;
        Off("fault adding it");
    }
}

} // namespace eqtab

void InstallEmpireQuotasTab(HMODULE self, const locate::Image& img) {
    if (!g_eqTab)
        return;
    std::string error;
    if (!EnsureGuiReloadHub(img, &error) || !EnsureGuiWidgets(img, error)) {
        Log(LogLevel::Warn, "empire_quotas", "no setup screen tab: %s", error.c_str());
        return;
    }
    if (!g_guiWindowGetSize) {
        Log(LogLevel::Warn, "empire_quotas", "no setup screen tab: CContainerWindow::GetSize not found");
        return;
    }
    if (!RegisterVtableHook("empire_quotas", g_eqTabLoc.updateSlot, g_eqTabLoc.update,
                            reinterpret_cast<void*>(&eqtab::UpdateHook),
                            reinterpret_cast<void**>(&eqtab::g_nextUpdate))) {
        Log(LogLevel::Warn, "empire_quotas", "no setup screen tab: could not hook the screen's Update");
        return;
    }
    if (eqmp::g_on) {
        eqtab::g_lobbyOn =
            empirequotas::LocateLobby(img, eqtab::g_lobby, error) &&
            RegisterVtableHook("empire_quotas", eqtab::g_lobby.updateSlot, eqtab::g_lobby.update,
                               reinterpret_cast<void*>(&eqtab::LobbyUpdateHook),
                               reinterpret_cast<void**>(&eqtab::g_nextLobbyUpdate));
        if (!eqtab::g_lobbyOn)
            Log(LogLevel::Warn, "empire_quotas", "no tab in the multiplayer lobby: %s",
                error.empty() ? "could not hook its Update" : error.c_str());
    }
    eqtab::g_self = self;
    eqtab::g_editor.Load(g_eqSettings);
    eqtab::g_on = true;
    g_hubs.SubscribeGuiReload("empire_quotas", &eqtab::ReloadCb);
    Log(LogLevel::Info, "empire_quotas", "setup tab: ready (%zu quotas, %s)", g_eqSettings.rules.size(),
        g_eqSettings.enabled ? "on" : "off");
}
