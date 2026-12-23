// Shared native GUI primitives for interface features that add buttons, labels or text-input
// dialogs (starbase_templates, starbase_autoupgrade, shipyard_reinforce_toggle, ship_design_library).
// Included by dllmain.cpp inside its anonymous namespace, after interface_runtime.inl and before
// starbasetemplates_runtime.inl and shipdesignlibrary_runtime.inl.

struct GuiControl {
    using Callback = void (*)(GuiControl*, const void*);
    const Callback* vtable = nullptr;
    uint8_t* view = nullptr;
    uint8_t* root = nullptr;
    uint8_t* button = nullptr;
    int action = 0;
};
using StarbaseControl = GuiControl;

void GuiControlIgnore(GuiControl*, const void*) {
}
// An observer that absorbs clicks and does nothing (used for panel backdrops).
const GuiControl::Callback kGuiInertObserver[] = {
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore,
    GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore, GuiControlIgnore};

// Located native GUI methods and dialog hooks, initialized on demand by EnsureGui*().
bool g_guiWidgetsReady = false;
uint8_t* g_guiButtonText = nullptr;    // CButtonStandard::SetText
uint8_t* g_guiButtonSize = nullptr;    // CButtonStandard::SetSize
uint8_t* g_guiButtonMoveTo = nullptr;  // CButtonStandard::MoveTo (verified with kButtonCentre)
void (*g_guiTextChange)(uint8_t*, const char*) = nullptr;
uinavigation::Point* (*g_guiWindowGetSize)(uint8_t*, uinavigation::Point*) = nullptr;

bool g_guiDialogReady = false;
uishortcuts::TradeLocations g_guiDialogUi;
TradeUiAction g_guiDialogAcceptOriginal = nullptr;
TradeUiDestroy g_guiDialogDestroyOriginal = nullptr;

struct GuiTextDialogSlot {
    uint8_t* dialog = nullptr;
    std::string error;
    void (*onDestroy)() = nullptr;
};
GuiTextDialogSlot g_starbaseTextDialog;
GuiTextDialogSlot g_designTextDialog;

bool g_guiSelectionReady = false;

void ResetGuiHelpers() {
    g_guiWidgetsReady = false;
    g_guiButtonText = nullptr;
    g_guiButtonSize = nullptr;
    g_guiButtonMoveTo = nullptr;
    g_guiTextChange = nullptr;
    g_guiWindowGetSize = nullptr;
    g_guiDialogReady = false;
    g_guiDialogUi = {};
    g_guiDialogAcceptOriginal = nullptr;
    g_guiDialogDestroyOriginal = nullptr;
    g_starbaseTextDialog = {};
    g_designTextDialog = {};
    g_guiSelectionReady = false;
}

bool GuiAnyTextDialogOpen() {
    return g_starbaseTextDialog.dialog != nullptr || g_designTextDialog.dialog != nullptr;
}

void GuiDialogAcceptHook(uint8_t* dialog) {
    g_guiDialogAcceptOriginal(dialog);
    // A refused input keeps the dialog open with the reason as its title.
    const std::string* error = dialog == g_starbaseTextDialog.dialog ? &g_starbaseTextDialog.error
                               : dialog == g_designTextDialog.dialog ? &g_designTextDialog.error
                                                                     : nullptr;
    if (error && !error->empty()) {
        dialog[g_guiDialogUi.dialogFinishedOffset] = false;
        auto title = uinavigation::Text(*error);
        reinterpret_cast<TradeDialogSetTitle>(g_guiDialogUi.setTitle)(dialog, &title);
    }
}

void* GuiDialogDestroyHook(void* dialog, unsigned flags) {
    for (GuiTextDialogSlot* slot : {&g_starbaseTextDialog, &g_designTextDialog}) {
        if (dialog == slot->dialog) {
            slot->dialog = nullptr;
            if (slot->onDestroy)
                slot->onDestroy();
        }
    }
    return g_guiDialogDestroyOriginal(dialog, flags);
}

