// [headless]: the game simulates without drawing, and optionally runs on chosen processors.
// Included by dllmain.cpp inside its anonymous namespace, after bench_runtime.inl, whose
// RenderFrame and CheckTick hooks it uses. See re/headless.md.
//
// enabled=1 (off by default) stops every in-game frame from drawing:
//   - CInGameIdler::RenderInternal returns at once. That is what it does itself while the load
//     screen is shown, or when no frame is due yet; nothing after it in the frame reads what it
//     draws. The present (and with it vsync) is part of it.
//   - frames drawn from inside the simulation (CGameState::RenderFrame: frame smoothing, between
//     commands, while the AI's parallel update runs) are all skipped, as when no frame is due.
//   - the frame limiter's cap (g_vMaxFPS) is set to 0, so frames don't sleep.
// Everything else in a frame still runs: the command pass with its after-command modifier refresh,
// CheckTick, the UI update and the autosave. The main menu and the load screens draw as usual.
//   draw_every_seconds=5  (default) still lets RenderInternal run once that many seconds have
//                   passed since it last ran. Without drawn frames the process's committed memory
//                   grew by about 0.5 GB per game year on a huge 2300 save (70 GB by 2346), while
//                   a drawing game stayed flat: what a drawn and presented frame releases piles
//                   up. 0: never draw (the old behaviour).
//   hide_window=1   (default) keeps the game's windows hidden: ShowWindow and SetWindowPos called
//                   from stellaris.exe never show a top-level window.
//   device=warp     creates the Direct3D 11 device on WARP (the CPU rasterizer) instead of the GPU.
//   sound=0         (default) no audio: SDL_AUDIODRIVER names a driver SDL doesn't have, so the
//                   game's SDL_AudioInit fails and it runs without an audio device, as on a machine
//                   with none. An SDL_AUDIODRIVER already in the environment is left alone.
// affinity=0-7 (or a mask, 0xFF) runs the process on those logical processors. It applies with or
// without enabled=1. The game sizes its task scheduler from the whole machine whatever the
// affinity, so GetNumUsableThreads then answers what it would on a machine of only those
// processors; threads=N (N >= 1) gives that answer directly instead.
//
// With enabled=1 it also reports what the game is doing, since nothing is shown:
//   status_seconds=5  every so many seconds a "status" line in stellaris-engine-fixes.log: the game
//                     date, days per second since the last line, the speed or "paused", the live
//                     fleets and ships, and the process's memory. 0: none.
//   console=1         (default) the same lines in a console window of the game's own, titled with
//                     the latest. Closing that window ends the game at once, without saving.
//   run_speed=5       set this game speed (1..5) and unpause once each save is loaded, so a game
//                     started with --continuelastsave runs by itself. 0 (default): leave it paused.

struct HeadlessSettings {
    bool enabled = false;
    bool hideWindow = true;
    bool warp = false;
    bool sound = false;
    uint64_t affinity = 0;
    int threads = 0;
    int statusSeconds = 5;
    bool console = true;
    int runSpeed = 0;
    LONGLONG drawEvery = 0; // QPC ticks between the frames RenderInternal still draws; 0: none
};
HeadlessSettings g_headless;
locate::HeadlessLocations g_headlessAt;

using RenderInternalFn = void(__fastcall*)(void* idler, bool paced);
RenderInternalFn g_origRenderInternal = nullptr;
bool g_headlessFrames = false;
uint64_t g_headlessSkippedRenders = 0;
uint64_t g_headlessDrawnRenders = 0;
LONGLONG g_headlessLastDraw = 0;

bool HeadlessRenderFilter(void*) {
    return !g_headlessFrames;
}

void HeadlessFrame(uint8_t* idler);
void HeadlessFrameCb(uint8_t* idler, void*) {
    HeadlessFrame(idler);
}

void __fastcall RenderInternalHook(void* idler, bool paced) {
    if (g_headlessFrames && GetCurrentThreadId() == g_mainThread) {
        const LONGLONG now = g_headless.drawEvery ? Now() : 0;
        if (!g_headless.drawEvery || now - g_headlessLastDraw < g_headless.drawEvery) {
            ++g_headlessSkippedRenders;
            return;
        }
        // A real frame now and then releases what the skipped ones leave behind (see draw_every_seconds).
        g_headlessLastDraw = now;
        ++g_headlessDrawnRenders;
    }
    g_origRenderInternal(idler, paced);
}

