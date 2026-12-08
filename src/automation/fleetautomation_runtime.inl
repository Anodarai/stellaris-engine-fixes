// [fleet_automation]: new toggles in the game's fleet automation settings (re/fleet_automation.md).
// Included by dllmain.cpp inside its anonymous namespace. The toggles are the game's own
// (AddAutomationToggle with a type the game ignores); their keys reach the automation order as
// the game's checked keys do, so saves, multiplayer commands and group defaults carry them, and
// the hooks below read them back while the order looks for its next task:
//   science ships   anomaly systems inside our borders first, easier anomalies first
//                   (ListSurveyTargetsSortedByPriority's list reordered), dangerous dig sites
//                   skipped (FindDigSite's call of IsValidAutomationTarget)
//   military fleets the automate button and its settings, with the game's special projects toggle,
//                   one toggle per category of hostiles to clear in our systems and one to reclaim
//                   occupied systems (BuildAutomateOrder's result: the game's attack order on a
//                   fleet, or an orbit of the system's star), avoiding enemies on the way
//   army fleets     the automate button and two toggles: our occupied planets back, enemy planets
//                   invaded, when the game's own invasion check says the armies win (the land
//                   order), in systems without enemy fleets or an enemy's starbase
// The order looks for a task on the threads that update fleets: the hooks keep their state in
// thread_local variables and read the game only.

namespace fa = fleetautomation;

fa::Locations g_fa;
bool g_faScience = false;  // the science ships' toggles
bool g_faMilitary = false; // the military fleets' automation
bool g_faArmy = false;     // the army fleets' automation
bool g_faSplit = false;    // army fleets split between planets (after-tick passes, FaAfterTurnTick)
int g_faPowerPercent = 150;
std::set<std::string> g_faDangerous; // dig-site type keys the skip toggle avoids
std::string g_faTooltipKeys[std::size(fa::kToggles)]; // "<key>_desc"

using FaPopulateFn = void(__fastcall*)(uint8_t* entry, void* gui, uint8_t* fleet);
using FaAddToggleFn = uint8_t*(__fastcall*)(uint8_t* entry, void* gui, int type, const game::String* key, bool on,
                                           const game::String* tooltip);
using FaAddSpecialFn = void(__fastcall*)(uint8_t* entry, void* gui);
struct FaLocView { // PdxLocalize's key: text, length, and a flag the game leaves 0
    const char* text;
    uint32_t size;
    uint8_t flag;
    uint8_t pad[3];
};
using FaLocalizeFn = game::String*(__fastcall*)(game::String* out, const FaLocView* key);
using FaChangeTextFn = void(__fastcall*)(void* box, const game::String* text);
using FaDestroyStringFn = void(__fastcall*)(game::String* text);
using FaCommitFn = uint64_t(__fastcall*)(uint8_t* entry, uint8_t* config, uint64_t flag);
using FaIsPotentialFn = bool(__fastcall*)(void* button);
using FaBuildOrderFn = uint8_t*(__fastcall*)(uint8_t* order, uint8_t* fleet);
using FaSurveyFn = int(__fastcall*)(uint8_t* order, uint8_t* country, uint8_t* fleet, uint8_t* surveying,
                                    uint8_t* pairs);
using FaSiteValidFn = bool(__fastcall*)(uint8_t* site, uint8_t* fleet);
using FaDistanceFn = int64_t*(__fastcall*)(int64_t* out, uint8_t* country, uint8_t* fleet, uint8_t* system);
using FaStarFn = uint8_t*(__fastcall*)(uint8_t* system);
using FaNewFn = void*(__fastcall*)(size_t size);
using FaOrbitFn = uint8_t*(__fastcall*)(void* memory, uint8_t* planet);
using FaObjectFn = bool(__fastcall*)(uint8_t* object); // a vtable's IsValid
using FaHasAnomalyFn = bool(__fastcall*)(uint8_t* carrier, uint8_t* country);
using FaPowerFn = int64_t*(__fastcall*)(uint8_t* fleet, int64_t* out, int mode);
using FaHostileFn = bool(__fastcall*)(uint8_t* country, uint8_t* other);
using FaRefOutFn = const uint32_t*(__fastcall*)(uint8_t* object, uint32_t* out);
using FaPossibleFn = bool(__fastcall*)(uint8_t* order, uint8_t* fleet, bool flag);
using FaDeleteFn = void*(__fastcall*)(uint8_t* object, unsigned flags);
using FaArmyPowerFn = int64_t*(__fastcall*)(uint8_t* fleet, int64_t* out, int mode, bool flag);
using FaStrengthFn = int64_t*(__fastcall*)(uint8_t* colony, int64_t* out, uint8_t* attacker);

FaPopulateFn g_faPopulate = nullptr;
FaCommitFn g_faCommit = nullptr;
FaIsPotentialFn g_faIsPotential = nullptr;
FaBuildOrderFn g_faBuildAutomate = nullptr;
FaBuildOrderFn g_faBuildScience = nullptr;
FaSurveyFn g_faSurvey = nullptr;
FaSiteValidFn g_faSiteValid = nullptr;

constexpr size_t kFaOrderValidSlot = 0x38; // CFleetOrder's vtable: IsValid (kScienceCall: call [rax+0x38])
constexpr int kFaToggleType = 0x40;        // our toggles' types; BuildAutomationConfigFromMenu ignores them

thread_local fa::Options t_faOptions; // the order BuildScienceOrder works for

template <typename T> T FaRead(const uint8_t* p, size_t offset) { return *reinterpret_cast<const T*>(p + offset); }

uint8_t* FaResolve(uint8_t** db, uint32_t id, size_t idOffset) { return game::ResolveRef(db ? *db : nullptr, id, idOffset); }

bool FaVirtual(uint8_t* object, size_t slot) {
    auto vtbl = *reinterpret_cast<uintptr_t**>(object);
    return reinterpret_cast<FaObjectFn>(vtbl[slot / 8])(object);
}

// The options in a CPdxArray<CString> of checked keys.
fa::Options FaKeyOptions(const uint8_t* keys) {
    fa::Options options;
    const auto* text = FaRead<const game::String*>(keys, game::kArrayDataOffset);
    const int count = FaRead<int32_t>(keys, game::kArrayCountOffset);
    for (int i = 0; text && i < count && i < 256; ++i) {
        if (text[i].size < 64)
            options.Set(std::string_view(text[i].data(), text[i].size));
    }
    return options;
}

// An order's options; none on a fault.
fa::Options FaOrderOptions(const uint8_t* order) {
    __try {
        return FaKeyOptions(order + g_fa.orderKeys);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return fa::Options();
    }
}

// ---- The settings menu ----

// Whether `key` has a localisation: PdxLocalize gives the key back when it has none.
bool FaLocalized(std::string_view key) {
    FaLocView view{key.data(), static_cast<uint32_t>(key.size()), 0, {}};
    game::String out{};
    out.cap = 0xF;
    reinterpret_cast<FaLocalizeFn>(g_fa.localize)(&out, &view);
    const bool same = out.size == key.size() && memcmp(out.data(), key.data(), key.size()) == 0;
    reinterpret_cast<FaDestroyStringFn>(g_fa.destroyString)(&out);
    return !same;
}

// The English label on a toggle whose key has no localisation (the optional
// sef_fleet_automation_text mod has them all).
void FaFixLabel(uint8_t* item, size_t index) {
    const fa::Toggle& t = fa::kToggles[index];
    if (item && !FaLocalized(t.key)) {
        const game::String label = game::Borrow(t.label);
        reinterpret_cast<FaChangeTextFn>(g_fa.changeText)(FaRead<void*>(item, g_fa.toggleLabel), &label);
    }
}

// The tooltip's text: "<key>_desc" when localised, else the English one.
std::string_view FaTooltip(size_t index) {
    const std::string& key = g_faTooltipKeys[index];
    return FaLocalized(key) ? std::string_view(key) : std::string_view(fa::kToggles[index].tooltip);
}

// Adds toggle `index` of fa::kToggles to the settings' list, unchecked; ApplyDefaultKeysToMenu
// then checks it when the fleet's order or its group's default has its key.
void FaAddToggle(uint8_t* entry, void* gui, size_t index) {
    const game::String key = game::Borrow(fa::kToggles[index].key);
    const game::String tooltip = game::Borrow(FaTooltip(index));
    FaFixLabel(reinterpret_cast<FaAddToggleFn>(g_fa.addToggle)(entry, gui, kFaToggleType + static_cast<int>(index),
                                                               &key, false, &tooltip),
               index);
}

// ---- The options panel ----
// With the UI mod's two GUI types (fa::kPanelType, fa::kCogType), the detail toggles of
// fa::MenuToggles go into a window beside the settings, which a cog in the settings opens and
// closes. Each is built as AddAutomationToggle builds one, but added to the panel's list; the
// settings' item array lists it too, so the game reads, checks and resets it as its own.
// Without the types, or after a fault, they go into the settings' list as before.

fa::PanelLocations g_faPanel;
bool g_faPanelOn = false;   // located, and no fault since
bool g_faPanelOpen = false; // the player's choice, kept for the next menus
int g_faPanelLogged = -1;   // what the log last said: 0 no UI mod, 1 the panel

struct FaObserver;
using FaObserverFn = void (*)(FaObserver*, const void*);
enum class FaButton { Cog, Close, ApplyAll };
struct FaObserver { // a button's observer: the game calls slot 1 on a click
    const FaObserverFn* vtable;
    uint8_t* panel;
    uint8_t* entry; // the CFleetViewEntry whose settings window holds the panel
    FaButton button;
};
struct FaPanelState {
    uint8_t* panel = nullptr; // our windows, children of the settings window
    uint8_t* cog = nullptr;
    uint8_t* list = nullptr;  // the panel's CSmoothListbox
};
std::unordered_map<uint8_t*, FaPanelState> g_faPanels; // by settings window

using FaCreateWindowFn = uint8_t*(__fastcall*)(uint8_t* parent, const game::String* type, const game::String* name);
using FaFindFn = uint8_t*(__fastcall*)(uint8_t* window, const game::String* name);
using FaStayHiddenFn = void(__fastcall*)(uint8_t* window, bool hide);
using FaItemCtorFn = uint8_t*(__fastcall*)(void* memory, void* gui, int type, const game::String* key, bool on,
                                          const game::String* tooltip);