bool GuiOpenTextDialog(GuiTextDialogSlot& slot, const std::string& titleText, const std::string& initialText,
                       const TextDialogTarget& target) {
    if (GuiAnyTextDialogOpen() || !g_guiDialogReady)
        return false;
    auto* memory = reinterpret_cast<void* (*)(size_t)>(g_guiDialogUi.allocate)(g_guiDialogUi.dialogSize);
    if (!memory)
        return false;
    TextDialogScratch callback;
    auto title = uinavigation::Text(titleText);
    auto initial = uinavigation::Text(initialText);
    slot.error.clear();
    slot.dialog = reinterpret_cast<uint8_t* (*)(void*, const game::String*, const game::String*, const void*)>(
        g_guiDialogUi.dialogConstructor)(memory, &title, &initial,
                                         TextDialogArg(target, g_guiDialogUi.stdFunction, callback));
    reinterpret_cast<int (*)(void*, void*)>(g_guiDialogUi.addUpdateable)(*g_guiDialogUi.idler, slot.dialog);
    return slot.dialog != nullptr;
}

// Replaces a game CString's text using the game's operator new (freed by g_str.gameFree).
void GuiSetGameString(game::String* s, const std::string& text, uint8_t* allocateFn = nullptr) {
    uint8_t* allocator = allocateFn ? allocateFn : g_guiDialogUi.allocate;
    FreeGameString(*s);
    if (text.size() > 0xF) {
        if (!allocator)
            return;
        auto* buffer = static_cast<char*>(reinterpret_cast<void* (*)(size_t)>(allocator)(text.size() + 1));
        if (!buffer)
            return;
        s->ptr = buffer;
        s->cap = text.size();
    }
    memcpy(s->cap > 0xF ? s->ptr : s->buf, text.c_str(), text.size() + 1);
    s->size = text.size();
}

void GuiButtonText(uint8_t* button, const std::string& value) {
    auto text = uinavigation::Text(value);
    reinterpret_cast<void (*)(uint8_t*, const game::String*, void*)>(g_guiButtonText)(button, &text, nullptr);
}

void GuiButtonShow(uint8_t* button, bool shown) {
    if (button)
        uinavigation::Method<void (*)(uint8_t*)>(button, shown ? starbasetemplates::kButtonShowSlot
                                                               : starbasetemplates::kButtonHideSlot)(button);
}

// The button's sprite size (CButtonStandard::GetSize), once its vftable slot is the expected code.
bool GuiButtonMeasureSize(uint8_t* button, uinavigation::Point& size, int limit = 256) {
    using namespace starbasetemplates;
    auto* code = reinterpret_cast<const uint8_t*>(
        uinavigation::Field<uintptr_t*>(button, 0)[guislots::Slot(kButtonGetSizeSlot) / 8]);
    uint8_t bytes[sizeof(kButtonGetSizeCode)];
    if (!CopyMemoryChecked(bytes, code, sizeof(bytes)) || memcmp(bytes, kButtonGetSizeCode, sizeof(bytes)) != 0)
        return false;
    reinterpret_cast<uinavigation::Point* (*)(uint8_t*, uinavigation::Point*)>(code)(button, &size);
    return size.x > 0 && size.y > 0 && size.x <= limit && size.y <= limit;
}

// Puts the button's top-left corner at rect, whatever the cloned type's orientation and
// centerPosition say (UI mods centre it: UI Overhaul Dynamic's retrofit is 180x64, centred).
// Resize first, because MoveTo centres on the sprite's current size.
void GuiButtonPlace(uint8_t* button, const starbasetemplates::PanelRect& rect) {
    using namespace uinavigation;
    using namespace starbasetemplates;
    const Point size{rect.w, rect.h};
    reinterpret_cast<void (*)(uint8_t*, const Point*)>(g_guiButtonSize)(button, &size);
    Point position{rect.x, rect.y};
    // Only a CButtonStandard has these fields; its MoveTo is the one the patterns checked.
    if (g_guiButtonMoveTo && Field<uintptr_t*>(button, 0)[guislots::Slot(kButtonMoveToSlot) / 8] ==
                                 reinterpret_cast<uintptr_t>(g_guiButtonMoveTo)) {
        Field<int>(button, kButtonOrientation) = 0; // relative to the parent's upper left
        auto* type = Field<uint8_t*>(button, kButtonType);
        if (type && Field<uint8_t>(type, kButtonTypeCentred)) {
            position.x += rect.w / 2;
            position.y += rect.h / 2;
        }
    }
    Field<Point>(button, kButtonBasePosition) = position; // SetWindowSize moves back to this
    Method<void (*)(uint8_t*, Point)>(button, guislots::Slot(kButtonMoveToSlot))(button, position);
}

