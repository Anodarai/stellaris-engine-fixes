// Repeating espionage operations ([interface] espionage_repeat). Adds a "Repeat" checkbox next to
// "Commence When Ready" in both the Create Operation and Ongoing Operation panels of
// espionage_operation_view, and relaunches the operation via CCreateEspionageOperationCommand on
// the next game day after it finishes (once costs, infiltration and cooldowns are met).
//
// Included by dllmain.cpp inside its anonymous namespace, after guihelpers_runtime.inl and
// starbasetemplates_runtime.inl. All execution is on the game thread.

namespace {
constexpr size_t kEspCheckBoxGuiObject = 8;
constexpr size_t kEspGuiObjectShown = 9;
constexpr size_t kEspWindowShown = 0x41;
} // namespace

espionagerepeat::Locations g_espRepeat;
using EspCreateOpFn = void(__fastcall*)(uint8_t*);
using EspAbortOpFn = void(__fastcall*)(uint8_t*);
EspCreateOpFn g_origEspCreateOp = nullptr;
EspAbortOpFn g_origEspAbortOp = nullptr;

struct EspionageRepeatControl {
    using Callback = void (*)(EspionageRepeatControl*, const void*);
    const Callback* vtable = nullptr;
    uint8_t* view = nullptr;
    uint8_t* box = nullptr;         // CCheckBox* (CNavigable at +0, CGuiObject at +8)
    uint8_t* label = nullptr;       // CInstantTextBox*
    uint8_t* layer = nullptr;       // create_operation_layer or ongoing_operation_layer
    uint8_t* autolaunch = nullptr;  // autolaunch_area
    uint8_t* gameAutoBox = nullptr; // vanilla "checked" CCheckBox in autolaunch_area
    bool isOngoing = false;
};

EspionageRepeatControl g_espCreateCtrl;
EspionageRepeatControl g_espOngoingCtrl;
uint8_t* g_espView = nullptr;
uint8_t* g_espRoot = nullptr;
uint32_t g_espLastCreateNet = UINT32_MAX;
const uint8_t* g_espLastCreateType = nullptr;

bool EspBoxChecked(uint8_t* box) {
    return box && uinavigation::Field<uint32_t>(box, g_espRepeat.checkBoxState) == 1;
}
void EspBoxSetChecked(uint8_t* box, bool checked) {
    if (box && g_espRepeat.checkBoxSetState)
        reinterpret_cast<void (*)(uint8_t*, bool)>(g_espRepeat.checkBoxSetState)(box, checked);
}

int64_t EspToday() {
    uint8_t* state = g_bench.gameState ? *g_bench.gameState : nullptr;
    int32_t hours = -1;
    if (!state || !ReadInt(state + g_bench.stateDate, &hours) || hours < 0)
        return -1;
    return hours / 24;
}

uint32_t EspLocalCountry() {
    if (!g_espRepeat.gameState || !g_espRepeat.accessLocalObserved)
        return UINT32_MAX;
    __try {
        uint8_t* state = *g_espRepeat.gameState;
        if (!state)
            return UINT32_MAX;
        auto* country =
            reinterpret_cast<uint8_t* (*)(uint8_t*)>(g_espRepeat.accessLocalObserved)(state);
        if (!country)
            return UINT32_MAX;
        return *reinterpret_cast<const uint32_t*>(country + 0x20);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return UINT32_MAX;
    }
}

