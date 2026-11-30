// Called on a new thread. User32 and process creation run after DLL initialization.
DWORD WINAPI StartupNoticeAndUpdate(void* self) {
    const auto& result = gameversion::g_hostBuild;
    if (!result.build) {
        wchar_t message[512];
        swprintf_s(message, L"Stellaris Engine Fixes %hs cannot verify this copy of stellaris.exe.\n"
                            L"SHA-256: %hs\n\n"
                            L"Stellaris will continue with all Engine Fixes patches off.",
                   SEF_RELEASE_VERSION, result.error ? "unavailable" : result.hash);
        MessageBoxW(nullptr, message, L"Unsupported Stellaris build",
                    MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
    }

#if defined(SEF_PROXY_WINMM) && !defined(SEF_DEV_STATS)
    HMODULE module = static_cast<HMODULE>(self);
    std::wstring folder(32768, L'\0');
    const DWORD length = GetModuleFileNameW(module, folder.data(), static_cast<DWORD>(folder.size()));
    if (!length || length >= folder.size())
        return 0;
    folder.resize(length);
    const size_t slash = folder.rfind(L'\\');
    if (slash == std::wstring::npos)
        return 0;
    folder.resize(slash + 1);
    const std::wstring ini = folder + L"stellaris-engine-fixes.ini";
    if (!GetPrivateProfileIntW(L"updates", L"check_on_startup", 1, ini.c_str()))
        return 0;
    const std::wstring updater = folder + L"sef-updater.exe";
    if (GetFileAttributesW(updater.c_str()) == INVALID_FILE_ATTRIBUTES) {
        Log(LogLevel::Info, "updates", "sef-updater.exe not installed");
        return 0;
    }

    FILETIME created, exited, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return 0;
    ULARGE_INTEGER time{};
    time.LowPart = created.dwLowDateTime;
    time.HighPart = created.dwHighDateTime;
    wchar_t arguments[128];
    swprintf_s(arguments, L"\" --check %lu %llu %hs", GetCurrentProcessId(), time.QuadPart, SEF_RELEASE_VERSION);
    std::wstring command = L"\"" + updater + arguments;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(updater.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                        &process)) {
        Log(LogLevel::Warn, "updates", "could not start sef-updater.exe (Windows error %lu)", GetLastError());
        return 0;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
#else
    (void)self;
#endif
    return 0;
}

void StartNoticeAndUpdate(HMODULE self) {
#if !defined(SEF_PROXY_WINMM) || defined(SEF_DEV_STATS)
    if (gameversion::g_hostBuild.build)
        return;
#endif
    // Start asynchronously. This thread's entry point cannot run until loader notifications finish.
    HANDLE thread = CreateThread(nullptr, 0, &StartupNoticeAndUpdate, self, 0, nullptr);
    if (thread)
        CloseHandle(thread);
    else
        Log(LogLevel::Error, "startup", "could not start the startup notification thread (Windows error %lu)",
            GetLastError());
}