// The button called `name` among the container window's own buttons, or nullptr.
uint8_t* GuiWindowButton(uint8_t* window, std::string_view name) {
    using namespace uinavigation;
    auto* names = Field<game::String*>(window + 0x678, 8);
    auto* buttons = Field<uint8_t**>(window + 0x660, 8);
    const int count = Field<int>(window + 0x678, 0x14);
    if (!names || !buttons || count < 0 || count > 4096 || count != Field<int>(window + 0x660, 0x14))
        return nullptr;
    for (int i = 0; i < count; ++i)
        if (std::string_view(names[i].data(), names[i].size) == name)
            return buttons[i];
    return nullptr;
}

// Clones `type` (a standard button) into the container window `parent`, as the game's own
// GUI loader does, and routes its clicks to `control`. An empty `rect` keeps the type's own
// position, orientation and size. `name` must have static storage.
// CButtonStandard's constructor makes the text object only for a type that names a font; a button of
// another type stays blank whatever SetText gets. This lends such a type (CButtonType::_Font) the
// font name of `from` while buttons are made of it.
class GuiLendFont {
  public:
    GuiLendFont(uint8_t* type, const uint8_t* from) {
        if (!type || !from || type == from)
            return;
        const auto& own = *reinterpret_cast<const game::String*>(type + kFont);
        const auto& lent = *reinterpret_cast<const game::String*>(from + kFont);
        if (own.size != 0 || own.cap != 0xF || lent.size == 0 || lent.size > 63 || lent.cap < lent.size || lent.cap > 255)
            return;
        for (size_t i = 0; i < lent.size; ++i)
            if (lent.data()[i] <= ' ' || lent.data()[i] > '~')
                return;
        type_ = type;
        memcpy(saved_, type + kFont, sizeof(saved_));
        memcpy(type + kFont, from + kFont, sizeof(saved_)); // only read meanwhile
    }
    ~GuiLendFont() {
        if (type_)
            memcpy(type_ + kFont, saved_, sizeof(saved_));
    }
    GuiLendFont(const GuiLendFont&) = delete;
    GuiLendFont& operator=(const GuiLendFont&) = delete;

  private:
    static constexpr size_t kFont = 0x1d0;
    uint8_t* type_ = nullptr;
    uint8_t saved_[sizeof(game::String)];
};

uint8_t* GuiCreateButton(uint8_t* type, uint8_t* parent, uinavigation::Point window,
                         const starbasetemplates::PanelRect& rect, const char* name, const char* label,
                         GuiControl& control, uint8_t* view, uint8_t* root, int action, uint8_t* beside = nullptr,
                         int left = 0, const GuiControl::Callback* observer = nullptr) {
    using namespace uinavigation;
    using namespace starbasetemplates;
    auto* gui = Field<uint8_t*>(parent, 0xb10);
    auto* parentType = Field<uint8_t*>(parent, 0xb18);
    auto* workspace = Field<uint8_t*>(parent, 0xb58);
    if (!gui || !parentType)
        return nullptr;
    using Factory = uint8_t* (*)(uint8_t*, uint8_t*, uint8_t*, uint8_t*, Point);
    auto* button = Method<Factory>(type, 0x68)(type, Field<uint8_t*>(parentType, 0x5b0), gui, workspace, window);
    if (!button)
        return nullptr;
    Method<PointerMethod>(gui, 0x98)(gui, button);
    Method<PointerMethod>(button, 0xf0)(button, workspace);
    Method<PointerMethod>(button, guislots::Slot(guislots::kSetTooltipHandler))(
        button, Method<PtrMethod>(parent + 0x38, guislots::Slot(guislots::kGetTooltipHandler))(parent + 0x38));
    if (beside) {
        // Same type, so same size and centring as `beside`: copy its orientation and original
        // position, `left` pixels further left. The factory got its window size.
        Field<int>(button, kButtonOrientation) = Field<int>(beside, kButtonOrientation);
        Point position = Field<Point>(beside, kButtonBasePosition);
        position.x -= left;
        Field<Point>(button, kButtonBasePosition) = position;
        Method<void (*)(uint8_t*, Point)>(button, guislots::Slot(kButtonMoveToSlot))(button, position);
    } else if (rect.w > 0 && rect.h > 0) {
        GuiButtonPlace(button, rect);
    } // else where and as large as its type says, as the game's loader places it
    auto key = Text(name);
    for (size_t offset : {size_t(0x660), size_t(0x630)})
        reinterpret_cast<void (*)(uint8_t*, int, uint8_t* const*)>(g_navigation.locations.insertButton)(
            parent + offset, Field<int>(parent + offset, 0x14), &button);
    reinterpret_cast<void (*)(uint8_t*, int, const game::String*)>(g_navigation.locations.insertButtonName)(
        parent + 0x678, Field<int>(parent + 0x678, 0x14), &key);
    control = {observer ? observer : kGuiInertObserver, view, root, button, action};
    Method<void (*)(uint8_t*, GuiControl*)>(button + 0xd8, 8)(button + 0xd8, &control);
    GuiButtonText(button, label);
    return button;
}