uint8_t* EspResolveRef(uint8_t** dbSlot, uint32_t id) {
    if (!dbSlot || id == UINT32_MAX)
        return nullptr;
    __try {
        uint8_t* db = *dbSlot;
        if (!db)
            return nullptr;
        const uint32_t idx = id & 0xffffffu;
        const uint32_t size = *reinterpret_cast<const uint32_t*>(db + 0x20);
        if (idx >= size)
            return nullptr;
        auto* lookup = *reinterpret_cast<uint8_t**>(db + 0x18);
        if (!lookup)
            return nullptr;
        auto* obj = *reinterpret_cast<uint8_t**>(lookup + size_t(idx) * 16 + 8);
        if (!obj || *reinterpret_cast<const uint32_t*>(obj + 8) != id)
            return nullptr;
        return obj;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool EspCopyGameString(const uint8_t* addr, char* buf, size_t cap, size_t& lenOut) {
    __try {
        const auto* s = reinterpret_cast<const game::String*>(addr);
        if (!s || s->size == 0 || s->size >= cap)
            return false;
        const char* p = s->data();
        if (!p)
            return false;
        memcpy(buf, p, s->size);
        buf[s->size] = '\0';
        lenOut = s->size;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool EspReadGameString(const uint8_t* addr, std::string& out) {
    char buf[espionagerepeat::kMaxKeyLength + 1];
    size_t len = 0;
    if (!EspCopyGameString(addr, buf, sizeof(buf), len))
        return false;
    std::string_view sv(buf, len);
    if (!espionagerepeat::ValidKey(sv))
        return false;
    out.assign(sv.data(), sv.size());
    return true;
}

const uint8_t* EspFindOperationType(std::string_view key) {
    if (!g_espRepeat.opTypeDatabase || key.empty())
        return nullptr;
    __try {
        uint8_t* db = *g_espRepeat.opTypeDatabase;
        if (!db)
            return nullptr;
        auto** data = *reinterpret_cast<const uint8_t***>(db + g_espRepeat.opTypeDbArrayData);
        const int32_t count = *reinterpret_cast<const int32_t*>(db + g_espRepeat.opTypeDbArrayCount);
        if (!data || count <= 0 || count > 4096)
            return nullptr;
        for (int32_t i = 0; i < count; ++i) {
            const uint8_t* opType = data[i];
            if (!opType)
                continue;
            const auto* s = reinterpret_cast<const game::String*>(opType + espionagerepeat::kOpTypeKey);
            if (s->size == key.size() && s->data() && memcmp(s->data(), key.data(), key.size()) == 0)
                return opType;
        }
        return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool EspReadScopeRef(const uint8_t* ref, int32_t& scopeType, uint32_t& objId) {
    if (!ref)
        return false;
    __try {
        const void* localObj = *reinterpret_cast<const void* const*>(ref + espionagerepeat::kScopeRefLocalObject);
        if (localObj != nullptr)
            return false;
        scopeType = *reinterpret_cast<const int32_t*>(ref + espionagerepeat::kScopeRefType);
        objId = *reinterpret_cast<const uint32_t*>(ref + espionagerepeat::kScopeRefObjectId);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct EspOngoingInfo {
    bool valid = false;
    uint32_t opId = UINT32_MAX;
    uint32_t networkId = UINT32_MAX;
    uint32_t owner = UINT32_MAX;
    std::string opKey;
    int32_t scopeType = 0;
    uint32_t objId = 0;
    bool autoAccept = false;
};

EspOngoingInfo EspReadOngoingFromView(uint8_t* view) {
    EspOngoingInfo info;
    if (!view)
        return info;
    uint32_t opId = UINT32_MAX;
    if (!starbasetemplates::CopyMemoryChecked(&opId, view + espionagerepeat::kViewOperation, sizeof(opId)) ||
        opId == UINT32_MAX)
        return info;
    auto* op = EspResolveRef(g_espRepeat.opDatabase, opId);
    if (!op)
        return info;
    uint32_t netId = UINT32_MAX;
    const uint8_t* opType = nullptr;
    uint8_t settings = 0;
    if (!starbasetemplates::CopyMemoryChecked(&netId, op + espionagerepeat::kOpSpyNetwork, sizeof(netId)) ||
        !starbasetemplates::CopyMemoryChecked(&opType, op + espionagerepeat::kOpType, sizeof(opType)) ||
        !starbasetemplates::CopyMemoryChecked(&settings, op + espionagerepeat::kOpSettings, sizeof(settings)) ||
        !opType)
        return info;
    auto* net = EspResolveRef(g_espRepeat.spyNetworkDatabase, netId);
    if (!net)
        return info;
    uint32_t owner = UINT32_MAX;
    if (!starbasetemplates::CopyMemoryChecked(&owner, net + espionagerepeat::kSpyNetOwner, sizeof(owner)))
        return info;
    if (!EspReadGameString(opType + espionagerepeat::kOpTypeKey, info.opKey))
        return info;
    if (!EspReadScopeRef(op + espionagerepeat::kOpTarget, info.scopeType, info.objId))
        return info;
    info.valid = true;
    info.opId = opId;
    info.networkId = netId;
    info.owner = owner;
    info.autoAccept = (settings & espionagerepeat::kOpAutoAcceptMask) != 0;
    return info;
}

struct EspCreateInfo {
    bool valid = false;
    uint32_t networkId = UINT32_MAX;
    uint32_t owner = UINT32_MAX;
    const uint8_t* opType = nullptr;
    std::string opKey;
    int32_t scopeType = 0;
    uint32_t objId = 0;
    bool autoAccept = false;
};

EspCreateInfo EspReadCreateFromController(uint8_t* controller) {
    EspCreateInfo info;
    if (!controller)
        return info;
    if (!starbasetemplates::CopyMemoryChecked(&info.networkId, controller + espionagerepeat::kCreateNetwork,
                                              sizeof(info.networkId)) ||
        !starbasetemplates::CopyMemoryChecked(&info.opType, controller + espionagerepeat::kCreateType,
                                              sizeof(info.opType)) ||
        info.networkId == UINT32_MAX || !info.opType)
        return info;
    auto* net = EspResolveRef(g_espRepeat.spyNetworkDatabase, info.networkId);
    if (!net)
        return info;
    if (!starbasetemplates::CopyMemoryChecked(&info.owner, net + espionagerepeat::kSpyNetOwner, sizeof(info.owner)))
        return info;
    if (!EspReadGameString(info.opType + espionagerepeat::kOpTypeKey, info.opKey))
        return info;
    if (!EspReadScopeRef(controller + espionagerepeat::kCreateTargetSelected, info.scopeType, info.objId))
        return info;
    info.autoAccept = EspBoxChecked(g_espCreateCtrl.gameAutoBox);
    info.valid = true;
    return info;
}

enum class EspPostResult { Posted, Refused, Fault };

EspPostResult EspPostOperation(uint32_t country, uint32_t networkId, const uint8_t* opType, int32_t scopeType,
                               uint32_t objId, bool autoAccept) {
    using CmdCtorFn = void* (*)(void*, uint32_t, uint32_t, const uint8_t*, const void*, const void*, bool);
    __try {
        auto* cmd = reinterpret_cast<void* (*)(size_t)>(g_espRepeat.allocate)(espionagerepeat::kCmdSize);
        if (!cmd)
            return EspPostResult::Refused;
        alignas(8) uint8_t targetBuf[0x2c]{};
        memcpy(targetBuf + espionagerepeat::kScopeRefType, &scopeType, sizeof(scopeType));
        memcpy(targetBuf + espionagerepeat::kScopeRefObjectId, &objId, sizeof(objId));
        alignas(8) uint8_t emptyAssets[0x18]{};
        reinterpret_cast<CmdCtorFn>(g_espRepeat.cmdCtor)(cmd, country, networkId, opType, targetBuf, emptyAssets,
                                                         autoAccept);
        const bool valid = reinterpret_cast<bool (*)(void*, void*)>(g_espRepeat.cmdIsValid)(cmd, nullptr);
        if (!valid) {
            const auto* vtbl = *reinterpret_cast<uintptr_t**>(cmd);
            reinterpret_cast<void* (*)(void*, unsigned)>(vtbl[0])(cmd, 1);
            return EspPostResult::Refused;
        }
        reinterpret_cast<void (*)(void*, bool)>(g_espRepeat.postCommand)(cmd, false);
        return EspPostResult::Posted;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return EspPostResult::Fault;
    }
}

// ---- Tooltip handler ----

bool EspRepeatTooltipCpp(bool isOngoing, uint8_t* tooltip) {
    if (!g_espView || !g_espionageRepeatOn)
        return false;
    const uint32_t local = EspLocalCountry();
    const char* unavailable = nullptr;
    bool enabled = false;
    bool autoAccept = false;
    if (isOngoing) {
        const auto info = EspReadOngoingFromView(g_espView);
        if (!info.valid)
            unavailable = "no active operation";
        else if (info.owner != local)
            unavailable = "not your spy network";
        else {
            std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
            enabled = g_espionageRepeat.Matches(info.networkId, local, info.opKey);
            autoAccept = info.autoAccept;
        }
    } else {
        const auto info = EspReadCreateFromController(g_espView + espionagerepeat::kViewCreateController);
        if (!info.valid)
            unavailable = "no operation selected";
        else if (info.owner != local)
            unavailable = "not your spy network";
        else {
            enabled = EspBoxChecked(g_espCreateCtrl.box);
            autoAccept = info.autoAccept;
        }
    }
    const auto text = espionagerepeat::TooltipText(unavailable, enabled, autoAccept);
    GuiSetGameString(reinterpret_cast<game::String*>(tooltip), text, g_espRepeat.allocate);
    return true;
}

bool EspRepeatTooltipGuarded(bool isOngoing, uint8_t* tooltip) {
    try {
        return EspRepeatTooltipCpp(isOngoing, tooltip);
    } catch (...) {
        return false;
    }
}

bool EspCreateTooltip(void*, const void*, uint8_t* tooltip) {
    __try {
        return EspRepeatTooltipGuarded(false, tooltip);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool EspOngoingTooltip(void*, const void*, uint8_t* tooltip) {
    __try {
        return EspRepeatTooltipGuarded(true, tooltip);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void* EspTooltipDestroy(void* self, unsigned) {
    return self;
}
const void* const kEspCreateTooltipVtable[] = {reinterpret_cast<const void*>(&EspCreateTooltip),
                                               reinterpret_cast<const void*>(&EspTooltipDestroy)};
const void* const kEspOngoingTooltipVtable[] = {reinterpret_cast<const void*>(&EspOngoingTooltip),
                                                reinterpret_cast<const void*>(&EspTooltipDestroy)};
struct {
    const void* const* vtable;
} g_espCreateTooltip{kEspCreateTooltipVtable}, g_espOngoingTooltip{kEspOngoingTooltipVtable};

// ---- Checkbox observer ----

void EspCheckboxClickImpl(EspionageRepeatControl* ctrl) {
    if (!ctrl || !ctrl->box || !g_espionageRepeatOn || !g_espView)
        return;
    const bool checked = EspBoxChecked(ctrl->box);
    const uint32_t local = EspLocalCountry();
    if (ctrl->isOngoing) {
        const auto info = EspReadOngoingFromView(g_espView);
        if (!info.valid || info.owner != local) {
            EspBoxSetChecked(ctrl->box, !checked);
            return;
        }
        bool ok = true;
        {
            std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
            if (checked) {
                espionagerepeat::Entry e{local, info.opKey, info.scopeType, info.objId, info.autoAccept};
                ok = g_espionageRepeat.Set(info.networkId, std::move(e));
            } else {
                g_espionageRepeat.Clear(info.networkId);
            }
        }
        if (!ok) {
            EspBoxSetChecked(ctrl->box, false);
            return;
        }
        Log(LogLevel::Info, "espionage_repeat", "spy network %08X (%s): repeat %s", info.networkId,
            info.opKey.c_str(), checked ? "on" : "off");
    } else {
        // On Create view: unchecking cancels any existing pending repeat for this network+op immediately;
        // checking is committed when the user clicks Launch.
        if (!checked) {
            const auto info = EspReadCreateFromController(g_espView + espionagerepeat::kViewCreateController);
            if (info.valid && info.owner == local) {
                bool cleared = false;
                {
                    std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
                    if (g_espionageRepeat.Matches(info.networkId, local, info.opKey))
                        cleared = g_espionageRepeat.Clear(info.networkId);
                }
                if (cleared)
                    Log(LogLevel::Info, "espionage_repeat", "spy network %08X (%s): pending repeat cancelled",
                        info.networkId, info.opKey.c_str());
            }
        }
    }
}

void EspCheckboxClickCpp(EspionageRepeatControl* ctrl) {
    try {
        EspCheckboxClickImpl(ctrl);
    } catch (...) {
        Log(LogLevel::Error, "espionage_repeat", "exception handling Repeat checkbox click");
    }
}

void EspCheckboxClick(EspionageRepeatControl* ctrl, const void*) {
    __try {
        EspCheckboxClickCpp(ctrl);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log(LogLevel::Error, "espionage_repeat", "fault handling Repeat checkbox click");
    }
}

void EspObserverIgnore(EspionageRepeatControl*, const void*) {
}
// CButtonObserver / CCheckBoxObserver has 17 virtual slots (clicks arrive at slot 1).
const EspionageRepeatControl::Callback kEspObserverVtable[] = {
    EspObserverIgnore, EspCheckboxClick,  EspObserverIgnore, EspObserverIgnore, EspObserverIgnore, EspObserverIgnore,
    EspObserverIgnore, EspObserverIgnore, EspObserverIgnore, EspObserverIgnore, EspObserverIgnore, EspObserverIgnore,
    EspObserverIgnore, EspObserverIgnore, EspObserverIgnore, EspObserverIgnore, EspObserverIgnore};

// ---- Create and Abort hooks ----

void __fastcall EspCreateOpHook(uint8_t* controller) {
    EspCreateInfo before;
    bool repeatChecked = false;
    bool wasShown = false;
    if (g_espionageRepeatOn) {
        before = EspReadCreateFromController(controller);
        repeatChecked = EspBoxChecked(g_espCreateCtrl.box);
        if (g_espRoot) {
            uint8_t shown = 0;
            if (starbasetemplates::CopyMemoryChecked(&shown, g_espRoot + kEspWindowShown, sizeof(shown)))
                wasShown = shown != 0;
        }
    }
    g_origEspCreateOp(controller);
    if (!g_espionageRepeatOn || !before.valid)
        return;
    bool nowHidden = false;
    if (g_espRoot) {
        uint8_t shown = 1;
        if (starbasetemplates::CopyMemoryChecked(&shown, g_espRoot + kEspWindowShown, sizeof(shown)))
            nowHidden = shown == 0;
    }
    if (!wasShown || !nowHidden)
        return; // Launch was refused (IsValid returned false)
    const uint32_t local = EspLocalCountry();
    if (before.owner != local)
        return;
    if (repeatChecked) {
        bool ok = false;
        {
            std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
            espionagerepeat::Entry e{local, before.opKey, before.scopeType, before.objId, before.autoAccept};
            ok = g_espionageRepeat.Set(before.networkId, std::move(e));
        }
        if (ok)
            Log(LogLevel::Info, "espionage_repeat", "spy network %08X (%s): repeat on (auto_accept=%d)",
                before.networkId, before.opKey.c_str(), before.autoAccept ? 1 : 0);
    } else {
        bool cleared = false;
        {
            std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
            cleared = g_espionageRepeat.Clear(before.networkId);
        }
        if (cleared)
            Log(LogLevel::Info, "espionage_repeat", "spy network %08X: previous repeat cleared on manual launch",
                before.networkId);
    }
}

void __fastcall EspAbortOpHook(uint8_t* controller) {
    uint32_t netId = UINT32_MAX;
    bool wasShown = false;
    if (g_espionageRepeatOn && controller) {
        uint32_t opId = UINT32_MAX;
        if (starbasetemplates::CopyMemoryChecked(&opId, controller + espionagerepeat::kOngoingOperation,
                                                 sizeof(opId))) {
            if (auto* op = EspResolveRef(g_espRepeat.opDatabase, opId))
                starbasetemplates::CopyMemoryChecked(&netId, op + espionagerepeat::kOpSpyNetwork, sizeof(netId));
        }
        if (g_espRoot) {
            uint8_t shown = 0;
            if (starbasetemplates::CopyMemoryChecked(&shown, g_espRoot + kEspWindowShown, sizeof(shown)))
                wasShown = shown != 0;
        }
    }
    g_origEspAbortOp(controller);
    if (!g_espionageRepeatOn || netId == UINT32_MAX || !wasShown)
        return;
    uint8_t shown = 1;
    if (g_espRoot && starbasetemplates::CopyMemoryChecked(&shown, g_espRoot + kEspWindowShown, sizeof(shown)) &&
        shown == 0) {
        bool cleared = false;
        {
            std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
            cleared = g_espionageRepeat.Clear(netId);
        }
        if (cleared)
            Log(LogLevel::Info, "espionage_repeat", "spy network %08X: repeat cleared on abort", netId);
    }
}

// ---- Attaching the checkboxes on CGuiView::Reload ----

uint8_t* EspMakeBox(uint8_t* type, uint8_t* graphics, uint8_t* gui, uint8_t* workspace, uinavigation::Point window,
                    uinavigation::Point at) {
    using namespace shipyardreinforce;
    auto& position = *reinterpret_cast<uinavigation::Point*>(type + kButtonTypePosition);
    auto& orientation = *reinterpret_cast<int*>(type + kButtonTypeOrientation);
    auto& centred = *reinterpret_cast<uint8_t*>(type + kButtonTypeCentred);
    const auto oldPosition = position;
    const int oldOrientation = orientation;
    const uint8_t oldCentred = centred;
    uint8_t* box = nullptr;
    __try {
        position = at;
        orientation = 0;
        centred = 0;
        using Factory = uint8_t* (*)(uint8_t*, uint8_t*, uint8_t*, uint8_t*, uinavigation::Point);
        box = reinterpret_cast<Factory>(g_espRepeat.checkBoxFactory)(type, graphics, gui, workspace, window);
    } __finally {
        position = oldPosition;
        orientation = oldOrientation;
        centred = oldCentred;
    }
    return box;
}

uint8_t* EspMakeLabel(uint8_t* type, uint8_t* gui, uint8_t* workspace, uinavigation::Point window,
                      uinavigation::Point at, int width) {
    using namespace shipyardreinforce;
    auto& position = *reinterpret_cast<uinavigation::Point*>(type + kTextTypePosition);
    auto& maxWidth = *reinterpret_cast<uint16_t*>(type + kTextTypeMaxWidth);
    auto& orientation = *reinterpret_cast<int*>(type + kTextTypeOrientation);
    const auto oldPosition = position;
    const uint16_t oldWidth = maxWidth;
    const int oldOrientation = orientation;
    uint8_t* label = nullptr;
    __try {
        position = at;
        maxWidth = static_cast<uint16_t>(width);
        orientation = 0;
        using Instantiate = uint8_t* (*)(uint8_t*, uint8_t*, uint8_t*, uinavigation::Point);
        label = reinterpret_cast<Instantiate>(g_espRepeat.textBoxInstantiate)(type, gui, workspace, window);
    } __finally {
        position = oldPosition;
        maxWidth = oldWidth;
        orientation = oldOrientation;
    }
    return label;
}

void EspRegisterChild(uint8_t* window, size_t objects, size_t names, uint8_t* object, const char* name) {
    using namespace uinavigation;
    const auto& l = g_navigation.locations;
    reinterpret_cast<void (*)(uint8_t*, int, uint8_t* const*)>(l.insertButton)(
        window + objects, Field<int>(window + objects, 0x14), &object);
    const auto key = Text(name);
    reinterpret_cast<void (*)(uint8_t*, int, const game::String*)>(l.insertButtonName)(
        window + names, Field<int>(window + names, 0x14), &key);
}

bool EspAttachToLayer(uint8_t* root, uint8_t* view, const char* layerName, bool isOngoing,
                      EspionageRepeatControl& ctrl) {
    using namespace uinavigation;
    using namespace shipyardreinforce;
    ctrl = {};
    const auto layerKey = Text(layerName);
    const auto autoKey = Text("autolaunch_area");
    auto* layer = reinterpret_cast<NamedLookup>(g_navigation.locations.window)(root, &layerKey);
    auto* area = layer ? reinterpret_cast<NamedLookup>(g_navigation.locations.window)(layer, &autoKey) : nullptr;
    if (!area)
        return false;
    auto* gui = Field<uint8_t*>(area, 0xb10);
    auto* parentType = Field<uint8_t*>(area, 0xb18);
    auto* workspace = Field<uint8_t*>(area, 0xb58);
    if (!gui || !parentType || !workspace)
        return false;
    auto* boxType = GuiType(parentType + 0x2d0, "checked");
    auto* textType = GuiType(parentType + 0x2d0, "autolaunch_operation");
    if (!boxType || !textType ||
        Method<uint8_t*>(boxType, kCheckBoxFactorySlot) != g_espRepeat.checkBoxFactory)
        return false;
    // Find the vanilla "checked" checkbox inside autolaunch_area so we can read Auto-Proceed on Launch.
    const auto checkedKey = Text("checked");
    auto* gameAutoBox = Method<uint8_t* (*)(uint8_t*, const game::String*)>(area, 0xf8)(area, &checkedKey);

    Point size{351, 47};
    if (g_guiWindowGetSize)
        g_guiWindowGetSize(area, &size);
    if (size.x < 240 || size.x > 1200 || size.y < 30 || size.y > 400)
        size = {351, 47};
    const int boxX = (std::max)(215, size.x - 123);
    const Point boxAt{boxX, 6};
    const Point textAt{boxX + 34, 13};
    const int textW = (std::max)(60, size.x - textAt.x - 6);

    auto* box = EspMakeBox(boxType, Field<uint8_t*>(parentType, 0x5b0), gui, workspace, size, boxAt);
    if (!box)
        return false;
    auto* boxObject = box + kEspCheckBoxGuiObject;
    Method<PointerMethod>(gui, 0x98)(gui, boxObject);
    EspRegisterChild(area, kWindowCheckBoxes, kWindowCheckBoxNames, box,
                     isOngoing ? "sef_espionage_repeat_ongoing" : "sef_espionage_repeat_create");
    ctrl = {kEspObserverVtable, view, box, nullptr, layer, area, gameAutoBox, isOngoing};
    Method<void (*)(uint8_t*, EspionageRepeatControl*)>(box + kCheckBoxObservable, 8)(box + kCheckBoxObservable, &ctrl);
    EspBoxSetChecked(box, false);

    auto* label = EspMakeLabel(textType, gui, workspace, size, textAt, textW);
    if (label) {
        Method<PointerMethod>(gui, 0x98)(gui, label);
        EspRegisterChild(area, kWindowTextBoxes, kWindowTextBoxNames, label,
                         isOngoing ? "sef_espionage_repeat_ongoing_label" : "sef_espionage_repeat_create_label");
        if (g_guiTextChange)
            g_guiTextChange(label, "Repeat");
        ctrl.label = label;
    }
    auto* handler = reinterpret_cast<uint8_t*>(isOngoing ? &g_espOngoingTooltip : &g_espCreateTooltip);
    Method<PointerMethod>(boxObject, guislots::Slot(guislots::kSetTooltipHandler))(boxObject, handler);
    if (label)
        Method<PointerMethod>(label, guislots::Slot(guislots::kSetTooltipHandler))(label, handler);
    return true;
}

void EspionageRepeatReloadImpl(uint8_t* view, bool reloaded) {
    using namespace uinavigation;
    if (!reloaded || !g_espionageRepeatOn || !view)
        return;
    const auto& name = Field<game::String>(view, 0x48);
    if (std::string_view(name.data(), name.size) != "espionage_operation_view")
        return;
    auto* root = Field<uint8_t*>(view, 0x78);
    if (!root)
        return;
    g_espView = view;
    g_espRoot = root;
    g_espLastCreateNet = UINT32_MAX;
    g_espLastCreateType = nullptr;
    const bool okCreate = EspAttachToLayer(root, view, "create_operation_layer", false, g_espCreateCtrl);
    const bool okOngoing = EspAttachToLayer(root, view, "ongoing_operation_layer", true, g_espOngoingCtrl);
    Log(LogLevel::Info, "espionage_repeat", "attached Repeat checkboxes to espionage_operation_view (create=%s, ongoing=%s)",
        okCreate ? "ok" : "missing", okOngoing ? "ok" : "missing");
}

void EspionageRepeatReloadCb(uint8_t* view, bool reloaded, void*) {
    __try {
        EspionageRepeatReloadImpl(view, reloaded);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log(LogLevel::Error, "espionage_repeat", "fault attaching Repeat checkboxes");
    }
}

// ---- Frame pass: UI sync + daily relaunch ----

void EspSyncUi() {
    if (!g_espView || !g_espRoot)
        return;
    uint8_t rootShown = 0;
    if (!starbasetemplates::CopyMemoryChecked(&rootShown, g_espRoot + kEspWindowShown, sizeof(rootShown)) ||
        rootShown == 0) {
        g_espLastCreateNet = UINT32_MAX;
        g_espLastCreateType = nullptr;
        return;
    }
    const uint32_t local = EspLocalCountry();

    // Sync Ongoing layer checkbox and keep saved autoAccept aligned with vanilla Auto-Proceed toggle.
    if (g_espOngoingCtrl.box && g_espOngoingCtrl.layer) {
        uint8_t layerShown = 0;
        if (starbasetemplates::CopyMemoryChecked(&layerShown, g_espOngoingCtrl.layer + kEspWindowShown,
                                                 sizeof(layerShown)) &&
            layerShown != 0) {
            const auto info = EspReadOngoingFromView(g_espView);
            const bool ours = info.valid && info.owner == local;
            bool repeating = false;
            if (ours) {
                std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
                repeating = g_espionageRepeat.Matches(info.networkId, local, info.opKey);
                if (repeating)
                    g_espionageRepeat.SetAutoAccept(info.networkId, local, info.autoAccept);
            }
            if (EspBoxChecked(g_espOngoingCtrl.box) != repeating)
                EspBoxSetChecked(g_espOngoingCtrl.box, repeating);
            auto* handler = reinterpret_cast<uint8_t*>(&g_espOngoingTooltip);
            auto* boxObj = g_espOngoingCtrl.box + kEspCheckBoxGuiObject;
            uinavigation::Method<uinavigation::PointerMethod>(boxObj, guislots::Slot(guislots::kSetTooltipHandler))(
                boxObj, handler);
            if (g_espOngoingCtrl.label)
                uinavigation::Method<uinavigation::PointerMethod>(
                    g_espOngoingCtrl.label, guislots::Slot(guislots::kSetTooltipHandler))(g_espOngoingCtrl.label,
                                                                                          handler);
        }
    }

    // Sync Create layer checkbox when the displayed (network, opType) changes.
    if (g_espCreateCtrl.box && g_espCreateCtrl.layer) {
        uint8_t layerShown = 0;
        if (starbasetemplates::CopyMemoryChecked(&layerShown, g_espCreateCtrl.layer + kEspWindowShown,
                                                 sizeof(layerShown)) &&
            layerShown != 0) {
            const auto info = EspReadCreateFromController(g_espView + espionagerepeat::kViewCreateController);
            if (info.valid && (info.networkId != g_espLastCreateNet || info.opType != g_espLastCreateType)) {
                bool repeating = false;
                if (info.owner == local) {
                    std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
                    repeating = g_espionageRepeat.Matches(info.networkId, local, info.opKey);
                }
                EspBoxSetChecked(g_espCreateCtrl.box, repeating);
                g_espLastCreateNet = info.networkId;
                g_espLastCreateType = info.opType;
            }
            auto* handler = reinterpret_cast<uint8_t*>(&g_espCreateTooltip);
            auto* boxObj = g_espCreateCtrl.box + kEspCheckBoxGuiObject;
            uinavigation::Method<uinavigation::PointerMethod>(boxObj, guislots::Slot(guislots::kSetTooltipHandler))(
                boxObj, handler);
            if (g_espCreateCtrl.label)
                uinavigation::Method<uinavigation::PointerMethod>(
                    g_espCreateCtrl.label, guislots::Slot(guislots::kSetTooltipHandler))(g_espCreateCtrl.label,
                                                                                         handler);
        }
    }
}

void EspDailyPass() {
    const int64_t today = EspToday();
    if (today < 0)
        return;
    if (g_espionageRepeatLastDay.load(std::memory_order_relaxed) == today)
        return;
    g_espionageRepeatLastDay.store(today, std::memory_order_relaxed);

    std::vector<std::pair<uint32_t, espionagerepeat::Entry>> entries;
    {
        std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
        if (g_espionageRepeat.networks.empty())
            return;
        entries.assign(g_espionageRepeat.networks.begin(), g_espionageRepeat.networks.end());
    }
    const uint32_t local = EspLocalCountry();
    if (local == UINT32_MAX)
        return;

    for (const auto& [netId, entry] : entries) {
        auto* net = EspResolveRef(g_espRepeat.spyNetworkDatabase, netId);
        uint32_t owner = UINT32_MAX;
        if (!net || !starbasetemplates::CopyMemoryChecked(&owner, net + espionagerepeat::kSpyNetOwner, sizeof(owner)) ||
            owner != entry.owner) {
            std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
            g_espionageRepeat.Clear(netId);
            Log(LogLevel::Info, "espionage_repeat", "spy network %08X gone or owner changed; repeat removed", netId);
            continue;
        }
        if (owner != local)
            continue; // observer or another empire: keep entry, post nothing
        int32_t activeCount = 0;
        if (!starbasetemplates::CopyMemoryChecked(&activeCount, net + espionagerepeat::kSpyNetActiveOpsCount,
                                                  sizeof(activeCount)))
            continue;
        if (activeCount > 0)
            continue; // an operation is already active on this spy network
        const uint8_t* opType = EspFindOperationType(entry.operationKey);
        if (!opType)
            continue;
        const auto res =
            EspPostOperation(local, netId, opType, entry.targetScopeType, entry.targetObjectId, entry.autoAccept);
        if (res == EspPostResult::Fault) {
            g_espionageRepeatOn = false;
            Log(LogLevel::Error, "espionage_repeat", "native command fault; espionage repeat disabled");
            return;
        }
        if (res == EspPostResult::Posted) {
            Log(LogLevel::Info, "espionage_repeat", "spy network %08X: relaunched %s (auto_accept=%d)", netId,
                entry.operationKey.c_str(), entry.autoAccept ? 1 : 0);
        }
    }
}

void EspionageRepeatFrameCb(uint8_t*, void*) {
    if (!g_espionageRepeatOn)
        return;
    __try {
        EspSyncUi();
        EspDailyPass();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_espionageRepeatOn = false;
        Log(LogLevel::Error, "espionage_repeat", "fault in frame pass; espionage repeat disabled");
    }
}

void InstallEspionageRepeat(HMODULE self, const locate::Image& image) {
    if (!IniOnLogged(self, "interface", "espionage_repeat", true, "espionage_repeat"))
        return;
    std::string error;
    if (!EnsureGuiReloadHub(image, &error) || !EnsureGuiWidgets(image, error)) {
        Log(LogLevel::Warn, "espionage_repeat", "%s; off", error.c_str());
        return;
    }
    if (!FrameHubReady() || !g_bench.gameState) {
        Log(LogLevel::Warn, "espionage_repeat", "tick/frame hub unavailable; off");
        return;
    }
    if (!espionagerepeat::Locate(image, g_espRepeat, error)) {
        Log(LogLevel::Warn, "espionage_repeat", "%s; off", error.c_str());
        return;
    }
    const uint32_t gid = g_hooks.BeginGroup("espionage_repeat");
    if (!RegisterJumpHook("espionage_repeat", g_espRepeat.createOp, espionagerepeat::kCreateOpStolen,
                          reinterpret_cast<void*>(&EspCreateOpHook), reinterpret_cast<void**>(&g_origEspCreateOp),
                          hooks::Role::Around, hooks::kFlagNone, 0, gid) ||
        !RegisterJumpHook("espionage_repeat", g_espRepeat.abortOp, espionagerepeat::kAbortOpStolen,
                          reinterpret_cast<void*>(&EspAbortOpHook), reinterpret_cast<void**>(&g_origEspAbortOp),
                          hooks::Role::Around, hooks::kFlagNone, 0, gid)) {
        g_hooks.AbortGroup(gid);
        Log(LogLevel::Warn, "espionage_repeat", "could not hook espionage Create/Abort; off");
        return;
    }
    g_espionageRepeatOn = true;
    g_hubs.SubscribeGuiReload("espionage_repeat", &EspionageRepeatReloadCb);
    g_hubs.SubscribeFrame("espionage_repeat", &EspionageRepeatFrameCb);
    Log(LogLevel::Info, "espionage_repeat",
        "on; Repeat checkbox on espionage operations (create +%llX, abort +%llX, opDb +%llX, spyNetDb +%llX, "
        "opTypeDb +%llX array +0x%zx/+0x%zx)",
        Rva(g_espRepeat.createOp), Rva(g_espRepeat.abortOp), Rva(g_espRepeat.opDatabase),
        Rva(g_espRepeat.spyNetworkDatabase), Rva(g_espRepeat.opTypeDatabase), g_espRepeat.opTypeDbArrayData,
        g_espRepeat.opTypeDbArrayCount);
}
