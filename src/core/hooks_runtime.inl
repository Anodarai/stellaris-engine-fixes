// Win32 backend for hooks::Registry and hubs::HubRegistry, plus ergonomic registration helpers
// and source-compatible wrappers for InstallJumpHook / SwapVtableSlot / RedirectCall / HookImport.
// Included by dllmain.cpp inside its anonymous namespace after WriteCodeRaw, AllocFar, PlaceStub
// and Rel32.

hooks::Registry g_hooks;
hubs::HubRegistry g_hubs;
bool g_hooksInitialized = false;
bool g_frameHubStaged = false;
bool g_turnTickHubStaged = false;
bool g_renderFrameHubStaged = false;
bool g_consoleHubStaged = false;
bool g_saveHubStaged = false;
bool g_guiReloadHubStaged = false;

void ResetHooksForTest(const uint8_t* begin, const uint8_t* end) {
    g_hooks.ForgetRange(begin, end);
    g_hubs.Reset();
    g_frameHubStaged = false;
    g_turnTickHubStaged = false;
    g_renderFrameHubStaged = false;
    g_consoleHubStaged = false;
    g_saveHubStaged = false;
    g_guiReloadHubStaged = false;
}

void HubFaultLog(const char* hub, const char* owner, void*) {
    Log(LogLevel::Error, owner && *owner ? owner : "hubs",
        "memory fault in %s callback; subscriber disabled from next call", hub ? hub : "unknown");
}

void HookBackendLog(bool isError, const char* msg, void*) {
    Log(isError ? LogLevel::Error : LogLevel::Info, "hooks", "%s", msg ? msg : "");
}

uint8_t* CreateJumpTrampoline(uint8_t* target, size_t stolen) {
    constexpr size_t kJmpSize = 14;
    if (!target || stolen < kJmpSize || stolen > 32)
        return nullptr;
    uint8_t* tramp = AllocFar(64);
    if (!tramp)
        return nullptr;
    uint8_t orig[32];
    locate::OriginalBytes(target, stolen, orig);
    memcpy(tramp, orig, stolen);
    uint8_t* jmp = tramp + stolen;
    jmp[0] = 0xFF;
    jmp[1] = 0x25;
    memset(jmp + 2, 0, 4);
    const uintptr_t resume = reinterpret_cast<uintptr_t>(target) + stolen;
    memcpy(jmp + 6, &resume, sizeof(resume));
    return tramp;
}

bool WritePointerSlot(uintptr_t* slot, void* value) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old))
        return false;
    const uintptr_t addr = reinterpret_cast<uintptr_t>(value);
    locate::RecordPatch(reinterpret_cast<uint8_t*>(slot), &addr, sizeof(addr));
    *slot = addr;
    VirtualProtect(slot, sizeof(*slot), old, &old);
    return true;
}

void* HookInstallTarget(hooks::Kind kind, uint8_t* target, size_t size, const uint8_t* expected, void* initialHead,
                        void* prebuiltOriginal, void** auxOut, void*) {
    switch (kind) {
    case hooks::Kind::Jump: {
        uint8_t* tramp = prebuiltOriginal ? static_cast<uint8_t*>(prebuiltOriginal)
                                          : CreateJumpTrampoline(target, size);
        if (!tramp)
            return nullptr;
        uint8_t patch[32];
        memset(patch, 0x90, size);
        patch[0] = 0xFF;
        patch[1] = 0x25;
        memset(patch + 2, 0, 4);
        const uintptr_t head = reinterpret_cast<uintptr_t>(initialHead);
        memcpy(patch + 6, &head, sizeof(head));
        if (!WriteCodeRaw(target, patch, size))
            return nullptr;
        return tramp;
    }
    case hooks::Kind::CallSite: {
        uint8_t orig[5];
        locate::OriginalBytes(target, sizeof(orig), orig);
        if (orig[0] != 0xE8)
            return nullptr;
        void* origCallee = target + 5 + locate::Disp32(orig + 1);
        Code code;
        code.JumpTo(initialHead);
        uint8_t* stub = PlaceStub(code, target);
        int32_t rel = 0;
        if (!stub || !Rel32(target + 5, stub, &rel) || !WriteCodeRaw(target + 1, &rel, sizeof(rel)))
            return nullptr;
        if (auxOut)
            *auxOut = stub;
        return origCallee;
    }
    case hooks::Kind::Vtable: {
        auto* slot = reinterpret_cast<uintptr_t*>(target);
        if (expected && *slot != reinterpret_cast<uintptr_t>(expected))
            return nullptr;
        void* orig = reinterpret_cast<void*>(*slot);
        if (!WritePointerSlot(slot, initialHead))
            return nullptr;
        return orig;
    }
    case hooks::Kind::Import: {
        auto* slot = reinterpret_cast<uintptr_t*>(target);
        void* orig = reinterpret_cast<void*>(*slot);
        if (!WritePointerSlot(slot, initialHead))
            return nullptr;
        return orig;
    }
    case hooks::Kind::InlinePatch:
        return nullptr;
    }
    return nullptr;
}

