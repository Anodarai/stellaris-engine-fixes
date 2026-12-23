// Included by dllmain.cpp. The species view's list ([interface] species_search,
// species_keep_scroll and species_fast_list; re/species_list.md): a search box in the title bar
// that keeps the species whose name, or a subspecies' name, contains the text; the list stays where
// it was scrolled to; its refresh runs twice a second instead of every fifth frame, and rows
// scrolled out of sight are no longer clipped and re-stacked on every frame.
// Display only, on the main thread, so none of it is in the multiplayer checksum.

specieslist::Locations g_sl;
using SlUpdateFn = void (*)(uint8_t* imp);
using SlListFn = void (*)(uint8_t* imp, uint32_t expand);
using SlSortFn = void (*)(uint8_t* imp, uint8_t* groups);
using SlItemFn = void (*)(uint8_t* item, const uint8_t* data, const uint8_t* header);
using SlScrollFn = void (*)(uint8_t* list, float value);
SlUpdateFn g_slOrigUpdate = nullptr;
SlListFn g_slOrigList = nullptr;
SlSortFn g_slOrigSort = nullptr;
SlItemFn g_slOrigItem = nullptr;
SlScrollFn g_slOrigHide = nullptr;
using SlReflectFn = void (*)(uint8_t* list, uint8_t* const* rows, int count);
SlReflectFn g_slOrigReflect = nullptr;
void (*g_slOrigUpdateCall)(uint8_t*, uint32_t) = nullptr;
bool g_slSearch = false, g_slKeepScroll = false, g_slFast = false;
bool g_slOff = false; // after a fault: the game's own list again
devstats::Timer g_slUpdateTime, g_slListTime, g_slSortTime, g_slItemTime;
devstats::MainCounter g_slRows = 0, g_slSkipped = 0, g_slRowsHidden = 0, g_slRowsSeen = 0, g_slBoxesHidden = 0, g_slLayouts = 0;
using SlRowFrameFn = void (*)(uint8_t* row, float seconds);
using SlRowScissorFn = void (*)(uint8_t* row, const void* rect);
using SlOverlapFn = void (*)(uint8_t* box, void* mouse);
SlRowFrameFn g_slOrigRowFrame = nullptr;
SlRowScissorFn g_slOrigRowScissor = nullptr;
SlOverlapFn g_slOrigOverlap = nullptr;

constexpr uint32_t kSlNone = 0xFFFFFFFF;
constexpr uint64_t kSlInterval = 500; // ms between ordinary refreshes
constexpr int kSlMaxRows = 100000;
constexpr size_t kSlBoxShow = 0x70, kSlBoxGiveFocus = 0xc0, kSlBoxRemoveFocus = 0xc8, kSlBoxAttach = 0xf0;
constexpr char kSlBoxName[] = "sef_species_search", kSlButtonName[] = "sef_species_search_button";

struct SlView {
    uint8_t *view = nullptr, *root = nullptr, *imp = nullptr;
    uint8_t* box = nullptr;
    GuiControl button;
    bool built = false; // tried, whether or not it worked
    bool clears = false; // the button says Clear
    std::wstring query;
    specieslist::Expansion expansion;
    // The species selected before the search hid it, and the one the game selected instead.
    uint32_t hiddenSelection = kSlNone, standIn = kSlNone;
    bool toTop = false, toSelected = false; // where the next refresh scrolls
    bool settle = false;                    // reopened: the smooth value must follow the kept one
};
SlView g_slView;
specieslist::Pace g_slPace{kSlInterval};
uint32_t g_slExpand = kSlNone; // the species the running refresh was asked to show

template <class T> T& SlAt(uint8_t* object, size_t offset) {
    return *reinterpret_cast<T*>(object + offset);
}