// --- Status ---------------------------------------------------------------------------------------

struct HeadlessStatus {
    LONGLONG every = 0, next = 0, last = 0, start = 0;
    int32_t lastDate = 0;
    bool haveDate = false;
    HANDLE console = nullptr;
    locate::BenchControls controls;
    uint8_t* startedState = nullptr; // the game state run_speed last unpaused
};
HeadlessStatus g_status;

// Live objects in a TPdxRef database: the slots whose pointer is set (engine conventions, AGENTS.md).
int CountLive(uint8_t** db) {
    __try {
        uint8_t* d = db ? *db : nullptr;
        if (!d)
            return -1;
        uint32_t slots = *reinterpret_cast<uint32_t*>(d + 0x20);
        uint8_t* table = *reinterpret_cast<uint8_t**>(d + 0x18);
        int live = 0;
        for (uint32_t i = 0; i < slots; ++i)
            live += *reinterpret_cast<void**>(table + 8 + size_t(i) * 16) != nullptr;
        return live;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

void OpenStatusConsole() {
    if (!AllocConsole())
        return;
    g_status.console = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (g_status.console == INVALID_HANDLE_VALUE)
        g_status.console = nullptr;
    SetConsoleTitleA("Stellaris (headless): loading");
    const char hello[] = "Stellaris runs headless (stellaris-engine-fixes [headless]). A status line follows every "
                         "few seconds once a save is loaded.\nClosing this window ends the game at once, without saving.\n";
    DWORD written;
    if (g_status.console)
        WriteFile(g_status.console, hello, sizeof(hello) - 1, &written, nullptr);
}

void WriteStatus(uint8_t* idler, uint8_t* state, LONGLONG now) {
    int32_t date = 0, speed = -1;
    const bool dated = ReadInt(state + g_bench.stateDate, &date);
    ReadInt(idler + g_bench.idlerSpeed, &speed);
    const bool paused = idler[g_bench.idlerPaused] != 0;
    double rate = 0;
    if (dated && g_status.haveDate && date >= g_status.lastDate && now > g_status.last)
        rate = (date - g_status.lastDate) / 24.0 / Seconds(now - g_status.last);
    PROCESS_MEMORY_COUNTERS memory{};
    memory.cb = sizeof(memory);
    K32GetProcessMemoryInfo(GetCurrentProcess(), &memory, memory.cb);
    char speedText[16];
    if (paused) {
        strcpy_s(speedText, "paused");
    } else {
        sprintf_s(speedText, "speed %d", speed + 1);
    }
    char line[256];
    sprintf_s(line, "%s, %.2f days/s, %s, %d fleets, %d ships, %.1f GB used, %.1f GB committed, up %.0f s",
              dated ? FormatDate(date).c_str() : "no date", rate, speedText,
              g_fleet.fleetDb ? CountLive(g_fleet.fleetDb) : -1, g_fleet.shipDb ? CountLive(g_fleet.shipDb) : -1,
              memory.WorkingSetSize / 1e9, memory.PagefileUsage / 1e9, Seconds(now - g_status.start));
    Log(LogLevel::Info, "status", "%s", line);
    if (g_status.console) {
        char title[300];
        sprintf_s(title, "Stellaris (headless): %s", line);
        SetConsoleTitleA(title);
        strcat_s(line, "\n");
        DWORD written;
        WriteFile(g_status.console, line, static_cast<DWORD>(strlen(line)), &written, nullptr);
    }
    g_status.lastDate = date;
    g_status.haveDate = dated;
    g_status.last = now;
}

// Once per normal frame, from CheckTickHook: the limiter reads the cap later in the same frame.
void HeadlessFrame(uint8_t* idler) {
    if (!g_headlessFrames)
        return;
    if (g_headlessAt.maxFps)
        *g_headlessAt.maxFps = 0.0f;
    uint8_t* state = g_bench.gameState ? *g_bench.gameState : nullptr;
    if (!state || !state[0xA0])
        return; // no game loaded and ready yet
    if (g_headless.runSpeed && state != g_status.startedState && g_autoBench.phase == AutoBenchPhase::Off &&
        !idler[g_bench.idlerMultiplayer]) {
        g_status.startedState = state;
        reinterpret_cast<void (*)(uint8_t*, int)>(g_status.controls.setSpeed)(idler, g_headless.runSpeed - 1);
        const bool running = !idler[g_bench.idlerPaused] || SetBenchPaused(idler, false, g_status.controls);
        Log(running ? LogLevel::Info : LogLevel::Warn, "status", "run_speed: speed %d, %s", g_headless.runSpeed,
            running ? "running" : "the game stayed paused");
    }
    if (!g_status.every)
        return;
    const LONGLONG now = Now();
    if (now < g_status.next)
        return;
    g_status.next = now + g_status.every;
    WriteStatus(idler, state, now);
}

// --- Hidden windows -----------------------------------------------------------------------------

using ShowWindowFn = BOOL(WINAPI*)(HWND, int);
using SetWindowPosFn = BOOL(WINAPI*)(HWND, HWND, int, int, int, int, UINT);
ShowWindowFn g_origShowWindow = nullptr;
SetWindowPosFn g_origSetWindowPos = nullptr;

bool IsTopLevel(HWND w) {
    return w && !(GetWindowLongPtrW(w, GWL_STYLE) & WS_CHILD);
}

BOOL WINAPI ShowWindowHook(HWND w, int cmd) {
    if (IsTopLevel(w))
        cmd = SW_HIDE;
    return g_origShowWindow(w, cmd);
}

BOOL WINAPI SetWindowPosHook(HWND w, HWND after, int x, int y, int cx, int cy, UINT flags) {
    if (IsTopLevel(w) && (flags & SWP_SHOWWINDOW)) {
        flags &= ~SWP_SHOWWINDOW;
        flags |= SWP_HIDEWINDOW;
    }
    return g_origSetWindowPos(w, after, x, y, cx, cy, flags);
}

// --- WARP ---------------------------------------------------------------------------------------

using D3D11CreateDeviceFn = HRESULT(WINAPI*)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*,
                                             UINT, UINT, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
D3D11CreateDeviceFn g_origCreateDevice = nullptr;

// The game creates its swap chain from the factory it enumerated the adapter with, so WARP has to
// come from that same factory.
HRESULT WINAPI CreateDeviceHook(IDXGIAdapter* adapter, D3D_DRIVER_TYPE type, HMODULE software, UINT flags,
                                const D3D_FEATURE_LEVEL* levels, UINT count, UINT sdk, ID3D11Device** device,
                                D3D_FEATURE_LEVEL* got, ID3D11DeviceContext** context) {
    if (!adapter) {
        HRESULT hr = g_origCreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, count, sdk, device, got,
                                        context);
        Log(SUCCEEDED(hr) ? LogLevel::Info : LogLevel::Error, "headless", "Direct3D 11 device on WARP: 0x%08lX",
            static_cast<unsigned long>(hr));
        return hr;
    }
    IDXGIFactory4* factory = nullptr;
    IDXGIAdapter* warp = nullptr;
    HRESULT hr = adapter->GetParent(__uuidof(IDXGIFactory4), reinterpret_cast<void**>(&factory));
    if (SUCCEEDED(hr))
        hr = factory->EnumWarpAdapter(__uuidof(IDXGIAdapter), reinterpret_cast<void**>(&warp));
    if (factory)
        factory->Release();
    if (FAILED(hr)) {
        Log(LogLevel::Error, "headless", "no WARP adapter (0x%08lX); the device is created on the GPU",
            static_cast<unsigned long>(hr));
        return g_origCreateDevice(adapter, type, software, flags, levels, count, sdk, device, got, context);
    }
    hr = g_origCreateDevice(warp, D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, levels, count, sdk, device, got, context);
    warp->Release();
    Log(SUCCEEDED(hr) ? LogLevel::Info : LogLevel::Error, "headless", "Direct3D 11 device on WARP: 0x%08lX",
        static_cast<unsigned long>(hr));
    return hr;
}

// --- Processors ---------------------------------------------------------------------------------

// One mask of logical processors per physical core, in processor group 0.
std::vector<uint64_t> PhysicalCores() {
    std::vector<uint64_t> cores;
    DWORD size = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &size);
    std::vector<uint8_t> buffer(size);
    auto* info = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data());
    if (!size || !GetLogicalProcessorInformationEx(RelationProcessorCore, info, &size))
        return cores;
    for (DWORD at = 0; at < size;) {
        auto* item = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + at);
        for (WORD g = 0; g < item->Processor.GroupCount; ++g) {
            if (item->Processor.GroupMask[g].Group == 0)
                cores.push_back(item->Processor.GroupMask[g].Mask);
        }
        at += item->Size;
    }
    return cores;
}

