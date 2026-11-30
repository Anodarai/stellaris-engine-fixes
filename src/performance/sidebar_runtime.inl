// UpdateLeftBarButtons clears its grid and re-adds matching buttons in configured order.
// GridBox::Add(item, false) still inserts and shows the item. Suppress only its final
// UpdateGraphics call, then do that layout before the game's button-state and hover pass.
namespace sidebar {
constexpr char kLoop[] =
    "49 8B 14 D2 41 B0 01 49 8B 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "48 83 C3 04 48 3B DE 75 AB 49 8B 86 ?? ?? ?? ?? "
    "41 89 BE ?? ?? ?? ?? 39 B8 ?? ?? ?? ?? 7E ?? 48 8B F7";
// Add forwards its layout flag to the insert overload, which owns the virtual dispatch.
constexpr char kForward[] =
    "45 0F B6 CB C6 44 24 20 01 4C 8D 44 24 40 48 8B D3 E8 ?? ?? ?? ?? 48 83 C4 30 5B C3";
constexpr char kLayout[] = "45 84 ED 74 0D 48 8B 45 00 48 8B CD FF 90 ?? ?? ?? ?? B0 01 48 83 C4 28 41 5F";
constexpr size_t kLayoutFlag = 6, kLoopExit = 28, kLoadSize = 7;
size_t gridOffset, countOffset, layoutSlot;
uint8_t* deferredFlag;

uint8_t* Finish(uint8_t* mainGui) {
    using LayoutFn = void(__fastcall*)(uint8_t*);
    if (deferredFlag) {
        uint8_t* grid = nullptr;
        LayoutFn layout = nullptr;
        __try {
            grid = At<uint8_t*>(mainGui, gridOffset);
            // Clear resets the count. All-rejected and empty rebuilds had no layout.
            if (At<int>(grid, countOffset) > 0)
                layout = At<LayoutFn>(At<uint8_t*>(grid, 0), layoutSlot);
        } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER :
                                                                        EXCEPTION_CONTINUE_SEARCH) {
            // The additions are over. Restore their immediate for the next rebuild, leaving
            // this call site intact: our return address is inside the replaced instruction.
            const uint8_t stock = 1;
            if (WriteCode(deferredFlag, &stock, 1)) {
                deferredFlag = nullptr;
                Log(LogLevel::Error, "sidebar_layout", "layout fault; restored per-button layout");
            } else {
                Log(LogLevel::Error, "sidebar_layout", "layout fault; could not restore per-button layout");
            }
        }
        if (layout)
            layout(grid);
    }
    return At<uint8_t*>(mainGui, gridOffset); // the displaced native load, after all callbacks
}

bool Install(const locate::Image& img, std::string& error) {
    auto* loop = locate::FindOne(img, "left sidebar rebuild", kLoop, error);
    auto* forward = locate::FindOne(img, "grid add forwarding call", kForward, error);
    auto* layout = locate::FindOne(img, "grid layout dispatch", kLayout, error);
    if (!loop || !forward || !layout)
        return false;
    if (locate::RelTarget(loop + 15, loop + 19) != locate::FunctionStart(img, forward, true) ||
        locate::RelTarget(forward + 18, forward + 22) != locate::FunctionStart(img, layout, true) ||
        locate::Disp32(loop + 10) != locate::Disp32(loop + kLoopExit + 3)) {
        error = "sidebar grid call chain or grid loads disagree";
        return false;
    }
    gridOffset = locate::Disp32(loop + 10);
    countOffset = locate::Disp32(loop + 44);
    layoutSlot = locate::Disp32(layout + 14);

    // At loop exit R14 holds CMainGui. The original load returns the grid in RAX.
    // The caller already provides aligned shadow space for its normal grid calls.
    Code adapter;
    adapter.Put({0x49, 0x8b, 0xce}).JumpTo(reinterpret_cast<void*>(&Finish)); // mov rcx,r14
    auto* stub = PlaceStub(adapter, loop);
    int32_t rel;
    if (!stub || !Rel32(loop + kLoopExit + 5, stub, &rel)) {
        error = "could not place sidebar layout adapter";
        return false;
    }
    // One write installs both halves. Keep all native branches and their targets in place.
    uint8_t patch[kLoopExit + kLoadSize];
    memcpy(patch, loop, sizeof(patch));
    patch[kLayoutFlag] = 0;
    patch[kLoopExit] = 0xe8;
    memcpy(patch + kLoopExit + 1, &rel, sizeof(rel));
    memset(patch + kLoopExit + 5, 0x90, kLoadSize - 5);
    if (!WriteCode(loop, patch, sizeof(patch))) {
        error = "could not write sidebar rebuild";
        return false;
    }
    deferredFlag = loop + kLayoutFlag;
    return true;
}
} // namespace sidebar

void InstallSidebarLayout(HMODULE self, const locate::Image& img) {
    if (!IniOnLogged(self, "speed", "batch_sidebar_layout", false, "sidebar_layout"))
        return;
    std::string error;
    if (!sidebar::Install(img, error))
        Log(LogLevel::Error, "sidebar_layout", "%s", error.c_str());
    else
        Log(LogLevel::Info, "sidebar_layout", "batched layout installed");
}