bool SlGuard(void (*body)(void*), void* data) {
    __try {
        body(data);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// Runs `body`; a fault leaves the list to the game from then on.
template <class F> void SlRun(const char* where, F body) {
    if (g_slOff)
        return;
    if (!SlGuard([](void* f) { (*static_cast<F*>(f))(); }, &body)) {
        g_slOff = true;
        Log(LogLevel::Error, "species_list", "fault in %s; the species list is the game's own again", where);
    }
}

uint8_t* SlSpecies(uint32_t id) {
    uint8_t* db = *g_sl.speciesDb;
    const uint32_t slot = id & 0xFFFFFF;
    if (!db || slot >= SlAt<uint32_t>(db, 0x20))
        return nullptr;
    uint8_t* species = *reinterpret_cast<uint8_t**>(SlAt<uint8_t*>(db, 0x18) + 8 + slot * 16ull);
    return species && SlAt<uint32_t>(species, g_sl.speciesId) == id ? species : nullptr;
}
uint32_t SlBase(uint32_t id) {
    uint8_t* species = SlSpecies(id);
    uint8_t* base = species ? reinterpret_cast<uint8_t* (*)(uint8_t*)>(g_sl.baseSpecies)(species) : nullptr;
    return base ? SlAt<uint32_t>(base, g_sl.speciesId) : kSlNone;
}
int SlRows(uint8_t* imp, uint8_t**& rows) {
    rows = SlAt<uint8_t**>(imp, g_sl.items);
    const int count = SlAt<int>(imp, g_sl.itemCount);
    return rows && count > 0 && count <= kSlMaxRows ? count : 0;
}
float SlScroll(uint8_t* list) {
    uint8_t* bar = SlAt<uint8_t*>(list, g_sl.scrollbar);
    return bar ? uinavigation::Method<float (*)(uint8_t*)>(bar + g_sl.scrollValue, 0x20)(bar + g_sl.scrollValue) : 0.0f;
}
void SlSetScroll(uint8_t* list, float value) {
    reinterpret_cast<SlScrollFn>(g_sl.setScroll)(list, value);
}

// ---------------------------------------------------------------------------
// The search

bool SlNameMatches(uint8_t* species) {
    for (size_t offset : {specieslist::kSpeciesName, specieslist::kSpeciesNamePlural}) {
        game::String text{};
        text.cap = 0xF;
        reinterpret_cast<game::String* (*)(uint8_t*, game::String*)>(g_str.buildString)(species + offset, &text);
        const bool match = specieslist::Matches(g_slView.query, {text.data(), text.size});
        FreeGameString(text);
        if (match)
            return true;
    }
    return false;
}

void SlSetBoxText(const char* text) {
    if (!g_slView.box)
        return;
    reinterpret_cast<void (*)(uint8_t*, const char*)>(g_sl.setString)(g_slView.box + textselect::kBoxBuffer, text);
    reinterpret_cast<void (*)(uint8_t*)>(g_sl.updateSprite)(g_slView.box);
}

void SlSetQuery(std::wstring query) {
    g_slView.query = std::move(query);
    const bool searching = !g_slView.query.empty();
    g_slView.expansion.Changed(searching);
    g_slView.toTop = searching;
    g_slView.toSelected = !searching;
}

// Empties the groups the search leaves out: the refresh skips a group without species.
void SlFilter(uint8_t* groups) {
    uint8_t* data = SlAt<uint8_t*>(groups, specieslist::kArrayData);
    const int count = SlAt<int>(groups, specieslist::kArrayCount);
    if (g_slView.query.empty() || !data || count <= 0 || count > kSlMaxRows)
        return;
    std::vector<int*> hidden;
    for (int i = 0; i < count; ++i) {
        uint8_t* group = data + i * specieslist::kGroupSize;
        uint8_t* rows = SlAt<uint8_t*>(group, specieslist::kArrayData);
        int& size = SlAt<int>(group, specieslist::kArrayCount);
        bool match = false, wanted = false;
        for (int j = 0; j < size && rows; ++j) {
            const uint32_t id = SlAt<uint32_t>(rows, j * specieslist::kRowSize);
            wanted |= g_slExpand != kSlNone && id == g_slExpand;
            uint8_t* species = match ? nullptr : SlSpecies(id);
            match |= species && SlNameMatches(species);
        }
        if (match || size <= 0)
            continue;
        if (wanted) { // the game wants to show this species: the search gives way
            SlSetBoxText("");
            SlSetQuery({});
            return;
        }
        hidden.push_back(&size);
    }
    for (int* size : hidden)
        *size = 0;
}

void SlSortHook(uint8_t* imp, uint8_t* groups) {
    const LONGLONG start = devstats::Ticks();
    g_slOrigSort(imp, groups);
    if (g_slSearch && imp == g_slView.imp)
        SlRun("the species search", [&] { SlFilter(groups); });
    g_slSortTime.AddSince(start);
}

// ---------------------------------------------------------------------------
// The refresh

struct SlBefore {
    uint32_t species = kSlNone, base = kSlNone;
    float scroll = 0;
};

void SlRememberOpen(uint8_t* imp) {
    if (g_slView.expansion.Searching() || g_slView.expansion.Pending())
        return;
    uint8_t** rows;
    std::set<uint32_t> open;
    for (int i = 0, n = SlRows(imp, rows); i < n; ++i)
        if (SlAt<uint8_t>(rows[i], g_sl.header) && SlAt<int>(rows[i], g_sl.open) == 1)
            open.insert(SlBase(SlAt<uint32_t>(rows[i], g_sl.species)));
    g_slView.expansion.Remember(open);
}

// Opens or closes the groups as the changed search asks; whether any changed.
bool SlExpand(uint8_t* imp, uint32_t selected) {
    uint8_t** rows;
    bool changed = false;
    for (int i = 0, n = SlRows(imp, rows); i < n; ++i) {
        if (!SlAt<uint8_t>(rows[i], g_sl.header) || SlAt<int>(rows[i], g_sl.variants) < 2)
            continue;
        const int open = g_slView.expansion.ShouldOpen(SlBase(SlAt<uint32_t>(rows[i], g_sl.species)), selected);
        changed |= SlAt<int>(rows[i], g_sl.open) != open;
        SlAt<int>(rows[i], g_sl.open) = open;
    }
    g_slView.expansion.Applied();
    return changed;
}

// The row of `species`, else its group's.
uint8_t* SlFindRow(uint8_t* imp, uint32_t species, uint32_t base) {
    uint8_t** rows;
    const int n = SlRows(imp, rows);
    for (int i = 0; i < n; ++i)
        if (SlAt<uint32_t>(rows[i], g_sl.species) == species)
            return rows[i];
    for (int i = 0; i < n; ++i)
        if (SlAt<uint8_t>(rows[i], g_sl.header) && SlBase(SlAt<uint32_t>(rows[i], g_sl.species)) == base)
            return rows[i];
    return nullptr;
}

void SlAfter(uint8_t* imp, SlBefore before) {
    SlView& v = g_slView;
    if (v.hiddenSelection != kSlNone && before.species != v.standIn) {
        v.hiddenSelection = kSlNone; // the player has picked another one
    } else if (v.hiddenSelection != kSlNone && !v.expansion.Searching()) {
        before.species = v.hiddenSelection;
        before.base = SlBase(v.hiddenSelection);
        v.hiddenSelection = kSlNone;
    }
    uint8_t* list = SlAt<uint8_t*>(imp, g_sl.listbox);
    if (g_slView.expansion.Pending() && SlExpand(imp, before.base))
        g_slOrigList(imp, kSlNone);
    // The game selects the first row, and scrolls to it, when the selected one is gone.
    uint8_t* selected = SlAt<uint8_t*>(imp, g_sl.selected);
    const bool lost = selected && before.species != kSlNone && SlAt<uint32_t>(selected, g_sl.species) != before.species;
    if (lost) {
        uint8_t* row = SlFindRow(imp, before.species, before.base);
        if (row && row != selected)
            uinavigation::Method<void (*)(uint8_t*, uint8_t*)>(imp + specieslist::kListener, 8)(
                imp + specieslist::kListener, row);
        selected = SlAt<uint8_t*>(imp, g_sl.selected);
    }
    if (v.expansion.Searching() && before.species != kSlNone) {
        const uint32_t now = selected ? SlAt<uint32_t>(selected, g_sl.species) : kSlNone;
        if (now != before.species) {
            if (v.hiddenSelection == kSlNone)
                v.hiddenSelection = before.species;
            v.standIn = now;
        }
    }
    if (g_slView.toTop)
        SlSetScroll(list, 0.0f);
    else if (g_slView.toSelected && selected)
        reinterpret_cast<void (*)(uint8_t*, uint8_t*)>(g_sl.scrollToItem)(list, selected);
    else if (lost && g_slKeepScroll)
        SlSetScroll(list, before.scroll);
    g_slView.toTop = g_slView.toSelected = false;
    if (g_slSearch)
        SlRememberOpen(imp);
}

void SlListHook(uint8_t* imp, uint32_t expand) {
    const LONGLONG start = devstats::Ticks();
    const bool ours = !g_slOff && imp == g_slView.imp;
    SlBefore before;
    if (ours)
        SlRun("the species list", [&] {
            uint8_t* list = SlAt<uint8_t*>(imp, g_sl.listbox);
            before.scroll = list ? SlScroll(list) : 0.0f;
            if (uint8_t* row = SlAt<uint8_t*>(imp, g_sl.selected)) {
                before.species = SlAt<uint32_t>(row, g_sl.species);
                before.base = SlBase(before.species);
            }
        });
    g_slExpand = expand;
    g_slOrigList(imp, expand);
    g_slExpand = kSlNone;
    if (ours)
        SlRun("the species list", [&] { SlAfter(imp, before); });
    g_slListTime.AddSince(start);
}

// ReflectContents lays the whole list out again for every row it deletes and once at the end, so
// closing 700 rows took a second. The last time is enough: until then the list has a copy of its
// vftable whose UpdateGraphics does nothing.
void SlNoLayout(uint8_t*) { ++g_slLayouts; }

void SlReflectHook(uint8_t* list, uint8_t* const* rows, int count) {
    using namespace specieslist;
    constexpr size_t kSlots = 0x200 / sizeof(uintptr_t);
    static uintptr_t copy[kSlots];
    uintptr_t* const vtable = list ? SlAt<uintptr_t*>(list, 0) : nullptr;
    const bool batch = g_slFast && !g_slOff && vtable && vtable != copy &&
                       starbasetemplates::CopyMemoryChecked(copy, vtable, sizeof(copy)) &&
                       locate::MatchAt(reinterpret_cast<uint8_t*>(copy[kListUpdateGraphics / 8]),
                                       locate::Parse(kUpdateGraphics));
    if (batch) {
        copy[kListUpdateGraphics / 8] = reinterpret_cast<uintptr_t>(&SlNoLayout);
        SlAt<uintptr_t*>(list, 0) = copy;
    }
    g_slOrigReflect(list, rows, count);
    if (batch) {
        SlAt<uintptr_t*>(list, 0) = vtable;
        uinavigation::Method<void (*)(uint8_t*)>(list, kListUpdateGraphics)(list);
    }
}

void SlItemHook(uint8_t* item, const uint8_t* data, const uint8_t* header) {
    const LONGLONG start = devstats::Ticks();
    g_slOrigItem(item, data, header);
    ++g_slRows;
    g_slItemTime.AddSince(start);
}

// Update's own refresh. Anything the player does asks for one with the mode set, and that runs.
void SlUpdateCallHook(uint8_t* imp, uint32_t expand) {
    const uint64_t now = GetTickCount64();
    if (g_slFast && !g_slOff && SlAt<int>(imp, g_sl.mode) == 0 && !g_slPace.Due(now)) {
        ++g_slSkipped;
        return;
    }
    g_slPace.Ran(now);
    g_slOrigUpdateCall(imp, expand);
}

// ---------------------------------------------------------------------------
// Rows out of sight. The game hides their windows (CSpeciesItem::PerFrameUpdate) but still clips
// them, compares each of their parts with the object under the mouse and re-attaches every trait
// icon on every frame: with 800 rows, more than half of the main thread.

bool SlRowHidden(uint8_t* row) {
    uint8_t* window = SlAt<uint8_t*>(row, specieslist::kRowWindow);
    return window && !SlAt<uint8_t>(window, specieslist::kWindowShown);
}

// A row that is hidden and stays so needs only its smooth movement. Anything else is the game's.
void SlRowFrameHook(uint8_t* row, float seconds) {
    using namespace specieslist;
    if (!SlRowHidden(row)) {
        ++g_slRowsSeen;
        g_slOrigRowFrame(row, seconds);
        return;
    }
    using PointFn = uinavigation::Point* (*)(uint8_t*, uinavigation::Point*);
    reinterpret_cast<SlRowFrameFn>(g_sl.rowFrameBase)(row, seconds);
    uinavigation::Point out{};
    const int top = uinavigation::Method<PointFn>(row, kRowPosition)(row, &out)->y;
    const int bottom = uinavigation::Method<PointFn>(row, kRowGetSize)(row, &out)->y + top;
    if (bottom < 0 || top > SlAt<int>(SlAt<uint8_t*>(row, kRowList), kListHeight)) {
        ++g_slRowsHidden;
        return;
    }
    g_slOrigRowFrame(row, 0.0f); // comes into sight; it has moved already
}

// PerFrameUpdate shows a row before the list clips its rows, so one that appears is clipped at once.
void SlRowScissorHook(uint8_t* row, const void* rect) {
    if (!SlRowHidden(row))
        g_slOrigRowScissor(row, rect);
}

// Any window's box of overlapping icons: re-stacking them matters only where they are drawn.
void SlOverlapHook(uint8_t* box, void* mouse) {
    uint8_t* origo = SlAt<uint8_t*>(box, g_sl.overlapOrigo);
    if (origo && !reinterpret_cast<bool (*)(uint8_t*)>(g_sl.rendered)(origo)) {
        ++g_slBoxesHidden;
        return;
    }
    g_slOrigOverlap(box, mouse);
}

// ---------------------------------------------------------------------------
// The search box

void SlButtonClick(GuiControl*, const void*) {
    SlRun("the species search button", [] {
        if (!g_slView.box)
            return;
        if (g_slView.clears)
            SlSetBoxText(""); // the next frame sees it
        uinavigation::Method<void (*)(uint8_t*)>(g_slView.box, kSlBoxGiveFocus)(g_slView.box);
    });
}
const GuiControl::Callback kSlButtonObserver[] = {
    GuiControlIgnore, SlButtonClick, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore};

// An edit box of the game's `console_edit` type in the window's title bar, added the way
// CContainerWindowType::CreateEditBox adds the boxes a window's own file lists.
uint8_t* SlCreateBox(uint8_t* root, uinavigation::Point window, const starbasetemplates::PanelRect& rect) {
    using namespace uinavigation;
    auto* gui = Field<uint8_t*>(root, 0xb10);
    auto* windowType = Field<uint8_t*>(root, 0xb18);
    auto* workspace = Field<uint8_t*>(root, 0xb58);
    auto* type = gui && windowType && workspace ? GuiType(gui + 0x110, "console_edit") : nullptr;
    if (!type)
        return nullptr;
    constexpr size_t kText = 0x1d0, kPosition = 0x204, kSize = 0x20c, kOrientation = 0x214;
    // The type is the console's: it gets our place and an empty text only while the box is made.
    const auto text = Field<game::String>(type, kText);
    const auto position = Field<Point>(type, kPosition), size = Field<Point>(type, kSize);
    const int orientation = Field<int>(type, kOrientation);
    Field<game::String>(type, kText) = Text("");
    Field<Point>(type, kPosition) = {rect.x, rect.y};
    Field<Point>(type, kSize) = {rect.w, rect.h};
    Field<int>(type, kOrientation) = 0; // upper left
    using Instantiate = uint8_t* (*)(uint8_t*, uint8_t*, uint8_t*, uint8_t*, Point);
    auto* box = reinterpret_cast<Instantiate>(g_sl.instantiate)(type, Field<uint8_t*>(windowType, 0x5b0), gui,
                                                                workspace, window);
    Field<game::String>(type, kText) = text;
    Field<Point>(type, kPosition) = position;
    Field<Point>(type, kSize) = size;
    Field<int>(type, kOrientation) = orientation;
    if (!box)
        return nullptr;
    Method<PointerMethod>(gui, 0x98)(gui, box);
    Method<PointerMethod>(box, kSlBoxAttach)(box, workspace);
    Method<PointerMethod>(box, guislots::Slot(guislots::kSetTooltipHandler))(
        box, Method<PtrMethod>(root + 0x38, guislots::Slot(guislots::kGetTooltipHandler))(root + 0x38));
    auto key = Text(kSlBoxName);
    for (size_t offset : {size_t(0x750), size_t(0x630)}) // the window's edit boxes, and its objects by priority
        reinterpret_cast<void (*)(uint8_t*, int, uint8_t* const*)>(g_navigation.locations.insertButton)(
            root + offset, Field<int>(root + offset, 0x14), &box);
    reinterpret_cast<void (*)(uint8_t*, int, const game::String*)>(g_navigation.locations.insertButtonName)(
        root + 0x768, Field<int>(root + 0x768, 0x14), &key);
    Method<void (*)(uint8_t*)>(box, kSlBoxShow)(box);
    return box;
}

void SlBuild() {
    using namespace uinavigation;
    SlView& v = g_slView;
    v.built = true;
    Point window{};
    g_guiWindowGetSize(v.root, &window);
    auto* gui = Field<uint8_t*>(v.root, 0xb10);
    // A plain text button of this window, the same in UI Overhaul Dynamic: "Modify Template".
    auto* type = gui ? Field<uint8_t*>(v.root, 0xb18) : nullptr;
    for (const char* name : {"topbar_species_tab", "selected_species", "modify_button"})
        type = type ? GuiType(type + 0x2d0, name) : nullptr;
    constexpr starbasetemplates::PanelRect box{560, 6, 300, 28};
    constexpr int kButtonX = 866, kButtonMiddle = 20, kButtonWidth = 200, kCloseWidth = 60;
    if (window.x < kButtonX + kButtonWidth + kCloseWidth || !FleetButtonType(type)) {
        Log(LogLevel::Warn, "species_list", "no room for the search box in this layout (%d wide)", window.x);
        return;
    }
    v.box = SlCreateBox(v.root, window, box);
    if (!v.box || !GuiCreateButton(type, v.root, window, {}, kSlButtonName, "Search", v.button, v.view, v.root,
                                   0, nullptr, 0, kSlButtonObserver)) {
        Log(LogLevel::Warn, "species_list", "could not add the search box");
        return;
    }
    Point size{157, 34};
    GuiButtonMeasureSize(v.button.button, size); // its picture has one size
    GuiButtonPlace(v.button.button, {kButtonX, kButtonMiddle - size.y / 2, size.x, size.y});
    GuiButtonShow(v.button.button, true); // the window may be open already
    Log(LogLevel::Debug, "species_list", "search box added (window %dx%d)", window.x, window.y);
}

// The species view is the one whose first tab's Update is the located one.
void SlReloadCb(uint8_t* view, bool result, void*) {
    if (view == g_slView.view)
        g_slView = {}; // its old window is gone
    if (!result)
        return;
    uint8_t* tab = nullptr;
    uintptr_t* vtable = nullptr;
    uintptr_t update = 0;
    if (!starbasetemplates::CopyMemoryChecked(&tab, view + 0xa0, sizeof(tab)) || !tab ||
        !starbasetemplates::CopyMemoryChecked(&vtable, tab, sizeof(vtable)) || !vtable ||
        !starbasetemplates::CopyMemoryChecked(&update, vtable + 3, sizeof(update)) || update != reinterpret_cast<uintptr_t>(g_sl.update))
        return;
    g_slView = {};
    g_slView.view = view;
    g_slView.imp = tab;
    g_slView.root = uinavigation::Field<uint8_t*>(view, 0x78);
}

void SlPoll() {
    SlView& v = g_slView;
    if (!v.built && v.root)
        SlBuild();
    if (!v.box)
        return;
    uint8_t* buffer = TextBuffer(v.box) + 0x38;
    const size_t length = SlAt<size_t>(buffer, 0x10), capacity = SlAt<size_t>(buffer, 0x18);
    if (length > 1000)
        return;
    const auto* text = capacity > 3 ? SlAt<const uint32_t*>(buffer, 0) : reinterpret_cast<const uint32_t*>(buffer);
    std::wstring query = specieslist::Query(text, length);
    if (query != v.query) {
        SlSetQuery(std::move(query));
        SlAt<int>(v.imp, g_sl.mode) = 1; // refresh now
    }
    if (v.button.button && v.clears != (length != 0)) {
        v.clears = length != 0;
        GuiButtonText(v.button.button, v.clears ? "Clear" : "Search");
    }
}

void SlUpdateHook(uint8_t* imp) {
    const LONGLONG start = devstats::Ticks();
    const bool ours = imp == g_slView.imp;
    if (ours && g_slSearch)
        SlRun("the species search box", SlPoll);
    g_slOrigUpdate(imp);
    if (ours && g_slView.settle)
        SlRun("the species list's scroll", [&] {
            g_slView.settle = false;
            uint8_t* list = SlAt<uint8_t*>(imp, g_sl.listbox);
            SlAt<float>(list, g_sl.sluggish) = SlScroll(list);
        });
    g_slUpdateTime.AddSince(start);
}

// OnHide's SetScrollbarValue(list, 0). The game then also zeroes the value the rows follow.
void SlHideHook(uint8_t* list, float value) {
    SlRun("closing the species view", [] {
        if (uint8_t* box = g_slView.box; box && SlAt<uint8_t>(box, textselect::kBoxFocus))
            uinavigation::Method<void (*)(uint8_t*)>(box, kSlBoxRemoveFocus)(box);
    });
    if (g_slKeepScroll && !g_slOff && g_slView.imp && SlAt<uint8_t*>(g_slView.imp, g_sl.listbox) == list)
        g_slView.settle = true;
    else
        g_slOrigHide(list, value);
}

void LogSpeciesListStats() {
#ifdef SEF_DEV_STATS
    const auto update = g_slUpdateTime.Take(), list = g_slListTime.Take(), sort = g_slSortTime.Take(),
               item = g_slItemTime.Take();
    if (!update.calls)
        return;
    Log(LogLevel::Stats, "species_list",
        "frames=%llu avg_us=%.0f max_us=%.0f refreshes=%llu avg_us=%.0f max_us=%.0f total_ms=%.1f sort_ms=%.1f "
        "rows=%llu rows_ms=%.1f row_us=%.0f skipped=%llu frame_rows=%llu/%llu hidden boxes=%llu layouts saved=%llu",
        update.calls, update.AvgUs(), update.maxUs, list.calls, list.AvgUs(), list.maxUs, list.ms, sort.ms,
        static_cast<unsigned long long>(g_slRows), item.ms, item.AvgUs(), static_cast<unsigned long long>(g_slSkipped),
        static_cast<unsigned long long>(g_slRowsHidden), static_cast<unsigned long long>(g_slRowsHidden + g_slRowsSeen),
        static_cast<unsigned long long>(g_slBoxesHidden), static_cast<unsigned long long>(g_slLayouts));
    g_slLayouts = g_slRows = g_slSkipped = g_slRowsHidden = g_slRowsSeen = g_slBoxesHidden = 0;
#endif
}

void InstallSpeciesList(HMODULE self, const locate::Image& img) {
    const bool search = IniOnLogged(self, "interface", "species_search", true, "species_list");
    const bool keep = IniOnLogged(self, "interface", "species_keep_scroll", true, "species_list");
    const bool fast = IniOnLogged(self, "interface", "species_fast_list", true, "species_list");
    if (!search && !keep && !fast && !devstats::kOn)
        return;
    std::string error;
    if (!specieslist::Locate(img, g_sl, error) || !EnsureGuiReloadHub(img, &error) || !EnsureGuiWidgets(img, error)) {
        Log(LogLevel::Error, "species_list", "%s; the species list stays as it is", error.c_str());
        return;
    }
    const auto hook = [](auto* f) { return reinterpret_cast<void*>(f); };
    const auto next = [](auto** f) { return reinterpret_cast<void**>(f); };
    const uint32_t gid = g_hooks.BeginGroup("species_list");
    bool ok = RegisterJumpHook("species_list", g_sl.update, specieslist::kUpdateStolen, hook(&SlUpdateHook),
                               next(&g_slOrigUpdate), hooks::Role::Around, hooks::kFlagNone, 0, gid) &&
              RegisterJumpHook("species_list", g_sl.list, specieslist::kListStolen, hook(&SlListHook),
                               next(&g_slOrigList), hooks::Role::Around, hooks::kFlagNone, 0, gid) &&
              RegisterCallHook("species_list", g_sl.updateCall, hook(&SlUpdateCallHook), next(&g_slOrigUpdateCall),
                               hooks::Role::Filter, hooks::kFlagNone, 0, gid) &&
              RegisterCallHook("species_list", g_sl.sortCall, hook(&SlSortHook), next(&g_slOrigSort),
                               hooks::Role::Around, hooks::kFlagNone, 0, gid) &&
              RegisterCallHook("species_list", g_sl.hideCall, hook(&SlHideHook), next(&g_slOrigHide),
                               hooks::Role::Around, hooks::kFlagNone, 0, gid);
    if (ok && devstats::kOn)
        ok = RegisterJumpHook("species_list", g_sl.updateItem, specieslist::kUpdateItemStolen, hook(&SlItemHook),
                              next(&g_slOrigItem), hooks::Role::Probe, hooks::kFlagNone, 0, gid);
    if (ok && fast)
        ok = RegisterCallHook("species_list", g_sl.reflectCall, hook(&SlReflectHook), next(&g_slOrigReflect),
                              hooks::Role::Around, hooks::kFlagNone, 0, gid) &&
             RegisterVtableHook("species_list", g_sl.rowFrameSlot, g_sl.rowFrame, hook(&SlRowFrameHook),
                                next(&g_slOrigRowFrame), hooks::Role::Filter, hooks::kFlagNone, 0, gid) &&
             RegisterVtableHook("species_list", g_sl.rowScissorSlot, g_sl.rowScissor, hook(&SlRowScissorHook),
                                next(&g_slOrigRowScissor), hooks::Role::Filter, hooks::kFlagNone, 0, gid) &&
             RegisterJumpHook("species_list", g_sl.overlap, specieslist::kOverlapStolen, hook(&SlOverlapHook),
                              next(&g_slOrigOverlap), hooks::Role::Filter, hooks::kFlagNone, 0, gid);
    if (!ok) {
        g_hooks.AbortGroup(gid);
        Log(LogLevel::Error, "species_list", "could not hook the species list; it stays as it is");
        return;
    }
    g_slSearch = search && g_guiWindowGetSize && g_str.buildString;
    g_slKeepScroll = keep;
    g_slFast = fast;
    g_hubs.SubscribeGuiReload("species_list", &SlReloadCb);
    Log(LogLevel::Info, "species_list", "refresh +%llX, search %s, scroll %s, refresh every %s", Rva(g_sl.list),
        g_slSearch ? "on" : "off", keep ? "kept" : "reset", fast ? "0.5 s" : "fifth frame");
}