// Before the game starts its task scheduler (InitTaskSystem runs from WinMain).
void ApplyProcessors(HMODULE self, const locate::Image& img) {
    const std::string text = IniText(self, "headless", "affinity", "");
    std::string error;
    if (!headless::ParseAffinity(text.c_str(), g_headless.affinity, error)) {
        Log(LogLevel::Error, "headless", "%s (affinity=%s); the process keeps its processors", error.c_str(),
            text.c_str());
        g_headless.affinity = 0;
    }
    g_headless.threads = IniInt(self, "headless", "threads", 0);
    if (g_headless.threads < 0 || g_headless.threads > 64) {
        Log(LogLevel::Error, "headless", "threads=%d is outside 0..64; the game sizes its thread pool itself",
            g_headless.threads);
        g_headless.threads = 0;
    }
    if (!g_headless.affinity && !g_headless.threads)
        return;
    if (g_headless.affinity) {
        DWORD_PTR process = 0, system = 0;
        GetProcessAffinityMask(GetCurrentProcess(), &process, &system);
        const uint64_t mask = g_headless.affinity & system;
        if (mask != g_headless.affinity || !SetProcessAffinityMask(GetCurrentProcess(), static_cast<DWORD_PTR>(mask))) {
            Log(LogLevel::Error, "headless", "cannot run on processors 0x%llX (this system has 0x%llX, Windows error %lu)",
                static_cast<unsigned long long>(g_headless.affinity), static_cast<unsigned long long>(system),
                GetLastError());
            g_headless.affinity = 0;
            if (!g_headless.threads)
                return;
        }
    }
    int usable = g_headless.threads;
    if (!usable)
        usable = headless::UsableThreads(g_headless.affinity, PhysicalCores());
    bool floorFour = true;
    uint8_t* at = locate::LocateNumUsableThreads(img, error, &floorFour);
    // 4.6.2's InitTaskSystem(-1) no longer raises the answer to 4; answer at least 4 there so every
    // build starts the same max(4, usable) - 1 workers.
    const int answer = floorFour ? usable : (std::max)(usable, 4);
    uint8_t code[locate::kNumUsableThreadsPatched] = {0xB8, 0, 0, 0, 0, 0xC3}; // mov eax,answer; ret
    memcpy(code + 1, &answer, sizeof(answer));
    if (!at || !WriteCode(at, code, sizeof(code))) {
        Log(LogLevel::Error, "headless", "%s; the game sizes its thread pool from the whole machine",
            at ? "cannot patch GetNumUsableThreads" : error.c_str());
    } else {
        Log(LogLevel::Info, "headless", "GetNumUsableThreads +%llX answers %d: %d worker threads", Rva(at), answer,
            headless::WorkerThreads(usable));
    }
    if (g_headless.affinity) {
        Log(LogLevel::Info, "headless", "process affinity 0x%llX (%d logical processors)",
            static_cast<unsigned long long>(g_headless.affinity), headless::CountBits(g_headless.affinity));
    }
}