bool HookSetHead(hooks::Kind kind, uint8_t* target, void* aux, void* newHead, void*) {
    switch (kind) {
    case hooks::Kind::Jump: {
        const uintptr_t head = reinterpret_cast<uintptr_t>(newHead);
        return WriteCodeRaw(target + 6, &head, sizeof(head));
    }
    case hooks::Kind::CallSite: {
        auto* stub = static_cast<uint8_t*>(aux);
        if (!stub)
            return false;
        const uintptr_t head = reinterpret_cast<uintptr_t>(newHead);
        memcpy(stub + 6, &head, sizeof(head));
        FlushInstructionCache(GetCurrentProcess(), stub + 6, sizeof(head));
        return true;
    }
    case hooks::Kind::Vtable:
    case hooks::Kind::Import:
        return WritePointerSlot(reinterpret_cast<uintptr_t*>(target), newHead);
    case hooks::Kind::InlinePatch:
        return false;
    }
    return false;
}

bool HookRemoveTarget(hooks::Kind kind, uint8_t* target, size_t size, void* original, void*, void*) {
    switch (kind) {
    case hooks::Kind::Jump:
        return original && WriteCodeRaw(target, original, size);
    case hooks::Kind::CallSite: {
        int32_t rel = 0;
        return original && Rel32(target + 5, original, &rel) && WriteCodeRaw(target + 1, &rel, sizeof(rel));
    }
    case hooks::Kind::Vtable:
    case hooks::Kind::Import:
        return WritePointerSlot(reinterpret_cast<uintptr_t*>(target), original);
    case hooks::Kind::InlinePatch:
        return false;
    }
    return false;
}

void EnsureHooksInitialized() {
    if (g_hooksInitialized)
        return;
    g_hooksInitialized = true;
    g_hooks.SetBackend({&HookInstallTarget, &HookSetHead, &HookRemoveTarget, &HookBackendLog, nullptr});
    g_hubs.SetFaultHandler(&HubFaultLog, nullptr);
}

// Overwrites game code outside hook targets (inline instruction edits, numeric blocks, restores).
bool WriteCode(uint8_t* at, const void* bytes, size_t n) {
    EnsureHooksInitialized();
    if (!g_hooks.RecordInlinePatch(at, n, "inline"))
        return false;
    if (!WriteCodeRaw(at, bytes, n))
        return false;
    if (!locate::PatchedBy(at, n))
        g_hooks.ForgetInlinePatch(at, n);
    return true;
}

uint8_t* FindImportSlot(const char* dll, const char* function) {
    auto base = reinterpret_cast<uint8_t*>(g_base);
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress)
        return nullptr;
    for (auto d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
        if (_stricmp(reinterpret_cast<const char*>(base + d->Name), dll) != 0 || !d->OriginalFirstThunk)
            continue;
        auto names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
        auto slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
                continue;
            auto byName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (strcmp(byName->Name, function) == 0)
                return reinterpret_cast<uint8_t*>(&slots->u1.Function);
        }
    }
    return nullptr;
}

bool RegisterJumpHook(const char* owner, uint8_t* target, size_t stolen, void* hook, void** outNext,
                      hooks::Role role = hooks::Role::Around, uint32_t flags = hooks::kFlagNone,
                      int32_t priority = 0, uint32_t groupId = 0) {
    EnsureHooksInitialized();
    hooks::Request req;
    req.kind = hooks::Kind::Jump;
    req.target = target;
    req.size = stolen;
    req.detour = hook;
    req.outNext = outNext;
    req.role = role;
    req.priority = priority;
    req.flags = flags;
    req.owner = owner;
    req.groupId = groupId;
    return g_hooks.Add(req);
}

