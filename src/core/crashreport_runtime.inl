namespace crashreport_runtime {

constexpr wchar_t kReporterExe[] = L"sef-crash-reporter.exe";
constexpr size_t kPathLimit = 1024;
wchar_t g_reporterExe[kPathLimit]{};
wchar_t g_commandPrefix[128]{};
using LaunchFn = void(__fastcall*)(void*, const game::String*);
LaunchFn g_originalLaunch = nullptr;

bool StartCompanion(const game::String* folder) {
    // The game invokes this on its crash reporting thread. Use bounded stack buffers and
    // avoid allocations, logger locks and game calls on the fault path.
    wchar_t command[kPathLimit + std::size(g_commandPrefix)];
    const size_t prefixSize = wcslen(g_commandPrefix);
    memcpy(command, g_commandPrefix, prefixSize * sizeof(wchar_t));
    wchar_t* path = command + prefixSize;
    int length = 0;
    __try {
        const size_t bytes = folder->size;
        if (!bytes || bytes > kPathLimit || bytes > folder->cap)
            return false;
        length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, folder->data(), static_cast<int>(bytes),
                                     path, static_cast<int>(kPathLimit - 2));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    while (length > 0 && (path[length - 1] == L'/' || path[length - 1] == L'\\'))
        --length;
    if (!length)
        return false;
    for (int i = 0; i < length; ++i) {
        if (path[i] < L' ' || path[i] == L'"')
            return false;
    }
    path[length] = L'"';
    path[length + 1] = L'\0';

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(g_reporterExe, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
        return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

void __fastcall LaunchHook(void* reporter, const game::String* folder) {
    if (!StartCompanion(folder))
        g_originalLaunch(reporter, folder);
}

void Install(HMODULE self, const locate::Image& img) {
    if (!IniOnLogged(self, "crash_reporting", "github_reporter", true, "crash_reporting"))
        return;
    DWORD length = GetModuleFileNameW(self, g_reporterExe, static_cast<DWORD>(std::size(g_reporterExe)));
    if (!length || length >= std::size(g_reporterExe))
        return;
    wchar_t* name = wcsrchr(g_reporterExe, L'\\');
    if (!name || wcscpy_s(name + 1, std::size(g_reporterExe) - (name + 1 - g_reporterExe), kReporterExe))
        return;
    DWORD attributes = GetFileAttributesW(g_reporterExe);
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        Log(LogLevel::Info, "crash_reporting", "sef-crash-reporter.exe missing; using the game's reporter");
        return;
    }
    if (swprintf_s(g_commandPrefix, L"sef-crash-reporter.exe --report %hs \"", SEF_RELEASE_VERSION) < 0)
        return;
    std::string error;
    uint8_t* call = crashreport::LocateLaunch(img, error);
    if (!call) {
        Log(LogLevel::Warn, "crash_reporting", "%s; using the game's reporter", error.c_str());
        return;
    }
    if (RegisterCallHook("crash_reporting", call, reinterpret_cast<void*>(&LaunchHook),
                         reinterpret_cast<void**>(&g_originalLaunch)))
        Log(LogLevel::Info, "crash_reporting", "GitHub reporter hook staged at +0x%llx", Rva(call));
}

} // namespace crashreport_runtime
