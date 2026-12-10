// Called on a new thread. User32 and process creation run after DLL initialization.

#if defined(SEF_PROXY_WINMM) && !defined(SEF_DEV_STATS)
extern "C" BOOLEAN WINAPI SystemFunction036(PVOID RandomBuffer, ULONG RandomBufferLength);

bool WritePipeAll(HANDLE pipe, HANDLE event, const char* data, size_t length) {
    size_t writtenTotal = 0;
    while (writtenTotal < length) {
        OVERLAPPED ov{};
        ov.hEvent = event;
        ResetEvent(event);
        DWORD written = 0;
        const DWORD chunk = static_cast<DWORD>(length - writtenTotal);
        if (!WriteFile(pipe, data + writtenTotal, chunk, &written, &ov)) {
            if (GetLastError() != ERROR_IO_PENDING)
                return false;
            if (!GetOverlappedResult(pipe, &ov, &written, TRUE))
                return false;
        }
        if (written == 0)
            return false;
        writtenTotal += written;
    }
    return true;
}

bool ReadPipeLine(HANDLE pipe, HANDLE event, std::string& buffer, std::string& line) {
    for (;;) {
        const size_t nl = buffer.find('\n');
        if (nl != std::string::npos) {
            line.assign(buffer.data(), nl);
            buffer.erase(0, nl + 1);
            return true;
        }
        if (buffer.size() > updatedialog::kMaxWireLine)
            return false;
        char chunk[512];
        OVERLAPPED ov{};
        ov.hEvent = event;
        ResetEvent(event);
        DWORD got = 0;
        if (!ReadFile(pipe, chunk, sizeof(chunk), &got, &ov)) {
            if (GetLastError() != ERROR_IO_PENDING)
                return false;
            if (!GetOverlappedResult(pipe, &ov, &got, TRUE))
                return false;
        }
        if (got == 0)
            return false;
        buffer.append(chunk, got);
    }
}

void ServeUpdatePipe(HANDLE pipe, HANDLE event) {
    std::string buffer;
    std::string line;
    while (ReadPipeLine(pipe, event, buffer, line)) {
        updatedialog::PromptRequest request;
        updatedialog::PromptResult result = updatedialog::PromptResult::Fallback;
        if (updatedialog::ParseRequest(line, request))
            result = ShowNativeUpdatePrompt(request);
        const char* response = updatedialog::FormatResponse(result);
        if (!WritePipeAll(pipe, event, response, std::strlen(response)))
            break;
    }
    DisconnectNamedPipe(pipe);
}
#endif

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
    if (!IniInt(module, "updates", "check_on_startup", 1))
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

    HANDLE pipe = INVALID_HANDLE_VALUE;
    HANDLE pipeEvent = nullptr;
    OVERLAPPED connectOv{};
    bool pendingConnect = false;
    std::wstring pipeShortName;
    if (g_updateUiReady) {
        uint64_t token = 0;
        if (!SystemFunction036(&token, sizeof(token))) {
            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            token = static_cast<uint64_t>(qpc.QuadPart) ^ (GetTickCount64() << 17);
        }
        wchar_t shortName[96];
        swprintf_s(shortName, L"sef-updater-%lu-%016llx", GetCurrentProcessId(),
                   static_cast<unsigned long long>(token));
        std::wstring fullPipe = std::wstring(L"\\\\.\\pipe\\") + shortName;
        pipeEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (pipeEvent) {
            pipe = CreateNamedPipeW(
                fullPipe.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 4096, 4096, 0,
                nullptr);
            if (pipe != INVALID_HANDLE_VALUE) {
                connectOv.hEvent = pipeEvent;
                if (ConnectNamedPipe(pipe, &connectOv)) {
                    pipeShortName = shortName;
                } else {
                    const DWORD err = GetLastError();
                    if (err == ERROR_IO_PENDING) {
                        pendingConnect = true;
                        pipeShortName = shortName;
                    } else if (err == ERROR_PIPE_CONNECTED) {
                        pipeShortName = shortName;
                    } else {
                        CloseHandle(pipe);
                        pipe = INVALID_HANDLE_VALUE;
                    }
                }
            }
            if (pipe == INVALID_HANDLE_VALUE) {
                CloseHandle(pipeEvent);
                pipeEvent = nullptr;
            }
        }
    }

    wchar_t baseArgs[160];
    swprintf_s(baseArgs, L"\" --check %lu %llu %hs", GetCurrentProcessId(), time.QuadPart, SEF_RELEASE_VERSION);
    std::wstring arguments = baseArgs;
    if (!result.build)
        arguments += L" --unsupported";
    if (!pipeShortName.empty()) {
        arguments += L" --pipe ";
        arguments += pipeShortName;
    }
    std::wstring command = L"\"" + updater + arguments;
    PROCESS_INFORMATION process{};
    bool launched = false;
    // Prefer System32 over the game folder so Steam's overlay (or MessageBox) in sef-updater.exe
    // loads System32\winmm.dll instead of locking our proxy winmm.dll.
    SIZE_T attrSize = 0;
    if (!InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize) &&
        GetLastError() == ERROR_INSUFFICIENT_BUFFER && attrSize > 0) {
        std::vector<uint8_t> attrBuf(attrSize);
        auto* attrList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrBuf.data());
        if (InitializeProcThreadAttributeList(attrList, 1, 0, &attrSize)) {
            DWORD64 policy = PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_PREFER_SYSTEM32_ALWAYS_ON;
            if (UpdateProcThreadAttribute(attrList, 0, PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY, &policy,
                                          sizeof(policy), nullptr, nullptr)) {
                STARTUPINFOEXW startupEx{};
                startupEx.StartupInfo.cb = sizeof(startupEx);
                startupEx.lpAttributeList = attrList;
                std::wstring cmdCopy = command;
                launched = CreateProcessW(updater.c_str(), cmdCopy.data(), nullptr, nullptr, FALSE,
                                          EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startupEx.StartupInfo,
                                          &process) != 0;
            }
            DeleteProcThreadAttributeList(attrList);
        }
    }
    if (!launched) {
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        launched = CreateProcessW(updater.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                                  &startup, &process) != 0;
    }
    if (!launched) {
        Log(LogLevel::Warn, "updates", "could not start sef-updater.exe (Windows error %lu)", GetLastError());
        if (pipe != INVALID_HANDLE_VALUE) {
            CancelIoEx(pipe, nullptr);
            CloseHandle(pipe);
        }
        if (pipeEvent)
            CloseHandle(pipeEvent);
        return 0;
    }
    CloseHandle(process.hThread);
    if (pipe != INVALID_HANDLE_VALUE) {
        if (pendingConnect) {
            HANDLE handles[2] = {pipeEvent, process.hProcess};
            const DWORD wait = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
            DWORD dummy = 0;
            if (wait == WAIT_OBJECT_0 && GetOverlappedResult(pipe, &connectOv, &dummy, FALSE)) {
                ServeUpdatePipe(pipe, pipeEvent);
            } else {
                CancelIoEx(pipe, &connectOv);
                GetOverlappedResult(pipe, &connectOv, &dummy, TRUE);
            }
        } else {
            ServeUpdatePipe(pipe, pipeEvent);
        }
        CloseHandle(pipe);
        CloseHandle(pipeEvent);
    }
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
    // On its own thread, once the game runs (StartThreadWhenGameRuns: not from DllMain).
    StartThreadWhenGameRuns(&StartupNoticeAndUpdate, self, "startup notification");
}