bool EnsureGuiWidgets(const locate::Image& image, std::string& error) {
    if (g_guiWidgetsReady)
        return true;
    if (!guislots::Locate(image, error))
        return false;
    g_guiButtonText = locate::FindOne(image, "button text", starbasetemplates::kButtonText, error);
    g_guiButtonSize = locate::FindOne(image, "button size", starbasetemplates::kButtonSize, error);
    if (!g_guiButtonText || !g_guiButtonSize)
        return false;
    std::string optionalError;
    auto* moveTo = locate::FindOne(image, "CButtonStandard::MoveTo", starbasetemplates::kButtonMoveTo, optionalError);
    const bool centre =
        locate::FindOne(image, "button centerPosition", starbasetemplates::kButtonCentre, optionalError) != nullptr;
    g_guiButtonMoveTo = moveTo && centre ? moveTo : nullptr;
    g_guiWindowGetSize = reinterpret_cast<uinavigation::Point* (*)(uint8_t*, uinavigation::Point*)>(
        locate::FindOne(image, "CContainerWindow::GetSize", starbasetemplates::kWindowGetSize, optionalError));
    g_guiTextChange = reinterpret_cast<void (*)(uint8_t*, const char*)>(
        locate::FindOne(image, "CInstantTextBox::ChangeString", starbasetemplates::kTextChange, optionalError));
    g_guiWidgetsReady = true;
    return true;
}

bool EnsureGuiTextDialog(const locate::Image& image, std::string& error) {
    if (g_guiDialogReady)
        return true;
    if (g_tradeUi.dialogConstructor)
        g_guiDialogUi = g_tradeUi;
    else if (!uishortcuts::LocateTrade(image, g_guiDialogUi, error))
        return false;
    const uint32_t gid = g_hooks.BeginGroup("gui_dialog");
    if (!RegisterVtableHook("gui_dialog", g_guiDialogUi.dialogAcceptSlot, g_guiDialogUi.dialogAccept,
                            reinterpret_cast<void*>(&GuiDialogAcceptHook),
                            reinterpret_cast<void**>(&g_guiDialogAcceptOriginal), hooks::Role::Around,
                            hooks::kFlagNone, -10, gid) ||
        !RegisterVtableHook("gui_dialog", g_guiDialogUi.dialogDestroySlot, g_guiDialogUi.dialogDestroy,
                            reinterpret_cast<void*>(&GuiDialogDestroyHook),
                            reinterpret_cast<void**>(&g_guiDialogDestroyOriginal), hooks::Role::Around,
                            hooks::kFlagNone, -10, gid)) {
        g_hooks.AbortGroup(gid);
        error = "could not hook native text input dialog";
        return false;
    }
    g_guiDialogReady = true;
    return true;
}

bool EnsureGameSelection(const locate::Image& image, std::string& error) {
    if (g_guiSelectionReady)
        return true;
    if (!starbasetemplates::LocateSelection(image, g_starbaseTemplateReader.selection, error))
        return false;
    g_guiSelectionReady = true;
    return true;
}
