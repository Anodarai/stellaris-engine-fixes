// Native in-game autoupdate dialog controller.
// Shows CPopupMessageYesNo / CPopupMessageOK on the active CGameIdler (main menu or in-game)
// when sef-updater.exe sends a prompt request over the startup pipe.
// Included by dllmain.cpp inside its anonymous namespace, before core/update_startup.inl.

using UpdateIdlerIdleFn = void(__fastcall*)(uint8_t* idler, bool updateApp);
using UpdateDialogActionFn = void(__fastcall*)(void* dialog);
using UpdateDialogDestroyFn = void*(__fastcall*)(void* dialog, unsigned flags);

bool g_updateUiReady = false;
updatedialog::Locations g_updateUi;
UpdateIdlerIdleFn g_origUpdateIdlerIdle = nullptr;
UpdateDialogDestroyFn g_origYesNoDestroy = nullptr;
UpdateDialogActionFn g_origYesNoAccept = nullptr;
UpdateDialogActionFn g_origYesNoDecline = nullptr;
UpdateDialogDestroyFn g_origOkDestroy = nullptr;
UpdateDialogActionFn g_origOkAccept = nullptr;

std::mutex g_updateUiLock;
std::condition_variable g_updateUiCv;
std::atomic<bool> g_updateUiPending{false};
std::atomic<bool> g_updateUiDisabled{false};
updatedialog::PromptRequest g_updateUiRequest;
updatedialog::PromptResult g_updateUiResult = updatedialog::PromptResult::Pending;
void* g_updateActiveDialog = nullptr; // main thread only

void CompleteUpdatePrompt(updatedialog::PromptResult result) {
    {
        std::lock_guard<std::mutex> lock(g_updateUiLock);
        g_updateUiResult = result;
        g_updateUiRequest = {};
        g_updateUiPending.store(false, std::memory_order_release);
    }
    g_updateUiCv.notify_all();
}

bool OpenUpdatePopupSeh(uint8_t* idler, updatedialog::PromptKind kind, const game::String* title,
                        const game::String* body, void** outDialog) {
    *outDialog = nullptr;
    __try {
        const size_t size = (kind == updatedialog::PromptKind::YesNo) ? g_updateUi.yesNoSize : g_updateUi.okSize;
        void* memory = reinterpret_cast<void* (*)(size_t)>(g_updateUi.allocate)(size);
        if (!memory)
            return false;
        void* dialog = nullptr;
        if (kind == updatedialog::PromptKind::YesNo) {
            // 64 zero bytes is an empty callback for both 4.5.x boost::function (vtable ptr at +0 == 0)
            // and 4.6.x MSVC std::function (impl ptr at +0x38 == 0).
            alignas(16) uint8_t emptyYes[64]{};
            alignas(16) uint8_t emptyNo[64]{};
            using YesNoCtor = void*(__fastcall*)(void*, const game::String*, const game::String*, const void*,
                                                 const void*, int, int);
            dialog = reinterpret_cast<YesNoCtor>(g_updateUi.yesNoCtor)(
                memory, title, body, emptyYes, emptyNo, g_updateUi.popupLayer, g_updateUi.popupPriority);
        } else {
            using OkCtor = void*(__fastcall*)(void*, const game::String*, const game::String*, int, int);
            dialog = reinterpret_cast<OkCtor>(g_updateUi.okCtor)(memory, title, body, g_updateUi.popupLayer,
                                                                 g_updateUi.popupPriority);
        }
        if (!dialog)
            return false;
        reinterpret_cast<int(__fastcall*)(void*, void*)>(g_updateUi.addUpdateable)(idler, dialog);
        *outDialog = dialog;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *outDialog = nullptr;
        return false;
    }
}

void __fastcall UpdateDialogIdlerIdleHook(uint8_t* idler, bool updateApp) {
    g_origUpdateIdlerIdle(idler, updateApp);
    if (!g_updateUiPending.load(std::memory_order_acquire))
        return;
    if (g_updateActiveDialog || !idler || !g_updateUi.currentIdler || *g_updateUi.currentIdler != idler)
        return;

    updatedialog::PromptRequest request;
    {
        std::lock_guard<std::mutex> lock(g_updateUiLock);
        if (g_updateUiResult != updatedialog::PromptResult::Pending ||
            g_updateUiRequest.kind == updatedialog::PromptKind::None) {
            g_updateUiPending.store(false, std::memory_order_release);
            return;
        }
        request = g_updateUiRequest;
    }

    if (g_updateUiDisabled.load(std::memory_order_acquire)) {
        CompleteUpdatePrompt(updatedialog::PromptResult::Fallback);
        return;
    }

    const game::String titleStr = game::Borrow(request.title);
    const game::String bodyStr = game::Borrow(request.body);
    void* dialog = nullptr;
    if (OpenUpdatePopupSeh(idler, request.kind, &titleStr, &bodyStr, &dialog) && dialog) {
        g_updateActiveDialog = dialog;
    } else {
        g_updateUiDisabled.store(true, std::memory_order_release);
        Log(LogLevel::Warn, "updates", "native update dialog failed; falling back to Windows dialog");
        CompleteUpdatePrompt(updatedialog::PromptResult::Fallback);
    }
}

void __fastcall UpdateYesNoAcceptHook(void* dialog) {
    g_origYesNoAccept(dialog);
    if (dialog && dialog == g_updateActiveDialog) {
        g_updateActiveDialog = nullptr;
        CompleteUpdatePrompt(updatedialog::PromptResult::Yes);
    }
}