bool RegisterVtableHook(const char* owner, uintptr_t* slot, const uint8_t* expected, void* hook, void** outNext,
                        hooks::Role role = hooks::Role::Around, uint32_t flags = hooks::kFlagNone,
                        int32_t priority = 0, uint32_t groupId = 0) {
    EnsureHooksInitialized();
    hooks::Request req;
    req.kind = hooks::Kind::Vtable;
    req.target = reinterpret_cast<uint8_t*>(slot);
    req.size = sizeof(*slot);
    req.detour = hook;
    req.outNext = outNext;
    req.expected = expected;
    req.role = role;
    req.priority = priority;
    req.flags = flags;
    req.owner = owner;
    req.groupId = groupId;
    return g_hooks.Add(req);
}

bool RegisterCallHook(const char* owner, uint8_t* callSite, void* hook, void** outNext,
                      hooks::Role role = hooks::Role::Around, uint32_t flags = hooks::kFlagNone,
                      int32_t priority = 0, uint32_t groupId = 0) {
    EnsureHooksInitialized();
    hooks::Request req;
    req.kind = hooks::Kind::CallSite;
    req.target = callSite;
    req.size = 5;
    req.detour = hook;
    req.outNext = outNext;
    req.role = role;
    req.priority = priority;
    req.flags = flags;
    req.owner = owner;
    req.groupId = groupId;
    return g_hooks.Add(req);
}

bool RegisterImportHook(const char* owner, const char* dll, const char* function, void* hook, void** outNext,
                        hooks::Role role = hooks::Role::Around, uint32_t flags = hooks::kFlagNone,
                        int32_t priority = 0, uint32_t groupId = 0) {
    EnsureHooksInitialized();
    uint8_t* slot = FindImportSlot(dll, function);
    if (!slot)
        return false;
    hooks::Request req;
    req.kind = hooks::Kind::Import;
    req.target = slot;
    req.size = sizeof(void*);
    req.detour = hook;
    req.outNext = outNext;
    req.role = role;
    req.priority = priority;
    req.flags = flags;
    req.owner = owner;
    req.groupId = groupId;
    return g_hooks.Add(req);
}

// Legacy wrappers routed through g_hooks.

uint8_t* InstallJumpHook(uint8_t* target, size_t stolen, void* hook, uint32_t groupId = 0) {
    EnsureHooksInitialized();
    uint8_t* tramp = CreateJumpTrampoline(target, stolen);
    if (!tramp)
        return nullptr;
    hooks::Request req;
    req.kind = hooks::Kind::Jump;
    req.target = target;
    req.size = stolen;
    req.detour = hook;
    req.prebuiltOriginal = tramp;
    req.role = hooks::Role::Replace;
    req.flags = hooks::kFlagDirectOriginal;
    req.owner = "legacy_jump";
    req.groupId = groupId;
    if (!g_hooks.Add(req))
        return nullptr;
    return tramp;
}

bool SwapVtableSlot(uintptr_t* slot, const uint8_t* expected, void* hook) {
    EnsureHooksInitialized();
    hooks::Request req;
    req.kind = hooks::Kind::Vtable;
    req.target = reinterpret_cast<uint8_t*>(slot);
    req.size = sizeof(*slot);
    req.detour = hook;
    req.expected = expected;
    req.role = hooks::Role::Replace;
    req.flags = hooks::kFlagDirectOriginal;
    req.owner = "legacy_vtable";
    return g_hooks.Add(req);
}

bool RedirectCall(uint8_t* call, const void* hook) {
    EnsureHooksInitialized();
    hooks::Request req;
    req.kind = hooks::Kind::CallSite;
    req.target = call;
    req.size = 5;
    req.detour = const_cast<void*>(hook);
    req.role = hooks::Role::Replace;
    req.flags = hooks::kFlagDirectOriginal;
    req.owner = "legacy_call";
    return g_hooks.Add(req);
}

bool HookImport(const char* dll, const char* function, void* hook, void** original) {
    return RegisterImportHook("import", dll, function, hook, original, hooks::Role::Around);
}

bool HookKernel32Import(const char* function, void* hook, void** original) {
    return HookImport("KERNEL32.dll", function, hook, original);
}