using FaListAddFn = void(__fastcall*)(uint8_t* list, uint8_t* item, uint64_t zero);
using FaInsertItemFn = void(__fastcall*)(uint8_t* array, int index, uint8_t* const* item);
using FaListFn = void(__fastcall*)(uint8_t* list);
using FaFindTypeFn = void*(__fastcall*)(void* types, const game::String* name);
using FaAttachFn = void(__fastcall*)(uint8_t* observable, FaObserver* observer);

void FaStayHiddenSeh(uint8_t* window, bool hide) {
    __try {
        reinterpret_cast<FaStayHiddenFn>(g_faPanel.stayHidden)(window, hide);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faPanelOn = false;
    }
}

using FaKeysFn = uint8_t*(__fastcall*)(uint8_t* entry, uint8_t* out);
using FaPostDefaultFn = void(__fastcall*)(uint8_t* entry, uint8_t* keys);
using FaBuildConfigFn = uint8_t*(__fastcall*)(uint8_t* entry, uint8_t* out);
using FaConfigDtorFn = void(__fastcall*)(uint8_t* config);

// Apply to all: what the Automate button does with shift and ctrl held. The checked keys become
// the default of the fleet's automation group (new fleets of that type start with them), and the
// settings go to every fleet of ours in the group. Both are the game's commands, so multiplayer
// sees them as the button's. The commit closes the settings, as the button does.
bool FaApplyAllSeh(uint8_t* entry) {
    alignas(16) uint8_t keys[fa::kKeysBytes] = {};
    alignas(16) uint8_t config[fa::kConfigBytes] = {};
    __try {
        uint8_t* collected = reinterpret_cast<FaKeysFn>(g_faPanel.collectKeys)(entry, keys);
        reinterpret_cast<FaPostDefaultFn>(g_faPanel.postDefault)(entry, collected);
        uint8_t* built = reinterpret_cast<FaBuildConfigFn>(g_faPanel.buildConfig)(entry, config);
        reinterpret_cast<FaCommitFn>(g_fa.commit)(entry, built, 1);
        reinterpret_cast<FaConfigDtorFn>(g_faPanel.configDtor)(built);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void FaObserverIgnore(FaObserver*, const void*) {}
void FaObserverClick(FaObserver* o, const void*) {
    if (!g_faPanelOn)
        return;
    if (o->button == FaButton::ApplyAll) {
        if (!FaApplyAllSeh(o->entry)) {
            g_faPanelOn = false;
            Log(LogLevel::Error, "fleet_automation", "the options panel: a fault applying to all; off");
        }
        return;
    }
    g_faPanelOpen = o->button == FaButton::Close ? false : !g_faPanelOpen;
    FaStayHiddenSeh(o->panel, !g_faPanelOpen);
}
// The observer interface the game's buttons call (as the starbase templates' controls use it).
const FaObserverFn kFaObserver[] = {
    FaObserverIgnore, FaObserverClick,  FaObserverIgnore, FaObserverIgnore, FaObserverIgnore, FaObserverIgnore,
    FaObserverIgnore, FaObserverIgnore, FaObserverIgnore, FaObserverIgnore, FaObserverIgnore, FaObserverIgnore,
    FaObserverIgnore, FaObserverIgnore, FaObserverIgnore, FaObserverIgnore, FaObserverIgnore};
constexpr size_t kFaButtonObservable = 0xd8; // CButton: its observable; vtable +8 attaches an observer

// Whether the GUI type exists (the CGui asked as GetGuiType does, without its error and stand-in).
bool FaHasGuiType(void* gui, const game::String* name) {
    __try {
        uint8_t* types = static_cast<uint8_t*>(gui) + g_faPanel.guiTypes;
        return reinterpret_cast<FaFindTypeFn>((*reinterpret_cast<uintptr_t**>(types))[1])(types, name) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Whether `child` is still one of the window's child windows (a settings window freed and another
// made at its address has none of ours).
bool FaHasChildSeh(uint8_t* window, uint8_t* child) {
    __try {
        const uint8_t* children = window + g_faPanel.windowChildren;
        uint8_t* const* data = FaRead<uint8_t* const*>(children, game::kArrayDataOffset);
        const int n = FaRead<int>(children, game::kArrayCountOffset);
        for (int i = 0; data && i < n && i < 4096; ++i) {
            if (data[i] == child)
                return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// A child found by name, or null when the window has none (a miss gives the same stand-in as a
// name nobody uses).
uint8_t* FaFindChild(uint8_t* window, size_t slot, const game::String* name, const game::String* missing) {
    auto find = reinterpret_cast<FaFindFn>((*reinterpret_cast<uintptr_t**>(window))[slot / 8]);
    uint8_t* found = find(window, name);
    return found && found != find(window, missing) ? found : nullptr;
}

bool FaCreatePanelSeh(uint8_t* entry, uint8_t* window, FaPanelState& st, FaObserver* observers,
                      const game::String* names) {
    // names: panel type, cog type, panel name, cog name, list, cog button, close button, a missing name,
    // apply-to-all button; observers: the cog's, the close button's, apply to all's
    __try {
        auto create = reinterpret_cast<FaCreateWindowFn>(g_faPanel.createWindow);
        st.panel = create(window, &names[0], &names[2]);
        st.cog = st.panel ? create(window, &names[1], &names[3]) : nullptr;
        if (!st.cog)
            return false;
        reinterpret_cast<FaStayHiddenFn>(g_faPanel.stayHidden)(st.panel, true);
        st.list = FaFindChild(st.panel, fa::kWindowSmoothListSlot, &names[4], &names[7]);
        uint8_t* cog = FaFindChild(st.cog, fa::kWindowButtonSlot, &names[5], &names[7]);
        if (!st.list || !cog) {
            reinterpret_cast<FaStayHiddenFn>(g_faPanel.stayHidden)(st.cog, true);
            return false;
        }
        auto attach = [&](uint8_t* button, FaObserver* observer, FaButton kind) {
            *observer = {kFaObserver, st.panel, entry, kind};
            uint8_t* observable = button + kFaButtonObservable;
            reinterpret_cast<FaAttachFn>((*reinterpret_cast<uintptr_t**>(observable))[1])(observable, observer);
        };
        attach(cog, &observers[0], FaButton::Cog);
        if (uint8_t* close = FaFindChild(st.panel, fa::kWindowButtonSlot, &names[6], &names[7]))
            attach(close, &observers[1], FaButton::Close);
        if (uint8_t* all = FaFindChild(st.panel, fa::kWindowButtonSlot, &names[8], &names[7]))
            attach(all, &observers[2], FaButton::ApplyAll);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Empties the panel's list (its items were the last menu's; the game already dropped them from
// its item array) and shows or hides the panel and the cog.
bool FaShowPanelSeh(const FaPanelState& st, bool used) {
    __try {
        auto list = st.list;
        reinterpret_cast<FaListFn>((*reinterpret_cast<uintptr_t**>(list))[g_faPanel.listClearSlot / 8])(list);
        auto hide = reinterpret_cast<FaStayHiddenFn>(g_faPanel.stayHidden);
        hide(st.cog, !used);
        hide(st.panel, !used || !g_faPanelOpen);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The panel of the entry's settings window, made the first time, emptied and shown when the fleet
// has detail toggles (`used`), hidden otherwise. Null when the detail toggles go into the
// settings' own list.
uint8_t* FaMenuWindowSeh(uint8_t* entry) {
    __try {
        return FaRead<uint8_t*>(entry, g_faPanel.menuWindow);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

FaPanelState* FaPreparePanel(uint8_t* entry, void* gui, bool used) {
    uint8_t* window = FaMenuWindowSeh(entry);
    if (!window)
        return nullptr;
    auto it = g_faPanels.find(window);
    if (it != g_faPanels.end() && !FaHasChildSeh(window, it->second.panel)) {
        g_faPanels.erase(it);
        it = g_faPanels.end();
    }
    if (it == g_faPanels.end()) {
        if (!used)
            return nullptr;
        const game::String names[] = {game::Borrow(fa::kPanelType), game::Borrow(fa::kCogType),
                                      game::Borrow("sef_fa_options"), game::Borrow("sef_fa_cog"),
                                      game::Borrow("automation_list"), game::Borrow("sef_cog"),
                                      game::Borrow("sef_close"), game::Borrow("sef_fa_no_such_child"),
                                      game::Borrow(fa::kApplyAllButton)};
        const int found = FaHasGuiType(gui, &names[0]) && FaHasGuiType(gui, &names[1]) ? 1 : 0;
        if (found != g_faPanelLogged) {
            g_faPanelLogged = found;
            Log(LogLevel::Info, "fleet_automation",
                found ? "the options panel: from the UI mod's %s and %s"
                      : "no UI mod defines %s and %s: every toggle in the settings' list",
                fa::kPanelType, fa::kCogType);
        }
        if (!found)
            return nullptr;
        // The observers live as long as the buttons might: never freed (three per settings window).
        auto* observers = new FaObserver[3]{};
        FaPanelState st;
        if (!FaCreatePanelSeh(entry, window, st, observers, names)) {
            g_faPanelOn = false;
            Log(LogLevel::Error, "fleet_automation",
                "the options panel: could not build it from %s (needs automation_list, and sef_cog in %s); "
                "every toggle in the settings' list",
                fa::kPanelType, fa::kCogType);
            return nullptr;
        }
        it = g_faPanels.emplace(window, st).first;
    }
    if (!FaShowPanelSeh(it->second, used)) {
        g_faPanelOn = false;
        Log(LogLevel::Error, "fleet_automation", "the options panel: a fault showing it; off");
        return nullptr;
    }
    return used ? &it->second : nullptr;
}

// A toggle in the panel's list, and in the settings' item array, as AddAutomationToggle makes it.
void FaAddPanelToggle(uint8_t* entry, void* gui, const FaPanelState& st, size_t index) {
    const game::String key = game::Borrow(fa::kToggles[index].key);
    const game::String tooltip = game::Borrow(FaTooltip(index));
    void* memory = reinterpret_cast<FaNewFn>(g_faPanel.itemNew)(g_faPanel.itemSize);
    uint8_t* item = reinterpret_cast<FaItemCtorFn>(g_faPanel.itemCtor)(
        memory, gui, kFaToggleType + static_cast<int>(index), &key, false, &tooltip);
    reinterpret_cast<FaListAddFn>((*reinterpret_cast<uintptr_t**>(st.list))[g_faPanel.listAddSlot / 8])(st.list, item, 0);
    uint8_t* items = entry + g_faPanel.menuItems;
    reinterpret_cast<FaInsertItemFn>(g_faPanel.insertItem)(items, FaRead<int>(items, game::kArrayCountOffset), &item);
    FaFixLabel(item, index);
}

// What the game does to its own list once the toggles are in: each item marked, then laid out.
void FaLayOutPanel(const FaPanelState& st) {
    for (uint8_t* node = FaRead<uint8_t*>(st.list, g_faPanel.listHead); node;
         node = FaRead<uint8_t*>(node, g_faPanel.nodeNext)) {
        if (uint8_t* item = FaRead<uint8_t*>(node, 0))
            item[g_faPanel.itemDirty] = 1;
    }
    reinterpret_cast<FaListFn>((*reinterpret_cast<uintptr_t**>(st.list))[g_faPanel.listRefreshSlot / 8])(st.list);
}

bool FaPopulateSeh(uint8_t* entry, void* gui, uint8_t fleetClass, const fa::MenuToggle* toggles, size_t count,
                   const FaPanelState* panel, bool* panelFault) {
    __try {
        if (fleetClass == fa::kMilitaryClass && g_faMilitary)
            reinterpret_cast<FaAddSpecialFn>(g_fa.addSpecialProjects)(entry, gui);
        for (size_t i = 0; i < count; ++i) {
            if (!toggles[i].detail || !panel)
                FaAddToggle(entry, gui, toggles[i].index);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!panel)
        return true;
    __try {
        for (size_t i = 0; i < count; ++i) {
            if (toggles[i].detail)
                FaAddPanelToggle(entry, gui, *panel, toggles[i].index);
        }
        FaLayOutPanel(*panel);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *panelFault = true;
    }
    return true;
}

bool FaFleetClassSeh(uint8_t* fleet, uint8_t* out) {
    __try {
        *out = FaRead<uint8_t>(fleet, g_fa.fleetType);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// After the game's science toggles (PopulateScienceAutomation runs for every fleet class).
void __fastcall FaPopulateHook(uint8_t* entry, void* gui, uint8_t* fleet) {
    g_faPopulate(entry, gui, fleet);
    uint8_t fleetClass = 0xFF;
    if (!FaFleetClassSeh(fleet, &fleetClass)) {
        g_faScience = g_faMilitary = g_faArmy = false;
        Log(LogLevel::Error, "fleet_automation", "fault reading the fleet's class; off");
        return;
    }
    const std::vector<fa::MenuToggle> toggles = fa::MenuToggles(fleetClass, g_faScience, g_faMilitary, g_faArmy, g_faSplit);
    bool detail = false;
    for (const fa::MenuToggle& t : toggles)
        detail |= t.detail;
    const FaPanelState* panel = g_faPanelOn ? FaPreparePanel(entry, gui, detail) : nullptr;
    bool panelFault = false;
    if (!FaPopulateSeh(entry, gui, fleetClass, toggles.data(), toggles.size(), panel, &panelFault)) {
        g_faScience = g_faMilitary = g_faArmy = false;
        Log(LogLevel::Error, "fleet_automation", "fault while adding the settings' toggles; off");
    } else if (panelFault) {
        g_faPanelOn = false;
        Log(LogLevel::Error, "fleet_automation",
            "the options panel: a fault adding its toggles; every toggle in the settings' list from the next menu");
    }
}

// A military or army fleet's settings with only our toggles checked have no actions and no flags, and
// the game commits nothing then. The arkship's byte (+0x32), which the game reads for arkships
// only, carries it past that check.
bool FaHasOptions(const fa::Options& o) { return (g_faMilitary && o.Military()) || (g_faArmy && o.Army()); }

bool FaCommitSeh(uint8_t* config) {
    __try {
        if (FaRead<int32_t>(config, g_fa.configActionCount) == 0 && FaRead<uint16_t>(config, g_fa.configFlags) == 0 &&
            FaRead<uint8_t>(config, g_fa.configByte) == 0 && FaHasOptions(FaKeyOptions(config + g_fa.configKeys)))
            config[g_fa.configByte] = 1;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint64_t __fastcall FaCommitHook(uint8_t* entry, uint8_t* config, uint64_t flag) {
    if ((g_faMilitary || g_faArmy) && !FaCommitSeh(config))
        Log(LogLevel::Error, "fleet_automation", "fault reading the automation settings to commit");
    return g_faCommit(entry, config, flag);
}

// The automate button: also on military fleets and army fleets.
bool FaButtonFleetSeh(void* button) {
    __try {
        const uint32_t* id = FaRead<const uint32_t*>(static_cast<uint8_t*>(button), g_fa.buttonFleet);
        uint8_t* fleet = id ? FaResolve(g_fa.fleetDb, *id, g_fa.fleetId) : nullptr;
        if (!fleet)
            return false;
        const uint8_t fleetClass = FaRead<uint8_t>(fleet, g_fa.fleetType);
        return (fleetClass == fa::kMilitaryClass && g_faMilitary) || (fleetClass == fa::kArmyClass && g_faArmy);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool __fastcall FaIsPotentialHook(void* button) {
    if (g_faIsPotential(button))
        return true;
    return (g_faMilitary || g_faArmy) && reinterpret_cast<FaIsPotentialFn>(g_fa.orderButtonIsPotential)(button) &&
           FaButtonFleetSeh(button);
}

// ---- Science ships ----

uint8_t* __fastcall FaBuildScienceHook(uint8_t* order, uint8_t* fleet) {
    const fa::Options outer = t_faOptions;
    t_faOptions = FaOrderOptions(order);
    uint8_t* result = g_faBuildScience(order, fleet);
    t_faOptions = outer;
    return result;
}

// What ReorderSurveyTargets needs of the systems in the game's list (pairs of a CGalacticObject*
// and a priority, 16 bytes each).
bool FaReadTargetsSeh(const uint8_t* pairs, int count, uint8_t* country, fa::SurveyTarget* out) {
    __try {
        const uint32_t me = FaRead<uint32_t>(country, g_fa.countryId);
        for (int i = 0; i < count; ++i) {
            uint8_t* system = FaRead<uint8_t*>(pairs, static_cast<size_t>(i) * 16);
            fa::SurveyTarget& t = out[i];
            t = fa::SurveyTarget();
            if (!system)
                continue;
            t.inBorders = FaRead<uint32_t>(system, g_fa.systemOwner) == me;
            const uint32_t* planets = FaRead<const uint32_t*>(system, g_fa.ow.planets);
            const int n = FaRead<int32_t>(system, g_fa.ow.planetCount);
            for (int p = 0; planets && p < n && p < 512; ++p) {
                uint8_t* planet = FaResolve(g_fa.ow.planetDb, planets[p], g_fa.ow.planetId);
                if (!planet)
                    continue;
                uint8_t* carrier = planet + g_fa.planetCarrier;
                auto vtbl = *reinterpret_cast<uintptr_t**>(carrier);
                auto has = reinterpret_cast<FaHasAnomalyFn>(vtbl[g_fa.hasAnomalySlot / 8]);
                if (!has(carrier, country))
                    continue;
                int level = 0;
                if (reinterpret_cast<uint8_t*>(has) == g_fa.hasAnomaly) { // else the layout below is unknown
                    const uint8_t* type = FaRead<const uint8_t*>(carrier, g_fa.carrierAnomaly);
                    if (type && FaRead<uint8_t>(type, g_fa.anomalyHasLevel))
                        level = FaRead<int32_t>(type, g_fa.anomalyLevel);
                }
                t.level = t.anomaly && t.level < level ? t.level : level;
                t.anomaly = true;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The order's flags; none on a fault.
uint16_t FaOrderFlags(const uint8_t* order) {
    __try {
        return FaRead<uint16_t>(order, g_fa.orderFlags);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int __fastcall FaSurveyHook(uint8_t* order, uint8_t* country, uint8_t* fleet, uint8_t* surveying, uint8_t* pairs) {
    const int count = g_faSurvey(order, country, fleet, surveying, pairs);
    const fa::Options options = t_faOptions;
    if (count < 2 || !g_faScience || !(options.anomaliesInBorders || options.anomaliesEasiest))
        return count;
    if (!(FaOrderFlags(order) & fa::kAnomalyFlag))
        return count;
    thread_local std::vector<fa::SurveyTarget> targets;
    thread_local std::vector<uint8_t> copy;
    targets.resize(static_cast<size_t>(count));
    if (!FaReadTargetsSeh(pairs, count, country, targets.data()))
        return count;
    const std::vector<size_t> order2 =
        fa::ReorderSurveyTargets(targets, options.anomaliesInBorders, options.anomaliesEasiest);
    copy.assign(pairs, pairs + static_cast<size_t>(count) * 16);
    for (size_t i = 0; i < order2.size(); ++i)
        memcpy(pairs + i * 16, copy.data() + order2[i] * 16, 16);
    return count;
}

// A dig site's type key, cut to fit; false on a fault.
bool FaSiteKeySeh(const uint8_t* site, char* out, size_t size) {
    __try {
        const uint8_t* type = FaRead<const uint8_t*>(site, g_fa.siteType);
        const auto* key = reinterpret_cast<const game::String*>(type + g_fa.typeKey);
        size_t n = key->size < size - 1 ? key->size : size - 1;
        for (size_t i = 0; i < n; ++i)
            out[i] = static_cast<char>(tolower(static_cast<unsigned char>(key->data()[i])));
        out[n] = '\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool __fastcall FaSiteValidHook(uint8_t* site, uint8_t* fleet) {
    const bool valid = g_faSiteValid(site, fleet);
    if (!valid || !g_faScience || !t_faOptions.skipDangerousSites || g_faDangerous.empty())
        return valid;
    char key[128];
    return !(FaSiteKeySeh(site, key, sizeof(key)) && g_faDangerous.count(key));
}

// ---- Military fleets: hostiles inside our borders, occupied systems ----

fa::TypeTable g_faTypes; // country type keys to categories

// Whether `other` takes part in one of `country`'s wars.
bool FaAtWar(const uint8_t* country, uint32_t other) {
    const int wars = FaRead<int32_t>(country, g_fa.ow.countryWarCount);
    const uint32_t* ids = FaRead<const uint32_t*>(country, g_fa.ow.countryWars);
    for (int w = 0; ids && w < wars && w < 256; ++w) {
        const uint8_t* war = FaResolve(g_fa.ow.warDb, ids[w], g_fa.ow.warId);
        if (!war)
            continue;
        for (size_t side : {g_fa.ow.warAttackers, g_fa.ow.warDefenders}) {
            const uint8_t* members = FaRead<const uint8_t*>(war, side + game::kArrayDataOffset);
            const int n = FaRead<int32_t>(war, side + game::kArrayCountOffset);
            for (int i = 0; members && i < n && i < 256; ++i) {
                if (FaRead<uint32_t>(members, i * g_fa.ow.participantStride + g_fa.ow.participantCountry) == other)
                    return true;
            }
        }
    }
    return false;
}

int64_t FaPower(uint8_t* fleet) {
    int64_t power = 0;
    reinterpret_cast<FaPowerFn>(g_fa.ow.militaryPower)(fleet, &power, 1);
    return power;
}

int64_t FaDistance(uint8_t* country, uint8_t* from, uint8_t* to) {
    int64_t distance = -1;
    reinterpret_cast<FaDistanceFn>(g_fa.getDistance)(&distance, country, from, to);
    return distance;
}

// A country's type key ("pirate", "amoeba", ...); empty when it has none.
std::string_view FaCountryType(const uint8_t* country) {
    const uint8_t* type = FaRead<const uint8_t*>(country, g_fa.countryType);
    if (!type)
        return std::string_view();
    const auto* key = reinterpret_cast<const game::String*>(type + g_fa.typeKey);
    return key->size < 128 ? std::string_view(key->data(), key->size) : std::string_view();
}

// Whether another country occupies the system's starbase.
bool FaOccupied(uint8_t* system, uint32_t me) {
    const uint32_t* starbases = FaRead<const uint32_t*>(system, g_fa.ow.starbases);
    uint8_t* starbase = starbases ? FaResolve(g_fa.ow.starbaseDb, starbases[0], g_fa.ow.starbaseId) : nullptr;
    if (!starbase)
        return false;
    uint32_t ref = 0xFFFFFFFF;
    const uint32_t* occupier = reinterpret_cast<FaRefOutFn>(g_fa.ow.getOccupier)(starbase, &ref);
    return occupier && *occupier != 0xFFFFFFFF && *occupier != me;
}

constexpr uint32_t kFaNoFleet = 0xFFFFFFFF;
constexpr int kFaMaxCandidates = 16; // nearest first; a search checks the way to at most this many
constexpr int kFaMaxDangers = 256;

struct FaCandidate {
    uint8_t* system;
    uint32_t target; // the fleet to attack; kFaNoFleet: go to the system (reclaim); armies: the planet
    int64_t distance;
};

// One search's scratch, per thread (no destructors: used under SEH).
struct FaSearch {
    FaCandidate candidates[kFaMaxCandidates];
    int candidateCount;
    uint8_t* dangers[kFaMaxDangers];  // systems holding enemies this fleet could not beat
    int64_t dangerDistance[kFaMaxDangers]; // from the fleet's system; INT64_MIN until asked
    int dangerCount;
};
thread_local FaSearch t_faSearch;

void FaAddCandidate(FaSearch& s, const FaCandidate& c) {
    int at = s.candidateCount;
    while (at > 0 && s.candidates[at - 1].distance > c.distance)
        --at;
    if (at >= kFaMaxCandidates)
        return;
    const int last = s.candidateCount < kFaMaxCandidates ? s.candidateCount : kFaMaxCandidates - 1;
    for (int i = last; i > at; --i)
        s.candidates[i] = s.candidates[i - 1];
    s.candidates[at] = c;
    if (s.candidateCount < kFaMaxCandidates)
        ++s.candidateCount;
}

// Every system once: what is there for this fleet (its options), and where enemies it could not
// beat are.
void FaScanSystems(FaSearch& s, uint8_t* fleet, uint8_t* country, const fa::Options& options) {
    s.candidateCount = s.dangerCount = 0;
    const uint32_t me = FaRead<uint32_t>(country, g_fa.countryId);
    const int64_t ours = FaPower(fleet);
    uint8_t* db = *g_fa.systemDb;
    if (!db || ours <= 0)
        return;
    const uint32_t systems = FaRead<uint32_t>(db, game::kDbCountOffset);
    uint8_t* entries = FaRead<uint8_t*>(db, game::kDbEntriesOffset);
    for (uint32_t i = 0; entries && i < systems; ++i) {
        uint8_t* system = FaRead<uint8_t*>(entries, 8 + static_cast<size_t>(i) * 16);
        if (!system || (FaRead<uint32_t>(system, g_fa.systemId) & 0xFFFFFF) != i)
            continue;
        const uint32_t* ids = FaRead<const uint32_t*>(system, g_fa.ow.presence);
        const int n = FaRead<int32_t>(system, g_fa.ow.presenceCount);
        int64_t enemies = 0, fight = 0, best = -1;
        uint32_t target = kFaNoFleet;
        bool here = false;
        for (int k = 0; ids && k < n && k < 1024; ++k) {
            uint8_t* other = FaResolve(g_fa.fleetDb, ids[k], g_fa.fleetId);
            if (!other)
                continue;
            const uint32_t owner = FaRead<uint32_t>(other, g_fa.fleetOwner);
            if (owner == me) {
                here |= other == fleet;
                continue;
            }
            uint8_t* them = FaResolve(g_fa.countryDb, owner, g_fa.countryId);
            if (!them)
                continue;
            const bool atWar = FaAtWar(country, owner);
            const bool hostile = reinterpret_cast<FaHostileFn>(g_fa.ow.isHostile)(country, them);
            const bool enemy = atWar || hostile;
            const bool targeted = options.Clears(fa::Classify(g_faTypes, FaCountryType(them), atWar, hostile));
            if (!enemy && !targeted)
                continue;
            const int64_t power = FaPower(other);
            if (power <= 0)
                continue; // civilian ships and empty fleets fight nobody
            fight += power;
            if (enemy)
                enemies += power;
            if (targeted && power > best) {
                best = power;
                target = ids[k];
            }
        }
        if (enemies > 0 && !fa::PowerAllows(ours, enemies, g_faPowerPercent) && s.dangerCount < kFaMaxDangers) {
            s.dangers[s.dangerCount] = system;
            s.dangerDistance[s.dangerCount++] = INT64_MIN;
        }
        if (FaRead<uint32_t>(system, g_fa.systemOwner) != me || !fa::CanBeat(ours, fight, g_faPowerPercent))
            continue;
        // Hostiles to attack, or our occupied starbase to take back (nothing to do when already there:
        // the fleet fights what is in the system).
        const bool reclaim = target == kFaNoFleet && options.reclaim && !here && FaOccupied(system, me);
        if (target == kFaNoFleet && !reclaim)
            continue;
        int64_t distance = -1;
        reinterpret_cast<FaDistanceFn>(g_fa.calcDistance)(&distance, country, fleet, system);
        if (distance >= 0)
            FaAddCandidate(s, FaCandidate{system, target, distance});
    }
}

// Whether a system holding enemies the fleet could not beat lies on its way from `from` to `to`.
bool FaDangerOnTheWay(FaSearch& s, uint8_t* country, uint8_t* from, uint8_t* to) {
    const int64_t direct = FaDistance(country, from, to);
    if (direct < 0)
        return true;
    for (int d = 0; d < s.dangerCount; ++d) {
        uint8_t* danger = s.dangers[d];
        if (danger == from || danger == to)
            continue; // where it is now; where it goes was weighed already
        if (s.dangerDistance[d] == INT64_MIN)
            s.dangerDistance[d] = FaDistance(country, from, danger);
        const int64_t sd = s.dangerDistance[d];
        if (sd < 0 || sd > direct + direct / 10)
            continue;
        if (fa::OnTheWay(sd, FaDistance(country, danger, to), direct))
            return true;
    }
    return false;
}

// The game's order to attack `target` (CAttackNeutralFleetOrderButton's: a follow order with its
// attack flag), if the fleet may; else null.
uint8_t* FaAttackOrder(uint8_t* fleet, uint32_t target) {
    auto* o = static_cast<uint8_t*>(reinterpret_cast<FaNewFn>(g_fa.gameNew)(g_fa.followSize));
    if (!o)
        return nullptr;
    memset(o, 0, g_fa.followSize);
    const uint32_t none = 0xFFFFFFFF;
    *reinterpret_cast<uint8_t**>(o) = g_fa.followVtbl;
    *reinterpret_cast<uint8_t**>(o + 8) = *g_fa.nullOrder;
    memcpy(o + 0x10, &g_fa.followWord, 2);
    memcpy(o + 0x12, &none, 4);
    memcpy(o + 0x18, &g_fa.followType, 4);
    memcpy(o + 0x1c, &none, 4);
    memcpy(o + fa::kFollowTarget, &target, 4);
    *reinterpret_cast<uint8_t**>(o + 0x30) = g_fa.coordVtbl;
    memcpy(o + 0x50, &none, 4);
    o[fa::kFollowAttack] = 1;
    auto vtbl = *reinterpret_cast<uintptr_t**>(o);
    if (reinterpret_cast<FaPossibleFn>(vtbl[g_fa.orderPossibleSlot / 8])(o, fleet, false))
        return o;
    reinterpret_cast<FaDeleteFn>(vtbl[0])(o, 1);
    return nullptr;
}

// An order to orbit the system's star, as the game's exploration makes it; null if it has none.
uint8_t* FaOrbitOrder(uint8_t* system) {
    uint8_t* star = reinterpret_cast<FaStarFn>(g_fa.starPlanet)(system);
    if (!star || !FaVirtual(star, g_fa.planetValidSlot))
        return nullptr;
    void* memory = reinterpret_cast<FaNewFn>(g_fa.gameNew)(g_fa.orbitSize);
    return memory ? reinterpret_cast<FaOrbitFn>(g_fa.orbitCtor)(memory, star) : nullptr;
}

// The game's order when it found one; else, for a military fleet with clear or reclaim options,
// an order for the nearest of our systems with something to do that the fleet can beat and reach
// without passing enemies it could not beat; else the game's null order.
uint8_t* FaMilitaryOrderSeh(uint8_t* order, uint8_t* fleet, uint8_t* result) {
    __try {
        if (!result || FaVirtual(result, kFaOrderValidSlot) || FaRead<uint8_t>(fleet, g_fa.fleetType) != fa::kMilitaryClass)
            return result;
        const fa::Options options = FaKeyOptions(order + g_fa.orderKeys);
        if (!options.Military())
            return result;
        uint8_t* country = FaResolve(g_fa.countryDb, FaRead<uint32_t>(fleet, g_fa.fleetOwner), g_fa.countryId);
        if (!country)
            return result;
        FaSearch& s = t_faSearch;
        FaScanSystems(s, fleet, country, options);
        uint8_t* from = reinterpret_cast<FaStarFn>(g_fa.getSystem)(fleet);
        for (int c = 0; c < s.candidateCount; ++c) {
            const FaCandidate& t = s.candidates[c];
            if (from && FaDangerOnTheWay(s, country, from, t.system))
                continue;
            uint8_t* next = nullptr;
            if (t.target != kFaNoFleet)
                next = FaAttackOrder(fleet, t.target);
            else
                next = FaOrbitOrder(t.system);
            if (next)
                return next;
        }
        return result;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return result;
    }
}

// ---- Army fleets: our planets back, enemy planets invaded ----

// Whether `other` is an enemy of `country`: at war with it, or hostile to it.
bool FaEnemy(uint8_t* country, uint32_t other) {
    if (other == 0xFFFFFFFF || other == FaRead<uint32_t>(country, g_fa.countryId))
        return false;
    if (FaAtWar(country, other))
        return true;
    uint8_t* them = FaResolve(g_fa.countryDb, other, g_fa.countryId);
    return them && reinterpret_cast<FaHostileFn>(g_fa.ow.isHostile)(country, them);
}

// Who holds the system's starbase: its occupier, else the system's owner; nobody without one.
uint32_t FaStarbaseHolder(uint8_t* system) {
    const uint32_t* starbases = FaRead<const uint32_t*>(system, g_fa.ow.starbases);
    uint8_t* starbase = starbases ? FaResolve(g_fa.ow.starbaseDb, starbases[0], g_fa.ow.starbaseId) : nullptr;
    if (!starbase)
        return 0xFFFFFFFF;
    uint32_t ref = 0xFFFFFFFF;
    const uint32_t* occupier = reinterpret_cast<FaRefOutFn>(g_fa.ow.getOccupier)(starbase, &ref);
    if (occupier && *occupier != 0xFFFFFFFF)
        return *occupier;
    return FaRead<uint32_t>(system, g_fa.systemOwner);
}

// A planet's owner or controller (the carrier's getter in `slot`).
uint32_t FaPlanetCountry(uint8_t* planet, size_t slot) {
    uint8_t* carrier = planet + g_fa.ow.planetCarrier;
    auto vtbl = *reinterpret_cast<uintptr_t**>(carrier);
    uint32_t ref = 0xFFFFFFFF;
    const uint32_t* id = reinterpret_cast<FaRefOutFn>(vtbl[slot / 8])(carrier, &ref);
    return id ? *id : 0xFFFFFFFF;
}

// The power armies need to take the planet (the game's invasion check), when it is one the options
// take (in a system whose starbase and fleets are no enemy's); -1 when not.
int64_t FaPlanetNeed(uint8_t* country, uint32_t me, const fa::Options& options, uint32_t planetId) {
    uint8_t* planet = FaResolve(g_fa.ow.planetDb, planetId, g_fa.ow.planetId);
    if (!planet || !FaVirtual(planet, g_fa.planetValidSlot))
        return -1;
    fa::ArmyPlanet p;
    p.enemyController = FaEnemy(country, FaPlanetCountry(planet, g_fa.ow.carrierControllerSlot));
    if (!p.enemyController)
        return -1;
    p.ours = FaPlanetCountry(planet, g_fa.ow.carrierOwnerSlot) == me;
    if (fa::ArmyGoalFor(options, p) == fa::kArmyNone)
        return -1;
    uint8_t* colony = FaResolve(g_fa.colonyDb, FaRead<uint32_t>(planet, g_fa.planetColony), g_fa.colonyId);
    if (!colony)
        return -1;
    int64_t defence = 0;
    reinterpret_cast<FaStrengthFn>(g_fa.colonyStrength)(colony, &defence, country);
    return fa::ArmiesNeed(defence, *g_fa.invadeRatio, g_fa.invadeShift);
}

// Every system once: the planets this army fleet could land on and win, nearest first, and the
// systems with enemy fleets, which transports keep away from.
void FaScanArmySystems(FaSearch& s, uint8_t* fleet, uint8_t* country, const fa::Options& options) {
    s.candidateCount = s.dangerCount = 0;
    const uint32_t me = FaRead<uint32_t>(country, g_fa.countryId);
    int64_t ours = 0;
    reinterpret_cast<FaArmyPowerFn>(g_fa.armyPower)(fleet, &ours, 1, true);
    uint8_t* db = *g_fa.systemDb;
    if (!db || ours <= 0)
        return;
    const uint32_t systems = FaRead<uint32_t>(db, game::kDbCountOffset);
    uint8_t* entries = FaRead<uint8_t*>(db, game::kDbEntriesOffset);
    for (uint32_t i = 0; entries && i < systems; ++i) {
        uint8_t* system = FaRead<uint8_t*>(entries, 8 + static_cast<size_t>(i) * 16);
        if (!system || (FaRead<uint32_t>(system, g_fa.systemId) & 0xFFFFFF) != i)
            continue;
        fa::ArmyPlanet p;
        const uint32_t* ids = FaRead<const uint32_t*>(system, g_fa.ow.presence);
        const int n = FaRead<int32_t>(system, g_fa.ow.presenceCount);
        for (int k = 0; ids && k < n && k < 1024 && !p.enemyFleets; ++k) {
            uint8_t* other = FaResolve(g_fa.fleetDb, ids[k], g_fa.fleetId);
            if (!other)
                continue;
            const uint32_t owner = FaRead<uint32_t>(other, g_fa.fleetOwner);
            p.enemyFleets = owner != me && FaEnemy(country, owner) && FaPower(other) > 0;
        }
        if (p.enemyFleets) {
            if (s.dangerCount < kFaMaxDangers) {
                s.dangers[s.dangerCount] = system;
                s.dangerDistance[s.dangerCount++] = INT64_MIN;
            }
            continue;
        }
        p.enemyStarbase = FaEnemy(country, FaStarbaseHolder(system));
        if (p.enemyStarbase)
            continue;
        const uint32_t* planets = FaRead<const uint32_t*>(system, g_fa.ow.planets);
        const int count = FaRead<int32_t>(system, g_fa.ow.planetCount);
        int64_t distance = -1;
        for (int k = 0; planets && k < count && k < 512; ++k) {
            const int64_t need = FaPlanetNeed(country, me, options, planets[k]);
            if (need < 0 || !(ours > 0 && ours >= need)) // fa::ArmiesCanWin
                continue;
            if (distance < 0)
                reinterpret_cast<FaDistanceFn>(g_fa.calcDistance)(&distance, country, fleet, system);
            if (distance >= 0)
                FaAddCandidate(s, FaCandidate{system, planets[k], distance});
        }
    }
}

// The game's order to land the fleet's armies on the planet, if it may; else null.
uint8_t* FaLandOrder(uint8_t* fleet, uint32_t planetId) {
    uint8_t* planet = FaResolve(g_fa.ow.planetDb, planetId, g_fa.ow.planetId);
    void* memory = planet ? reinterpret_cast<FaNewFn>(g_fa.gameNew)(g_fa.landSize) : nullptr;
    if (!memory)
        return nullptr;
    uint8_t* o = reinterpret_cast<FaOrbitFn>(g_fa.landCtor)(memory, planet);
    auto vtbl = *reinterpret_cast<uintptr_t**>(o);
    if (reinterpret_cast<FaPossibleFn>(vtbl[g_fa.orderPossibleSlot / 8])(o, fleet, false))
        return o;
    reinterpret_cast<FaDeleteFn>(vtbl[0])(o, 1);
    return nullptr;
}

// Whether the system has the planet.
bool FaSystemHasPlanet(uint8_t* system, uint32_t planetId) {
    const uint32_t* planets = FaRead<const uint32_t*>(system, g_fa.ow.planets);
    const int count = FaRead<int32_t>(system, g_fa.ow.planetCount);
    for (int k = 0; planets && k < count && k < 512; ++k) {
        if (planets[k] == planetId)
            return true;
    }
    return false;
}

// The planet's system: `hint` when it has it, else the one of all that has; null if none.
uint8_t* FaPlanetSystem(uint32_t planetId, uint8_t* hint) {
    if (hint && FaSystemHasPlanet(hint, planetId))
        return hint;
    uint8_t* db = *g_fa.systemDb;
    if (!db)
        return nullptr;
    const uint32_t systems = FaRead<uint32_t>(db, game::kDbCountOffset);
    uint8_t* entries = FaRead<uint8_t*>(db, game::kDbEntriesOffset);
    for (uint32_t i = 0; entries && i < systems; ++i) {
        uint8_t* system = FaRead<uint8_t*>(entries, 8 + static_cast<size_t>(i) * 16);
        if (system && (FaRead<uint32_t>(system, g_fa.systemId) & 0xFFFFFF) == i && FaSystemHasPlanet(system, planetId))
            return system;
    }
    return nullptr;
}

// The planets in the order's group keys (fa::kGroupPrefix), at most `max`.
int FaGroupPlanets(const uint8_t* order, uint32_t* out, int max) {
    const uint8_t* keys = order + g_fa.orderKeys;
    const auto* text = FaRead<const game::String*>(keys, game::kArrayDataOffset);
    const int count = FaRead<int32_t>(keys, game::kArrayCountOffset);
    int n = 0;
    for (int i = 0; text && i < count && i < 256 && n < max; ++i) {
        uint32_t planet;
        if (fa::ParseGroupKey(std::string_view(text[i].data(), text[i].size), planet))
            out[n++] = planet;
    }
    return n;
}

// The game's order when it found one; else, for an army fleet with its options, a land order for
// the nearest planet it can take, reached without passing enemy fleets; else the game's null order.
// The anchor of a split fleet waits at the star of its group's system (FaArmyGroupsSeh merges it).
uint8_t* FaArmyOrderSeh(uint8_t* order, uint8_t* fleet, uint8_t* result) {
    __try {
        if (!result || FaVirtual(result, kFaOrderValidSlot))
            return result;
        const fa::Options options = FaKeyOptions(order + g_fa.orderKeys);
        if (options.groupPlanets) {
            uint32_t planet = 0;
            uint8_t* here = reinterpret_cast<FaStarFn>(g_fa.getSystem)(fleet);
            uint8_t* system = FaGroupPlanets(order, &planet, 1) ? FaPlanetSystem(planet, here) : nullptr;
            uint8_t* wait = system ? FaOrbitOrder(system) : nullptr;
            if (!wait)
                return result;
            if (reinterpret_cast<FaPossibleFn>((*reinterpret_cast<uintptr_t**>(wait))[g_fa.orderPossibleSlot / 8])(
                    wait, fleet, false))
                return wait;
            reinterpret_cast<FaDeleteFn>((*reinterpret_cast<uintptr_t**>(wait))[0])(wait, 1);
            return result;
        }
        if (!options.Army())
            return result;
        uint8_t* country = FaResolve(g_fa.countryDb, FaRead<uint32_t>(fleet, g_fa.fleetOwner), g_fa.countryId);
        if (!country)
            return result;
        FaSearch& s = t_faSearch;
        FaScanArmySystems(s, fleet, country, options);
        uint8_t* from = reinterpret_cast<FaStarFn>(g_fa.getSystem)(fleet);
        for (int c = 0; c < s.candidateCount; ++c) {
            const FaCandidate& t = s.candidates[c];
            if (from && FaDangerOnTheWay(s, country, from, t.system))
                continue;
            if (uint8_t* next = FaLandOrder(fleet, t.target))
                return next;
        }
        return result;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return result;
    }
}

// The fleet's class; 0xFF on a fault.
uint8_t FaFleetClass(const uint8_t* fleet) {
    __try {
        return FaRead<uint8_t>(fleet, g_fa.fleetType);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0xFF;
    }
}

uint8_t* __fastcall FaBuildAutomateHook(uint8_t* order, uint8_t* fleet) {
    uint8_t* result = g_faBuildAutomate(order, fleet);
    if (!g_faMilitary && !g_faArmy)
        return result;
    const uint8_t fleetClass = FaFleetClass(fleet);
    if (fleetClass == fa::kMilitaryClass && g_faMilitary)
        return FaMilitaryOrderSeh(order, fleet, result);
    if (fleetClass == fa::kArmyClass && g_faArmy)
        return FaArmyOrderSeh(order, fleet, result);
    return result;
}

// ---- Army fleets split between planets, merged back ----
// After each tick, on the main thread of every client (the fleets are the same on all of them, and
// all of the state is the game's: the anchor's order keeps the group in its keys).

using FaCreateFleetFn = uint8_t*(__fastcall*)(uint8_t* state, uint8_t* design, uint8_t* country);
using FaAddShipFn = bool(__fastcall*)(uint8_t* fleet, uint8_t* ship, uint8_t flags, uint64_t mode);
using FaTwoFn = void(__fastcall*)(uint8_t* a, uint8_t* b);
using FaOneFn = void(__fastcall*)(uint8_t* a);
using FaAddOrderFn = int(__fastcall*)(uint8_t* fleet, uint8_t* order, uint64_t unused, bool front, void* follow);
using FaMoveToOrbitFn = bool(__fastcall*)(uint8_t* army, bool retreat, bool flag);
using FaShipPowerFn = int64_t*(__fastcall*)(uint8_t* ship, int64_t* out, bool flag);
using FaInsertKeysFn = void(__fastcall*)(uint8_t* array, int index, const game::String* src, int count);

constexpr int kFaMaxGroupFleets = 4096; // army fleets looked at per tick
constexpr int kFaMaxSplitShips = 256;
constexpr int kFaMaxGroupPlanets = 32;
constexpr int kFaMaxLandings = 1024;

// One tick's scratch (main thread only; plain arrays, used under SEH).
struct FaGroupScratch {
    uint32_t fleets[kFaMaxGroupFleets];
    int fleetCount;
    uint32_t landing[kFaMaxLandings]; // colonies army fleets have a land order for
    int landingCount;
    // One split.
    uint8_t* ships[kFaMaxSplitShips];
    int64_t power[kFaMaxSplitShips];
    int shipCount;
    uint32_t planets[kFaMaxGroupPlanets];
    int64_t need[kFaMaxGroupPlanets];
    int planetCount;
    int part[kFaMaxSplitShips]; // the plan: the planet each ship lands on; -1 the anchor
    uint32_t embarked[1024];
    int embarkedCount;
};
FaGroupScratch g_faGroups;

uint8_t* FaCountryOf(uint8_t* fleet) {
    return FaResolve(g_fa.countryDb, FaRead<uint32_t>(fleet, g_fa.fleetOwner), g_fa.countryId);
}

// The fleet's current order's land sub-order (an automated fleet's) or land order (a part's); null if none.
uint8_t* FaLandingOrder(uint8_t* fleet, bool* automated) {
    uint8_t* order = FaRead<uint8_t*>(fleet, g_fa.fleetOrder);
    if (!order)
        return nullptr;
    uint8_t* vtbl = *reinterpret_cast<uint8_t**>(order);
    if (vtbl == g_fa.automateVtbl) {
        *automated = true;
        uint8_t* sub = FaRead<uint8_t*>(order, g_fa.subOrder);
        return sub && *reinterpret_cast<uint8_t**>(sub) == g_fa.landVtbl ? sub : nullptr;
    }
    *automated = false;
    return vtbl == g_fa.landVtbl ? order : nullptr;
}

// Every army fleet, and the colonies they are on their way to land on.
void FaCollectArmyFleetsSeh(FaGroupScratch& s) {
    s.fleetCount = s.landingCount = 0;
    __try {
        uint8_t* db = *g_fa.fleetDb;
        if (!db)
            return;
        const uint32_t n = FaRead<uint32_t>(db, game::kDbCountOffset);
        uint8_t* entries = FaRead<uint8_t*>(db, game::kDbEntriesOffset);
        for (uint32_t i = 0; entries && i < n; ++i) {
            uint8_t* fleet = FaRead<uint8_t*>(entries, 8 + static_cast<size_t>(i) * 16);
            if (!fleet || (FaRead<uint32_t>(fleet, g_fa.fleetId) & 0xFFFFFF) != i ||
                FaRead<uint8_t>(fleet, g_fa.fleetType) != fa::kArmyClass)
                continue;
            bool automated = false;
            uint8_t* land = FaLandingOrder(fleet, &automated);
            if (land && s.landingCount < kFaMaxLandings)
                s.landing[s.landingCount++] = FaRead<uint32_t>(land, g_fa.landColony);
            if (s.fleetCount < kFaMaxGroupFleets)
                s.fleets[s.fleetCount++] = FaRead<uint32_t>(fleet, g_fa.fleetId);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        s.fleetCount = 0;
    }
}

// What a split needs to know: the fleet's ships and their power, the planets of the land target's
// system it could take and what each needs. False when it can't split (a ship already landing).
bool FaReadSplitSeh(FaGroupScratch& s, uint8_t* fleet, uint8_t* land, const fa::Options& options) {
    __try {
        s.shipCount = s.planetCount = 0;
        uint8_t* country = FaCountryOf(fleet);
        uint8_t* colony = FaResolve(g_fa.colonyDb, FaRead<uint32_t>(land, g_fa.landColony), g_fa.colonyId);
        if (!country || !colony || FaRead<uint8_t>(colony, g_fa.colonyCarrier + 4) != 0)
            return false; // a colony not on a planet
        const uint32_t target = FaRead<uint32_t>(colony, g_fa.colonyCarrier);
        uint8_t* system = FaPlanetSystem(target, reinterpret_cast<FaStarFn>(g_fa.getSystem)(fleet));
        if (!system)
            return false;
        const uint32_t* ids = FaRead<const uint32_t*>(fleet, g_fa.fleetShips);
        const int ships = FaRead<int32_t>(fleet, g_fa.fleetShipCount);
        if (!ids || ships < 3 || ships > kFaMaxSplitShips)
            return false;
        for (int k = 0; k < ships; ++k) {
            uint8_t* ship = FaResolve(g_fa.shipDb, ids[k], g_fa.shipId);
            if (!ship || reinterpret_cast<FaObjectFn>(g_fa.isLanding)(ship))
                return false;
            int64_t p = 0;
            reinterpret_cast<FaShipPowerFn>(g_fa.shipPower)(ship, &p, true); // as CalcMilitaryPower(fleet, 1, true) sums
            s.ships[s.shipCount] = ship;
            s.power[s.shipCount++] = p;
        }
        const uint32_t me = FaRead<uint32_t>(country, g_fa.countryId);
        const uint32_t* planets = FaRead<const uint32_t*>(system, g_fa.ow.planets);
        const int count = FaRead<int32_t>(system, g_fa.ow.planetCount);
        for (int k = 0; planets && k < count && k < 512 && s.planetCount < kFaMaxGroupPlanets; ++k) {
            const int64_t need = FaPlanetNeed(country, me, options, planets[k]);
            if (need < 0)
                continue;
            s.planets[s.planetCount] = planets[k];
            s.need[s.planetCount++] = need;
        }
        return s.planetCount >= 2;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The plan (fa::PlanSplit) into s.part; false when it doesn't split.
bool FaPlanSplit(FaGroupScratch& s) {
    const fa::SplitPlan plan = fa::PlanSplit(std::vector<int64_t>(s.power, s.power + s.shipCount),
                                             std::vector<int64_t>(s.need, s.need + s.planetCount));
    if (plan.parts.empty())
        return false;
    for (int k = 0; k < s.shipCount; ++k)
        s.part[k] = -2; // none (PlanSplit places every ship; kept for safety): stays with the anchor
    // s.part[k]: the index in s.planets of the planet ship k lands on.
    s.part[plan.anchor] = -1;
    for (size_t p = 0; p < plan.parts.size(); ++p) {
        for (int ship : plan.parts[p])
            s.part[ship] = plan.planets[p];
    }
    return true;
}

// Appends the planet's group key to the order's checked keys (its own function: the std::string
// may not live in one that uses SEH).
void FaAddGroupKey(uint8_t* order, uint32_t planet) {
    const std::string key = fa::GroupKey(planet);
    const game::String text = game::Borrow(key); // inline: group keys have 15 characters
    uint8_t* keys = order + g_fa.orderKeys;
    reinterpret_cast<FaInsertKeysFn>(g_fa.insertKeys)(keys, FaRead<int32_t>(keys, game::kArrayCountOffset), &text, 1);
}

// The game's merge order to join `target` (as CShip::MoveToNewFleet makes it).
uint8_t* FaMergeOrder(uint32_t target, uint32_t country) {
    uint8_t* m = static_cast<uint8_t*>(reinterpret_cast<FaNewFn>(g_fa.gameNew)(g_fa.mergeSize));
    if (!m)
        return nullptr;
    memset(m, 0, g_fa.mergeSize);
    *reinterpret_cast<uint8_t**>(m + g_fa.subOrder) = *g_fa.nullOrder;
    memcpy(m + 0x10, &g_fa.followWord, 2);
    *reinterpret_cast<int32_t*>(m + 0x12) = -1;
    *reinterpret_cast<uint32_t*>(m + 0x18) = g_fa.mergeType;
    *reinterpret_cast<int32_t*>(m + 0x1c) = -1;
    *reinterpret_cast<uint8_t**>(m) = g_fa.mergeVtbl;
    *reinterpret_cast<uint32_t*>(m + g_fa.mergeTarget) = target;
    *reinterpret_cast<uint32_t*>(m + g_fa.mergeCountry) = country;
    return m;
}

void FaAddOrder(uint8_t* fleet, uint8_t* order) {
    if (order)
        reinterpret_cast<FaAddOrderFn>(g_fa.addOrder)(fleet, order, 0, false, nullptr);
}

// Each part into a new fleet with a land order for its planet; the anchor's land order ends, its
// order gets the group's keys and a new sub-order (FaArmyOrderSeh: wait at the system's star).
bool FaApplySplitSeh(FaGroupScratch& s, uint8_t* fleet, uint8_t* order, uint8_t* land) {
    __try {
        uint8_t* country = FaCountryOf(fleet);
        if (!country)
            return false;
        const uint32_t me = FaRead<uint32_t>(fleet, g_fa.fleetId);
        const uint32_t countryId = FaRead<uint32_t>(country, g_fa.countryId);
        // The anchor first: its land order goes before ships leave it.
        reinterpret_cast<FaTwoFn>((*reinterpret_cast<uintptr_t**>(land))[g_fa.orderAbortSlot / 8])(land, fleet);
        reinterpret_cast<FaDeleteFn>((*reinterpret_cast<uintptr_t**>(land))[0])(land, 1);
        *reinterpret_cast<uint8_t**>(order + g_fa.subOrder) = *g_fa.nullOrder;
        for (int p = 0; p < s.planetCount; ++p) {
            uint8_t* part = nullptr;
            for (int k = 0; k < s.shipCount; ++k) {
                if (s.part[k] != p)
                    continue;
                if (!part) {
                    part = reinterpret_cast<FaCreateFleetFn>(g_fa.createFleet)(*g_fa.gameState, *g_fa.nullFleetDesign, country);
                    if (!part)
                        break;
                }
                reinterpret_cast<FaAddShipFn>(g_fa.addShip)(part, s.ships[k], 0xF, 2);
            }
            if (!part)
                continue;
            reinterpret_cast<FaTwoFn>(g_fa.copySplit)(part, fleet);
            reinterpret_cast<FaOneFn>(g_fa.createName)(part);
            uint8_t* next = FaLandOrder(part, s.planets[p]);
            FaAddOrder(part, next ? next : FaMergeOrder(me, countryId)); // can't land after all: back
            FaAddGroupKey(order, s.planets[p]);
        }
        reinterpret_cast<FaTwoFn>(g_fa.tryStart)(order, fleet);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Removes the group keys from the order.
void FaRemoveGroupKeys(uint8_t* order) {
    uint8_t* keys = order + g_fa.orderKeys;
    auto* text = FaRead<game::String*>(keys, game::kArrayDataOffset);
    const int count = FaRead<int32_t>(keys, game::kArrayCountOffset);
    int kept = 0;
    for (int i = 0; text && i < count; ++i) {
        uint32_t planet;
        if (fa::ParseGroupKey(std::string_view(text[i].data(), text[i].size), planet)) {
            reinterpret_cast<FaDestroyStringFn>(g_fa.destroyString)(&text[i]);
            continue;
        }
        if (kept != i)
            memcpy(static_cast<void*>(&text[kept]), &text[i], sizeof(game::String)); // moved, not copied
        ++kept;
    }
    *reinterpret_cast<int32_t*>(keys + game::kArrayCountOffset) = kept;
}

// The anchor's group: once no army fleet is on its way to land on its planets and no ground combat
// goes on there, our armies on them embark and merge into the anchor, and the keys go.
bool FaMergeGroupSeh(FaGroupScratch& s, uint8_t* anchor, uint8_t* order) {
    __try {
        uint32_t planets[kFaMaxGroupPlanets];
        const int n = FaGroupPlanets(order, planets, kFaMaxGroupPlanets);
        uint8_t* colonies[kFaMaxGroupPlanets] = {};
        for (int p = 0; p < n; ++p) {
            uint8_t* planet = FaResolve(g_fa.ow.planetDb, planets[p], g_fa.ow.planetId);
            if (!planet)
                continue;
            const uint32_t colonyId = FaRead<uint32_t>(planet, g_fa.planetColony);
            for (int k = 0; k < s.landingCount; ++k) {
                if (s.landing[k] == colonyId)
                    return true; // still landing
            }
            uint32_t attacker = 0xFFFFFFFF;
            if (reinterpret_cast<OwInvadedFn>(g_fa.ow.invaded)(planet, &attacker, false))
                return true; // still fighting
            colonies[p] = FaResolve(g_fa.colonyDb, colonyId, g_fa.colonyId);
        }
        uint8_t* country = FaCountryOf(anchor);
        if (!country)
            return false;
        const uint32_t me = FaRead<uint32_t>(country, g_fa.countryId);
        s.embarkedCount = 0;
        for (int p = 0; p < n; ++p) {
            if (!colonies[p])
                continue;
            // MoveToOrbit takes the army off the colony's list: a copy first.
            uint32_t armies[256];
            const uint32_t* ids = FaRead<const uint32_t*>(colonies[p], g_fa.colonyArmies);
            int count = FaRead<int32_t>(colonies[p], g_fa.colonyArmyCount);
            count = ids ? (count < 256 ? count : 256) : 0;
            memcpy(armies, ids, sizeof(uint32_t) * (count > 0 ? count : 0));
            for (int a = 0; a < count; ++a) {
                uint8_t* army = FaResolve(g_fa.armyDb, armies[a], g_fa.armyId);
                if (!army || FaRead<uint32_t>(army, g_fa.armyOwner) != me ||
                    !reinterpret_cast<FaObjectFn>(g_fa.canEmbark)(army) ||
                    !reinterpret_cast<FaMoveToOrbitFn>(g_fa.moveToOrbit)(army, false, false))
                    continue;
                if (s.embarkedCount < static_cast<int>(std::size(s.embarked)))
                    s.embarked[s.embarkedCount++] = armies[a];
            }
        }
        // The transports they boarded (new fleets, so the database itself): into the anchor.
        const uint32_t anchorId = FaRead<uint32_t>(anchor, g_fa.fleetId);
        const uint32_t owner = FaRead<uint32_t>(anchor, g_fa.fleetOwner);
        uint8_t* db = s.embarkedCount ? *g_fa.fleetDb : nullptr;
        const uint32_t total = db ? FaRead<uint32_t>(db, game::kDbCountOffset) : 0;
        uint8_t* entries = db ? FaRead<uint8_t*>(db, game::kDbEntriesOffset) : nullptr;
        for (uint32_t i = 0; entries && i < total; ++i) {
            uint8_t* fleet = FaRead<uint8_t*>(entries, 8 + static_cast<size_t>(i) * 16);
            if (!fleet || fleet == anchor || (FaRead<uint32_t>(fleet, g_fa.fleetId) & 0xFFFFFF) != i ||
                FaRead<uint8_t>(fleet, g_fa.fleetType) != fa::kArmyClass || FaRead<uint32_t>(fleet, g_fa.fleetOwner) != owner)
                continue;
            const uint32_t* ids = FaRead<const uint32_t*>(fleet, g_fa.fleetShips);
            const int ships = FaRead<int32_t>(fleet, g_fa.fleetShipCount);
            bool ours = false;
            for (int k = 0; ids && k < ships && !ours; ++k) {
                uint8_t* ship = FaResolve(g_fa.shipDb, ids[k], g_fa.shipId);
                const uint32_t army = ship ? FaRead<uint32_t>(ship, g_fa.shipArmy) : 0xFFFFFFFF;
                for (int e = 0; e < s.embarkedCount && !ours; ++e)
                    ours = s.embarked[e] == army;
            }
            if (ours)
                FaAddOrder(fleet, FaMergeOrder(anchorId, me));
        }
        FaRemoveGroupKeys(order);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

enum FaGroupWork { kFaNothing, kFaMerge, kFaSplit, kFaFault };

// What the fleet needs: an anchor's group checked, or an automated army fleet about to land split.
FaGroupWork FaGroupWorkSeh(uint32_t id, uint8_t** fleet, uint8_t** order, uint8_t** land, fa::Options* options) {
    __try {
        *fleet = FaResolve(g_fa.fleetDb, id, g_fa.fleetId);
        if (!*fleet)
            return kFaNothing;
        bool automated = false;
        *land = FaLandingOrder(*fleet, &automated);
        *order = FaRead<uint8_t*>(*fleet, g_fa.fleetOrder);
        if (!*order || *reinterpret_cast<uint8_t**>(*order) != g_fa.automateVtbl)
            return kFaNothing;
        *options = FaKeyOptions(*order + g_fa.orderKeys);
        if (options->groupPlanets)
            return kFaMerge;
        return options->armySplit && options->Army() && *land ? kFaSplit : kFaNothing;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return kFaFault;
    }
}

void FaSplitOff(const char* where) {
    g_faSplit = false;
    Log(LogLevel::Error, "fleet_automation", "fault while %s; splitting army fleets off", where);
}

// After each tick (bench_runtime.inl's TurnTickHook).
void FaAfterTurnTick(uint8_t*) {
    if (!g_faSplit)
        return;
    FaGroupScratch& s = g_faGroups;
    FaCollectArmyFleetsSeh(s);
    for (int f = 0; f < s.fleetCount && g_faSplit; ++f) {
        uint8_t *fleet = nullptr, *order = nullptr, *land = nullptr;
        fa::Options options;
        switch (FaGroupWorkSeh(s.fleets[f], &fleet, &order, &land, &options)) {
        case kFaMerge:
            if (!FaMergeGroupSeh(s, fleet, order))
                FaSplitOff("merging a split army fleet");
            break;
        case kFaSplit:
            if (FaReadSplitSeh(s, fleet, land, options) && FaPlanSplit(s) && !FaApplySplitSeh(s, fleet, order, land))
                FaSplitOff("splitting an army fleet");
            break;
        case kFaFault:
            FaSplitOff("reading army fleets");
            break;
        default:
            break;
        }
    }
}

std::string FaReadFile(const std::string& path) {
    std::string text;
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "rb") != 0 || !f)
        return text;
    char buf[4096];
    for (size_t n; (n = fread(buf, 1, sizeof(buf), f)) > 0;)
        text.append(buf, n);
    fclose(f);
    return text;
}

// Documents\Paradox Interactive\Stellaris, where the launcher writes dlc_load.json. The Documents
// folder from the registry (it may be moved, as OneDrive does), else the profile's.
std::string FaUserDirectory() {
    char raw[MAX_PATH] = {}, path[MAX_PATH] = {};
    DWORD size = sizeof(raw);
    if (RegGetValueA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders",
                     "Personal", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, raw,
                     &size) == ERROR_SUCCESS &&
        ExpandEnvironmentStringsA(raw, path, MAX_PATH) - 1 < MAX_PATH && path[0])
        return std::string(path) + "\\Paradox Interactive\\Stellaris";
    DWORD n = GetEnvironmentVariableA("USERPROFILE", path, MAX_PATH);
    return n && n < MAX_PATH ? std::string(path) + "\\Documents\\Paradox Interactive\\Stellaris" : std::string();
}

// The folders of the enabled mods (dlc_load.json, then each descriptor's path); zipped mods have none.
std::vector<std::string> FaModFolders() {
    std::vector<std::string> folders;
    const std::string user = FaUserDirectory();
    if (user.empty())
        return folders;
    for (const std::string& descriptor : fa::ParseEnabledMods(FaReadFile(user + "\\dlc_load.json"))) {
        std::string folder = fa::ParseModPath(FaReadFile(user + "\\" + descriptor));
        if (folder.empty())
            continue;
        if (!(folder.size() > 1 && folder[1] == ':'))
            folder = user + "\\" + folder;
        folders.push_back(folder);
    }
    return folders;
}

// A [fleet_automation] text setting, `fallback` when missing.
std::string FaIniText(HMODULE self, const char* key, const char* fallback) {
    return IniText(self, "fleet_automation", key, fallback);
}

// The lists: the ini's dangerous dig sites and country types per category, then what the enabled
// mods add in sef/dangerous_dig_sites.txt and sef/hostile_types.txt. Returns how many mod files
// added to them.
int FaLoadLists(HMODULE self) {
    if (g_faScience)
        fa::ParseSiteList(FaIniText(self, "dangerous_dig_sites", fa::kDefaultDangerousSites), g_faDangerous);
    if (g_faMilitary) {
        for (int c = 0; c < fa::kCategoryCount; ++c) {
            if (c == fa::kEmpires)
                continue;
            const std::string key = "types_" + std::string(fa::kCategories[c].name);
            fa::AddTypes(g_faTypes, c, FaIniText(self, key.c_str(), fa::kCategories[c].defaultTypes));
        }
    }
    int files = 0;
    for (const std::string& folder : FaModFolders()) {
        if (g_faScience) {
            const std::string text = FaReadFile(folder + "\\sef\\dangerous_dig_sites.txt");
            files += !text.empty();
            fa::ParseSiteList(text, g_faDangerous);
        }
        if (g_faMilitary) {
            const std::string text = FaReadFile(folder + "\\sef\\hostile_types.txt");
            files += !text.empty();
            if (int unknown = fa::AddTypeLines(g_faTypes, text))
                Log(LogLevel::Warn, "fleet_automation", "%s\\sef\\hostile_types.txt: %d line(s) name no category",
                    folder.c_str(), unknown);
        }
    }
    return files;
}

// A number for the multiplayer checksum: the same lists give the same number (FNV-1a, 1..2^31-1).
long g_faListsHash = 0; // for the multiplayer checksum, once installed

long FaListsHash() {
    uint32_t h = 2166136261u;
    auto add = [&h](const std::string& text) {
        for (char c : text)
            h = (h ^ static_cast<uint8_t>(c)) * 16777619u;
    };
    for (const std::string& key : g_faDangerous)
        add(key + ",");
    add("|");
    for (const auto& [type, category] : g_faTypes)
        add(type + "=" + std::to_string(category) + ",");
    return static_cast<long>(h & 0x7FFFFFFF) | 1;
}

void FaAfterTurnTickCb(uint8_t* state, void*) {
    FaAfterTurnTick(state);
}

// ---- Installing ----

void InstallFleetAutomation(HMODULE self, const locate::Image& image) {
    // Off by default: they change results, so they enter the checksum, which turns achievements off.
    g_faScience = IniOn(self, "fleet_automation", "science_options", false);
    g_faMilitary = IniOn(self, "fleet_automation", "military", false);
    g_faArmy = IniOn(self, "fleet_automation", "army", false);
    if (!g_faScience && !g_faMilitary && !g_faArmy) {
        Log(LogLevel::Info, "fleet_automation", "off (science_options=0, military=0, army=0)");
        return;
    }
    if (locate::FindInCode(image, fa::kWriteKeys, 1).empty()) {
        g_faScience = g_faMilitary = g_faArmy = false;
        Log(LogLevel::Info, "fleet_automation", "off: needs Stellaris 4.6.0 or later");
        return;
    }
    g_faPowerPercent = IniInt(self, "fleet_automation", "hostile_power_percent", 150);
    std::string error;
    if (!fa::Locate(image, g_fa, error, g_ai.warDb ? &g_ai : nullptr)) {
        g_faScience = g_faMilitary = g_faArmy = false;
        Log(LogLevel::Warn, "fleet_automation", "%s; off", error.c_str());
        return;
    }
    for (size_t i = 0; i < std::size(fa::kToggles); ++i)
        g_faTooltipKeys[i] = std::string(fa::kToggles[i].key) + "_desc";
    std::string panelError;
    g_faPanelOn = fa::LocatePanel(image, g_fa, g_faPanel, panelError);
    if (!g_faPanelOn)
        Log(LogLevel::Warn, "fleet_automation", "the options panel: %s; every toggle in the settings' list",
            panelError.c_str());

    // The calls go to our functions first; the hooks on whole functions after, so a failure in
    // between leaves only redirected calls that pass everything on.
    auto redirect = [&](uint8_t* call, auto hook, auto& original) {
        original = reinterpret_cast<std::remove_reference_t<decltype(original)>>(locate::RelTarget(call + 1, call + 5));
        if (RedirectCall(call, reinterpret_cast<const void*>(hook)))
            return true;
        Log(LogLevel::Error, "fleet_automation", "could not redirect the call at %llx; off", Rva(call));
        return false;
    };
    if (!redirect(g_fa.buildAutomateCall, &FaBuildAutomateHook, g_faBuildAutomate) ||
        !redirect(g_fa.buildScienceCall, &FaBuildScienceHook, g_faBuildScience) ||
        !redirect(g_fa.surveyCall, &FaSurveyHook, g_faSurvey) ||
        !redirect(g_fa.siteValidCall, &FaSiteValidHook, g_faSiteValid)) {
        g_faScience = g_faMilitary = g_faArmy = false;
        return;
    }
    g_faPopulate = reinterpret_cast<FaPopulateFn>(
        InstallJumpHook(g_fa.populateScience, fa::kPopulateStolenBytes, reinterpret_cast<void*>(&FaPopulateHook)));
    if (!g_faPopulate) {
        g_faScience = g_faMilitary = g_faArmy = false;
        Log(LogLevel::Error, "fleet_automation", "could not hook PopulateScienceAutomation; off");
        return;
    }
    if (g_faMilitary || g_faArmy) {
        g_faIsPotential = reinterpret_cast<FaIsPotentialFn>(g_fa.isPotential);
        g_faCommit = reinterpret_cast<FaCommitFn>(
            InstallJumpHook(g_fa.commit, fa::kCommitStolenBytes, reinterpret_cast<void*>(&FaCommitHook)));
        if (!g_faCommit || !SwapVtableSlot(g_fa.isPotentialSlot, g_fa.isPotential,
                                           reinterpret_cast<void*>(&FaIsPotentialHook))) {
            g_faMilitary = g_faArmy = false; // the commit hook, if it went in, passes everything on
            Log(LogLevel::Error, "fleet_automation",
                "could not hook the automate button or the commit; military and army fleets off");
        }
    }
    // Splitting army fleets works after each tick, through the tick hook of [speed]'s pacing.
    if (g_faArmy && TurnTickHubReady()) {
        g_hubs.SubscribeAfterTurnTick("fleet_automation", &FaAfterTurnTickCb);
        g_faSplit = true;
    }
    const int mods = FaLoadLists(self);
    g_faListsHash = FaListsHash();
    std::string sites;
    for (const std::string& key : g_faDangerous)
        sites += (sites.empty() ? "" : ", ") + key;
    int perCategory[fa::kCategoryCount] = {};
    for (const auto& entry : g_faTypes)
        ++perCategory[entry.second];
    std::string types;
    for (int c = 0; c < fa::kCategoryCount; ++c) {
        if (c != fa::kEmpires)
            types += (types.empty() ? "" : ", ") + std::string(fa::kCategories[c].name) + " " +
                     std::to_string(perCategory[c]);
    }
    Log(LogLevel::Info, "fleet_automation",
        "science ships' options %s, military fleets' automation %s (targets and enemies on the way at %d%% of "
        "their power), army fleets' automation %s (invasion ratio %lld >> %d, splitting between planets %s); %d "
        "file(s) from mods; dangerous dig sites: %s; country types: %s",
        g_faScience ? "on" : "off", g_faMilitary ? "on" : "off", g_faPowerPercent, g_faArmy ? "on" : "off",
        static_cast<long long>(*g_fa.invadeRatio), g_fa.invadeShift,
        g_faSplit ? "on" : (g_faArmy ? "off: the tick hook is not in" : "off"), mods,
        sites.empty() ? "none" : sites.c_str(), g_faMilitary ? types.c_str() : "-");
}