void __fastcall UpdateYesNoDeclineHook(void* dialog) {
    g_origYesNoDecline(dialog);
    if (dialog && dialog == g_updateActiveDialog) {
        g_updateActiveDialog = nullptr;
        CompleteUpdatePrompt(updatedialog::PromptResult::No);
    }
}

void* __fastcall UpdateYesNoDestroyHook(void* dialog, unsigned flags) {
    // If destroyed without Accept/Decline (e.g. switching from main menu to game),
    // clearing g_updateActiveDialog lets UpdateDialogIdlerIdleHook re-open it on the new idler.
    if (dialog && dialog == g_updateActiveDialog)
        g_updateActiveDialog = nullptr;
    return g_origYesNoDestroy(dialog, flags);
}

void __fastcall UpdateOkAcceptHook(void* dialog) {
    g_origOkAccept(dialog);
    if (dialog && dialog == g_updateActiveDialog) {
        g_updateActiveDialog = nullptr;
        CompleteUpdatePrompt(updatedialog::PromptResult::Ok);
    }
}

void* __fastcall UpdateOkDestroyHook(void* dialog, unsigned flags) {
    if (dialog && dialog == g_updateActiveDialog)
        g_updateActiveDialog = nullptr;
    return g_origOkDestroy(dialog, flags);
}

updatedialog::PromptResult ShowNativeUpdatePrompt(const updatedialog::PromptRequest& request) {
    if (!g_updateUiReady || g_updateUiDisabled.load(std::memory_order_acquire))
        return updatedialog::PromptResult::Fallback;
    std::unique_lock<std::mutex> lock(g_updateUiLock);
    g_updateUiRequest = request;
    g_updateUiResult = updatedialog::PromptResult::Pending;
    g_updateUiPending.store(true, std::memory_order_release);
    g_updateUiCv.wait(lock, [] { return g_updateUiResult != updatedialog::PromptResult::Pending; });
    return g_updateUiResult;
}

void InstallUpdateDialog(HMODULE self, const locate::Image& img) {
#if defined(SEF_PROXY_WINMM) && !defined(SEF_DEV_STATS)
    if (!IniInt(self, "updates", "check_on_startup", 1) || g_headless.enabled)
        return;
    std::string error;
    if (!updatedialog::LocateUpdateDialog(img, g_updateUi, error)) {
        Log(LogLevel::Warn, "updates", "native update dialog unavailable (%s); using Windows dialog", error.c_str());
        return;
    }
    const uint32_t gid = g_hooks.BeginGroup("update_dialog");
    if (!RegisterJumpHook("update_dialog", g_updateUi.idlerIdle, 14,
                          reinterpret_cast<void*>(&UpdateDialogIdlerIdleHook),
                          reinterpret_cast<void**>(&g_origUpdateIdlerIdle), hooks::Role::Around, hooks::kFlagNone, 0,
                          gid) ||
        !RegisterVtableHook("update_dialog", g_updateUi.yesNoDestroySlot, g_updateUi.yesNoDestroy,
                            reinterpret_cast<void*>(&UpdateYesNoDestroyHook),
                            reinterpret_cast<void**>(&g_origYesNoDestroy), hooks::Role::Around, hooks::kFlagNone, 0,
                            gid) ||
        !RegisterVtableHook("update_dialog", g_updateUi.yesNoAcceptSlot, g_updateUi.yesNoAccept,
                            reinterpret_cast<void*>(&UpdateYesNoAcceptHook),
                            reinterpret_cast<void**>(&g_origYesNoAccept), hooks::Role::Around, hooks::kFlagNone, 0,
                            gid) ||
        !RegisterVtableHook("update_dialog", g_updateUi.yesNoDeclineSlot, g_updateUi.yesNoDecline,
                            reinterpret_cast<void*>(&UpdateYesNoDeclineHook),
                            reinterpret_cast<void**>(&g_origYesNoDecline), hooks::Role::Around, hooks::kFlagNone, 0,
                            gid) ||
        !RegisterVtableHook("update_dialog", g_updateUi.okDestroySlot, g_updateUi.okDestroy,
                            reinterpret_cast<void*>(&UpdateOkDestroyHook), reinterpret_cast<void**>(&g_origOkDestroy),
                            hooks::Role::Around, hooks::kFlagNone, 0, gid) ||
        !RegisterVtableHook("update_dialog", g_updateUi.okAcceptSlot, g_updateUi.okAccept,
                            reinterpret_cast<void*>(&UpdateOkAcceptHook), reinterpret_cast<void**>(&g_origOkAccept),
                            hooks::Role::Around, hooks::kFlagNone, 0, gid)) {
        g_hooks.AbortGroup(gid);
        Log(LogLevel::Warn, "updates", "could not hook native update dialog; using Windows dialog");
        return;
    }
    g_updateUiReady = true;
    Log(LogLevel::Info, "updates",
        "native update dialog on: CGameIdler::Idle +%llX, CPopupMessageOK +%llX (0x%zX), "
        "CPopupMessageYesNo +%llX (0x%zX)",
        Rva(g_updateUi.idlerIdle), Rva(g_updateUi.okCtor), g_updateUi.okSize, Rva(g_updateUi.yesNoCtor),
        g_updateUi.yesNoSize);
#else
    (void)self;
    (void)img;
#endif
}