void InstallHeadless(HMODULE self, const locate::Image& img) {
    ApplyProcessors(self, img);
    g_headless.enabled = IniOn(self, "headless", "enabled", false);
    if (!g_headless.enabled) {
        Log(LogLevel::Info, "headless", "off (enabled=0)");
        return;
    }
    if (!RenderFrameHubReady() || !FrameHubReady()) {
        Log(LogLevel::Error, "headless", "needs the tick hooks, which are not installed; the game draws");
        return;
    }
    std::string error;
    if (!locate::LocateHeadless(img, g_headlessAt, error)) {
        Log(LogLevel::Error, "headless", "%s; the game draws", error.c_str());
        return;
    }
    if (!RegisterJumpHook("headless", g_headlessAt.renderInternal, locate::kRenderInternalStolenBytes,
                          reinterpret_cast<void*>(&RenderInternalHook),
                          reinterpret_cast<void**>(&g_origRenderInternal), hooks::Role::Filter)) {
        Log(LogLevel::Error, "headless", "cannot hook RenderInternal; the game draws");
        return;
    }
    g_headlessFrames = true;
    g_hubs.SubscribeRenderFilter("headless", &HeadlessRenderFilter, nullptr, -100);
    g_hubs.SubscribeFrame("headless", &HeadlessFrameCb, nullptr, -100);
    g_headless.hideWindow = IniOn(self, "headless", "hide_window", true);
    if (g_headless.hideWindow &&
        !(HookImport("USER32.dll", "ShowWindow", reinterpret_cast<void*>(&ShowWindowHook),
                     reinterpret_cast<void**>(&g_origShowWindow)) &&
          HookImport("USER32.dll", "SetWindowPos", reinterpret_cast<void*>(&SetWindowPosHook),
                     reinterpret_cast<void**>(&g_origSetWindowPos)))) {
        Log(LogLevel::Warn, "headless", "cannot hook ShowWindow and SetWindowPos; the window shows");
        g_headless.hideWindow = false;
    }
    g_headless.sound = IniOn(self, "headless", "sound", false);
    if (!g_headless.sound) {
        // DllMain runs before the game's CRT and SDL start, so both read this.
        if (GetEnvironmentVariableA("SDL_AUDIODRIVER", nullptr, 0)) {
            Log(LogLevel::Info, "headless", "SDL_AUDIODRIVER is already set; sound is left to it");
        } else if (!SetEnvironmentVariableA("SDL_AUDIODRIVER", "sef_no_audio")) {
            Log(LogLevel::Warn, "headless", "cannot set SDL_AUDIODRIVER (Windows error %lu); the game plays sound",
                GetLastError());
            g_headless.sound = true;
        }
    }
    const std::string device = IniText(self, "headless", "device", "");
    g_headless.warp = _stricmp(device.c_str(), "warp") == 0;
    if (g_headless.warp && !HookImport("d3d11.dll", "D3D11CreateDevice", reinterpret_cast<void*>(&CreateDeviceHook),
                                       reinterpret_cast<void**>(&g_origCreateDevice))) {
        Log(LogLevel::Warn, "headless", "cannot hook D3D11CreateDevice; the device is created on the GPU");
        g_headless.warp = false;
    }
    g_headless.statusSeconds = (std::max)(0, (std::min)(IniInt(self, "headless", "status_seconds", 5), 3600));
    g_status.every = g_qpcFreq.QuadPart * g_headless.statusSeconds;
    const int drawSeconds = (std::max)(0, (std::min)(IniInt(self, "headless", "draw_every_seconds", 5), 3600));
    g_headless.drawEvery = g_qpcFreq.QuadPart * drawSeconds;
    g_status.start = Now();
    g_headless.console = IniOn(self, "headless", "console", true);
    if (g_headless.console)
        OpenStatusConsole();
    g_headless.runSpeed = IniInt(self, "headless", "run_speed", 0);
    if (g_headless.runSpeed < 0 || g_headless.runSpeed > 5) {
        Log(LogLevel::Error, "headless", "run_speed=%d is outside 0..5; the game stays paused", g_headless.runSpeed);
        g_headless.runSpeed = 0;
    }
    if (g_headless.runSpeed && !locate::LocateBenchControls(img, g_bench, g_status.controls, error)) {
        Log(LogLevel::Error, "headless", "%s; run_speed is off", error.c_str());
        g_headless.runSpeed = 0;
    }
    if (g_headlessAt.maxFps)
        *g_headlessAt.maxFps = 0.0f;
    Log(LogLevel::Info, "headless",
        "on: RenderInternal +%llX skipped (drawn every %d s), frames inside ticks skipped, g_vMaxFPS +%llX held at 0; "
        "window %s, device %s, sound %s",
        Rva(g_headlessAt.renderInternal), drawSeconds, Rva(g_headlessAt.maxFps), g_headless.hideWindow ? "hidden" : "shown",
        g_headless.warp ? "WARP" : "GPU", g_headless.sound ? "on" : "off");
}
