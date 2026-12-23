// stellaris-engine-fixes: a winmm.dll proxy that fixes and speeds up parts of Stellaris from inside
// the game's process. This file is the runtime: it reads stellaris-engine-fixes.ini, finds the
// game's code and installs every feature's hooks from DllMain, before the game's CRT starts.
//   outliner         fleets and megastructures sorted by name, numbers by value (outliner_runtime.inl,
//                    natsort.h)
//   heap             mimalloc in place of the CRT heap (allocator.h)
//   [speed]          simulation and load-time savings (simulation_runtime.inl, loadtime_runtime.inl),
//                    tick pacing and the console command sef_bench (bench_runtime.inl)
//   [ai_fixes]       gameplay fixes for the country AI (aifixes_runtime.inl, re/ai.md)
//   [numeric_fixes]  wide arithmetic for huge numbers (numericfixes_runtime.inl and the economy/,
//                    fleets/ and diplomacy/ parts it includes;
//                    fleets/shipregen_runtime.inl for hit-point additions past the fixed-point range)
//   [interface]      trade amounts, the planet queue shortcut, Contacts, view navigation, text selection
//                    (interface_runtime.inl, interface_navigation.inl); starbase templates, the
//                    shipyard checkbox and the ship design library (their *_runtime.inl files)
//   [script_storage] stores for Paradox script (scriptstorage_runtime.inl, pdxstore.h, mpstore.h)
//   [galaxy]         spawned systems' hyperlanes, the spawn_trace diagnostic and the console command
//                    sef_spawn (spawnsystem_runtime.inl, hyperlanechoice.h), and the fast hyperlane
//                    distance rebuild (hyperlanedistances_runtime.inl, hyperlanedistances.h)
//   [empire_quotas]  how many of a new galaxy's random empires have which ethics, authority, civics,
//                    origin or species class (empirequotas_runtime.inl, empirequotas.h)
//   [gameplay]       opt-in changes to how the game plays: empire focus off (empirefocus_runtime.inl),
//                    multiplying modifiers (modifiercurve_runtime.inl), stockpiles above their cap
//                    that decay (stockpiledecay_runtime.inl)
//   [bugfixes]       fixes for the game's own bugs, on by default: job limits kept over a load
//                    (joblimits_runtime.inl), total war annexations with allies (totalwar_runtime.inl),
//                    `%` by zero in script math (scriptmath_runtime.inl), remove_all_districts on a
//                    colony without districts (districtguard_runtime.inl)
//   [achievements]   achievements with a modified checksum (achievements_runtime.inl)
//   [fleet_automation] new toggles in the fleet automation settings: science ships' anomaly order and
//                    dangerous dig sites, military fleets' automation (fleetautomation_runtime.inl)
//   [multiplayer]    the result-changing settings in the game's checksum (mpchecksum_runtime.inl,
//                    mpchecksum.h)
// This file keeps the shared helpers (logging, game strings, hooking, settings), includes each
// feature's runtime in the order they depend on, and runs the installers.
// Everything in stellaris.exe is found by code patterns (locate.h and each feature's header); a
// feature whose patterns are not found stays off, the others still work.
#include <windows.h>
#include <psapi.h>
#include <d3d11.h>
#include <dxgi1_4.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <share.h>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#define SEF_CHECK_GAME_VERSION
#include "performance/allocator.h"
#include "core/release_version.h"
#include "ai/aibossthreat.h"
#include "ai/aihousingneed.h"
#include "ai/aiplanetautomation.h"
#include "ai/aigovernor.h"
#include "ai/aigovernor_patterns.h"
#include "ai/planorders.h"
#include "ai/aifleettrace.h"
#include "ai/aiwarguard.h"
#include "core/game.h"
#include "core/crashreport_patterns.h"
#include "core/hooks.h"
#include "core/hubs.h"
#include "galaxy/hyperlanechoice.h"
#include "galaxy/hyperlanedistances.h"
#include "galaxy/spawnsystem_patterns.h"
#include "galaxy/empirequotas.h"
#include "galaxy/empirequotas_editor.h"
#include "galaxy/empirequotas_patterns.h"
#include "gameplay/achievements_patterns.h"
#include "gameplay/empirefocus_patterns.h"
#include "gameplay/modifiercurve.h"
#include "gameplay/modifiercurve_patterns.h"
#include "gameplay/modifiercascade.h"
#include "gameplay/modifiercascade_patterns.h"
#include "gameplay/stockpiledecay.h"
#include "gameplay/stockpiledecay_patterns.h"
#include "gameplay/joblimits.h"
#include "gameplay/joblimits_patterns.h"
#include "gameplay/totalwar.h"
#include "gameplay/totalwar_patterns.h"
#include "core/devstats.h"
#include "core/ini.h"
#include "ai/ai_patterns.h"
#include "ai/incometarget.h"
#include "core/locate.h"
#include "core/logging.h"
#include "core/updatedialog_patterns.h"
#include "core/updatedialog_protocol.h"
#include "storage/mpchecksum.h"
#include "storage/mpstore.h"
#include "performance/fleetsort.h"
#include "interface/specieslist/specieslist.h"
#include "interface/specieslist/specieslist_patterns.h"
#include "performance/outliner_patterns.h"
#include "performance/pathcache.h"
#include "performance/saveformat.h"
#include "performance/save_patterns.h"
#include "performance/startup_index.h"
#include "performance/startup_patterns.h"
#include "performance/gui_caches.h"
#include "performance/gui_cache_patterns.h"
#include "performance/factionapproval.h"
#include "performance/shipmodifier.h"
#include "performance/modifiermerge.h"
#include "performance/modifiermerge_patterns.h"
#include "performance/modifierclone.h"
#include "performance/modifierclone_patterns.h"
#include "performance/designvalues.h"
#include "performance/designvalues_patterns.h"
#include "performance/rebuildcauses.h"
#include "performance/rebuildcauses_patterns.h"
#include "performance/triggerdispatch_patterns.h"
#include "performance/combatwork.h"
#include "performance/combatwork_patterns.h"
#include "performance/speed_patterns.h"
#include "performance/tick_patterns.h"
#include "performance/headless.h"
#include "performance/headless_patterns.h"
#include "performance/modifierlookup.h"
#include "storage/pdxstore.h"
#include "storage/storage_patterns.h"
#include "numeric/economy/resourceoverflow.h"
#include "numeric/fixedpointoverflow.h"
#include "numeric/fleets/fleetoverflow.h"
#include "numeric/economy/resourcearithmetic.h"
#include "numeric/economy/resourceledger.h"
#include "numeric/numericdisplay.h"
#include "numeric/diplomacy/diplomacyoverflow.h"
#include "numeric/fleets/fleetstats.h"
#include "numeric/diplomacy/countrytotals.h"
#include "numeric/economy/forecastoverflow.h"
#include "numeric/economy/incomeoverflow.h"
#include "numeric/diplomacy/diploscores.h"
#include "numeric/fleets/shipformula.h"
#include "numeric/fleets/shipstats.h"
#include "numeric/fleets/componentmath.h"
#include "numeric/fleets/shipdamage.h"
#include "numeric/fleets/designcache.h"
#include "numeric/diplomacy/diplovotes.h"
#include "numeric/economy/incomelifetime.h"
#include "numeric/diplomacy/diplodisplay.h"
#include "numeric/diplomacy/federationsums.h"
#include "numeric/scriptmath.h"
#include "numeric/districtguard.h"
#include "numeric/fleets/shipregen.h"
#include "interface/uishortcuts.h"
#include "interface/textselect.h"
#include "interface/uinavigation_runtime.h"
#include "interface/starbase/starbasetemplates_reader.h"
#include "interface/starbase/starbasetemplates_commands.h"
#include "interface/starbase/starbasetemplates_ui_patterns.h"
#include "interface/starbase/starbasetemplates_panel.h"
#include "interface/starbase/starbaseautoupgrade.h"
#include "interface/starbase/shipyardreinforce.h"
#include "interface/starbase/shipyardreinforce_patterns.h"
#include "interface/ship_design/shipdesignlibrary.h"
#include "interface/ship_design/shipdesignlibrary_patterns.h"
#include "interface/outlinerwars/outlinerwars.h"
#include "interface/outlinerwars/outlinerwars_patterns.h"
#include "interface/espionage/espionagerepeat.h"
#include "interface/espionage/espionagerepeat_patterns.h"
#include "automation/fleetautomation.h"
#include "automation/fleetautomation_patterns.h"

#pragma comment(lib, "user32.lib")

// Exports of the system DLL we stand in for, forwarded to the real one.
#if defined(SEF_PROXY_WINMM)
#include "core/exports_winmm.h"
#else
#include "core/exports_version.h"
#endif

namespace {

// ---------------------------------------------------------------------------
// Logging

FILE* g_log = nullptr;
CRITICAL_SECTION g_logLock;

void Log(LogLevel level, const char* component, const char* fmt, ...) {
    if (!g_log)
        return;
    DWORD lastError = GetLastError();
    EnterCriticalSection(&g_logLock);
    SYSTEMTIME t;
    GetSystemTime(&t);
    va_list args;
    va_start(args, fmt);
    WriteLogRecord(g_log, t, level, component, fmt, args);
    va_end(args);
    fflush(g_log);
    LeaveCriticalSection(&g_logLock);
    SetLastError(lastError);
}

void OpenLog(HMODULE self, bool keepOld, int oldLimit) {
    InitializeCriticalSection(&g_logLock);
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return;
    wchar_t* slash = wcsrchr(path, L'\\');
    if (!slash)
        return;
    constexpr wchar_t filename[] = L"stellaris-engine-fixes.log";
    size_t remaining = MAX_PATH - (slash + 1 - path);
    if (remaining < _countof(filename))
        return;
    wcscpy_s(slash + 1, remaining, filename);
    DWORD keepError = 0;
    if (keepOld) {
        const std::wstring folder = std::wstring(path, slash + 1) + L"sefdata\\logs";
        keepError = KeepOldLog(path, folder);
        PruneOldLogs(folder, oldLimit);
    }
    g_log = _wfsopen(path, L"w", _SH_DENYWR); // others may read it while the game runs
    if (keepError)
        Log(LogLevel::Warn, "logging", "cannot move the previous log to sefdata\\logs (error %lu)", keepError);
}

// ---------------------------------------------------------------------------
// Timing

LARGE_INTEGER g_qpcFreq;

LONGLONG Now() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

// The outliner hooks and the summary thread both check the 30-second stats interval.
void MaybeLogSummary();

// ---------------------------------------------------------------------------
// Game access

uintptr_t g_base = 0;

// An address in stellaris.exe as an offset from its base, for the log.
unsigned long long Rva(const void* p) {
    return static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(p) - g_base);
}
locate::StringLocations g_str;

using game::ResolveRef;

// A value of type T at `p + offset`, read without alignment or aliasing assumptions.
template <typename T> T At(const uint8_t* p, size_t offset) {
    T v;
    memcpy(&v, p + offset, sizeof(T));
    return v;
}

// Frees a game string's heap buffer, if it owns one, and leaves it empty.
void FreeGameString(game::String& s) {
    if (s.ownsHeap() && g_str.gameFree)
        reinterpret_cast<game::FreeFn>(g_str.gameFree)(s.ptr);
    memset(&s, 0, sizeof(s));
    s.cap = 0xF;
}

// Copies a game string into `out` and frees it. Returns the length copied.
int TakeString(game::String& s, char* out, size_t outSize) {
    size_t n = s.size < outSize - 1 ? s.size : outSize - 1;
    memcpy(out, s.data(), n);
    out[n] = '\0';
    FreeGameString(s);
    return static_cast<int>(n);
}

// Copies a CString's text into `out` (NUL-terminated, cut to fit); returns its full length.
int32_t CopyGameString(const game::String* text, char* out, int32_t size) {
    size_t length = text->size;
    if (length > 0x7FFFFFFF)
        length = 0;
    if (size > 0) {
        size_t n = length < static_cast<size_t>(size - 1) ? length : static_cast<size_t>(size - 1);
        memcpy(out, text->data(), n);
        out[n] = '\0';
    }
    return static_cast<int32_t>(length);
}

// The game's path, cut to fit; false on a fault. No C++ objects here, for __try.
bool CopySavePath(const game::String* path, char* out, int32_t size) {
    out[0] = '\0';
    __try {
        if (path)
            CopyGameString(path, out, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = '\0';
        return false;
    }
}

// Game dates count hours in 360-day years of 30-day months, from an epoch 43,800,000 hours
// (1,825,000 days) before 0.01.01. Found by comparing ships' dates with their construction_date
// in a save.
std::string FormatDate(int32_t d) {
    if (d == INT_MAX)
        return "no ships";
    constexpr int32_t kEpochHours = 43800000;
    int days = (d - kEpochHours) / 24;
    char buf[32];
    sprintf_s(buf, "%04d.%02d.%02d", days / 360, days % 360 / 30 + 1, days % 30 + 1);
    return buf;
}

// ---------------------------------------------------------------------------
// Hooking

#ifdef SEF_DEV_STATS
// Dev build only: with SEF_AUDIT_WRITES=<file> set, every range of stellaris.exe the mod overwrites
// is appended to the file as "<rva hex> <length>", for ghidra_scripts/BranchesInto.java: no branch
// may land inside a range after its first byte (re/numeric_overflow.md, second live crash).
void AuditWrite(const void* at, size_t n) {
    static HANDLE file = [] {
        char path[MAX_PATH];
        DWORD len = GetEnvironmentVariableA("SEF_AUDIT_WRITES", path, MAX_PATH);
        if (len == 0 || len >= MAX_PATH)
            return INVALID_HANDLE_VALUE;
        return CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    }();
    if (file == INVALID_HANDLE_VALUE)
        return;
    char line[64];
    int len = sprintf_s(line, "%llX %zu\r\n", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(at) - g_base),
                        n);
    DWORD written;
    WriteFile(file, line, static_cast<DWORD>(len), &written, nullptr);
}
#else
inline void AuditWrite(const void*, size_t) {}
#endif

// Tracked blocks for generated stubs and trampolines. Allocated PAGE_READWRITE while Install()
// populates them, then locked to PAGE_EXECUTE_READ by FinalizeExecutableMemory() (W^X).
struct ExecBlock {
    uint8_t* base = nullptr;
    size_t size = 0;
    size_t used = 0;
    bool finalized = false;
};
std::vector<ExecBlock> g_execBlocks;

// Writable memory that FinalizeExecutableMemory() will lock to PAGE_EXECUTE_READ. Reserved 64 KB
// at a time; packs trampolines and far stubs into shared blocks.
uint8_t* AllocFar(size_t size) {
    constexpr size_t kBlock = 0x10000;
    size = (size + 15) & ~size_t(15);
    for (auto it = g_execBlocks.rbegin(); it != g_execBlocks.rend(); ++it) {
        if (!it->finalized && it->used + size <= it->size) {
            uint8_t* p = it->base + it->used;
            it->used += size;
            return p;
        }
    }
    const size_t allocSize = (std::max)(kBlock, (size + 0xFFF) & ~size_t(0xFFF));
    auto* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, allocSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!base)
        return nullptr;
    g_execBlocks.push_back({base, allocSize, size, false});
    return base;
}

// Memory within 2 GB of `nearTo`, for code and read-only constants that the game's rel32 operands
// reach. Allocated PAGE_READWRITE and locked to PAGE_EXECUTE_READ by FinalizeExecutableMemory().
uint8_t* AllocNear(const uint8_t* nearTo, size_t size) {
    constexpr size_t kBlock = 0x10000;
    constexpr uintptr_t kRange = 0x70000000; // well inside rel32's reach from anywhere in the image
    size = (size + 15) & ~size_t(15);
    const uintptr_t want = reinterpret_cast<uintptr_t>(nearTo);
    for (auto it = g_execBlocks.rbegin(); it != g_execBlocks.rend(); ++it) {
        if (it->finalized || it->used + size > it->size)
            continue;
        const uintptr_t candidate = reinterpret_cast<uintptr_t>(it->base + it->used);
        const uintptr_t dist = candidate >= want ? candidate - want : want - candidate;
        if (dist <= kRange) {
            uint8_t* p = it->base + it->used;
            it->used += size;
            return p;
        }
    }
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const uintptr_t gran = si.dwAllocationGranularity;
    const uintptr_t center = want & ~(gran - 1);
    const size_t allocSize = (std::max)(kBlock, (size + 0xFFF) & ~size_t(0xFFF));
    for (uintptr_t delta = gran; delta < kRange; delta += gran) {
        for (int side = 0; side < 2; ++side) {
            uintptr_t at = side ? center + delta : center - delta;
            if (side == 0 && center < delta)
                continue;
            MEMORY_BASIC_INFORMATION mbi;
            if (!VirtualQuery(reinterpret_cast<void*>(at), &mbi, sizeof(mbi)) || mbi.State != MEM_FREE)
                continue;
            void* p = VirtualAlloc(reinterpret_cast<void*>(at), allocSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (!p)
                continue;
            auto* base = static_cast<uint8_t*>(p);
            g_execBlocks.push_back({base, allocSize, size, false});
            return base;
        }
    }
    return nullptr;
}

// Locks every generated stub/trampoline block from PAGE_READWRITE to PAGE_EXECUTE_READ.
bool FinalizeExecutableMemory() {
    bool allOk = true;
    for (ExecBlock& block : g_execBlocks) {
        if (block.finalized)
            continue;
        FlushInstructionCache(GetCurrentProcess(), block.base, block.used);
        DWORD old = 0;
        if (VirtualProtect(block.base, block.size, PAGE_EXECUTE_READ, &old)) {
            block.finalized = true;
        } else {
            allOk = false;
            Log(LogLevel::Error, "startup", "could not lock stub block %p to RX (Windows error %lu)",
                reinterpret_cast<void*>(block.base), GetLastError());
        }
    }
    return allOk;
}

// rel32 from the end of an instruction at `next` to `target`, if it fits.
bool Rel32(const uint8_t* next, const void* target, int32_t* out) {
    ptrdiff_t d = static_cast<const uint8_t*>(target) - next;
    if (d < INT32_MIN || d > INT32_MAX)
        return false;
    *out = static_cast<int32_t>(d);
    return true;
}

// Overwrites game code directly (used by the hook backend and WriteCode).
bool WriteCodeRaw(uint8_t* at, const void* bytes, size_t n) {
    DWORD old;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old))
        return false;
    locate::RecordPatch(at, bytes, n);
    memcpy(at, bytes, n);
    AuditWrite(at, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
    return true;
}

// Machine code, written into a nearTo or far stub.
struct Code {
    uint8_t bytes[128];
    size_t n = 0;
    Code& Put(std::initializer_list<uint8_t> b) {
        for (uint8_t x : b)
            bytes[n++] = x;
        return *this;
    }
    Code& Put32(uint32_t v) {
        memcpy(bytes + n, &v, 4);
        n += 4;
        return *this;
    }
    Code& Put64(uint64_t v) {
        memcpy(bytes + n, &v, 8);
        n += 8;
        return *this;
    }
    Code& JumpTo(const void* to) { // jmp qword [rip+0]; dq to
        Put({0xFF, 0x25, 0, 0, 0, 0});
        return Put64(reinterpret_cast<uint64_t>(to));
    }
};

uint8_t* PlaceStub(const Code& code, const uint8_t* nearTo) {
    uint8_t* stub = nearTo ? AllocNear(nearTo, code.n) : AllocFar(code.n);
    if (stub) {
        memcpy(stub, code.bytes, code.n);
        FlushInstructionCache(GetCurrentProcess(), stub, code.n);
    }
    return stub;
}

#include "core/hooks_runtime.inl"

// ---------------------------------------------------------------------------
// Settings

// stellaris-engine-fixes.ini next to this DLL, or empty.
std::wstring IniPathW(HMODULE self) {
    std::wstring path(32768, L'\0');
    DWORD n = GetModuleFileNameW(self, path.data(), static_cast<DWORD>(path.size()));
    if (!n || n >= path.size())
        return std::wstring();
    path.resize(n);
    size_t slash = path.rfind(L'\\');
    if (slash == std::wstring::npos)
        return std::wstring();
    path.resize(slash + 1);
    path += L"stellaris-engine-fixes.ini";
    return path;
}

std::string IniPath(HMODULE self) {
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
    char* slash = n && n < MAX_PATH ? strrchr(path, '\\') : nullptr;
    if (!slash)
        return std::string();
    strcpy_s(slash + 1, MAX_PATH - (slash + 1 - path), "stellaris-engine-fixes.ini");
    return path;
}

ini::File g_ini;

// Reads stellaris-engine-fixes.ini into memory once (or refreshes it in multi-pass tests).
void ReloadIni(HMODULE self) {
    const std::wstring path = IniPathW(self);
    g_ini.LoadFromFile(path.c_str());
}

const ini::File& IniFile(HMODULE self) {
    if (!g_ini.Loaded())
        ReloadIni(self);
    return g_ini;
}

// A setting's text from stellaris-engine-fixes.ini; `fallback` when the file or the key is missing.
std::string IniText(HMODULE self, const char* section, const char* key, const char* fallback) {
    return IniFile(self).GetString(section, key, fallback);
}

// A setting's number from stellaris-engine-fixes.ini; `fallback` when the file or the key is missing.
int IniInt(HMODULE self, const char* section, const char* key, int fallback) {
    return IniFile(self).GetInt(section, key, fallback);
}

// Whether a setting is on (not 0).
bool IniOn(HMODULE self, const char* section, const char* key, bool fallback) {
    return IniInt(self, section, key, fallback ? 1 : 0) != 0;
}

// The same for a feature's own switch: when it is off, the log says so under `component`.
bool IniOnLogged(HMODULE self, const char* section, const char* key, bool fallback, const char* component) {
    if (IniOn(self, section, key, fallback))
        return true;
    Log(LogLevel::Info, component, "off (%s=0)", key);
    return false;
}

// Whether a fix of [bugfixes] is on: by default, unless there is no ini at all. `oldSection` is where
// the key was before; its value there counts while [bugfixes] has none.
bool BugFix(HMODULE self, const char* key, const char* component, const char* oldSection = nullptr) {
    bool fallback = IniFile(self).Exists();
    if (fallback && oldSection)
        fallback = IniOn(self, oldSection, key, true);
    return IniOnLogged(self, "bugfixes", key, fallback, component);
}

// The outliner: fleets and megastructures sorted by name.
#include "performance/outliner_runtime.inl"

// [speed]: savings inside the simulation, then while the game loads.
#include "performance/simulation_runtime.inl"
#include "performance/numericspeed_runtime.inl"
#include "performance/sidebar_runtime.inl"
#include "performance/loadtime_runtime.inl"

// Tick pacing and the console command sef_bench.
#include "performance/bench_runtime.inl"
#include "performance/fleethistory_runtime.inl"
#include "performance/combatwork_runtime.inl"
#include "performance/headless_runtime.inl"
#include "performance/frameprobe_runtime.inl" // [diagnostics] frame_probe, after the bench hooks it reads
#include "performance/save_runtime.inl"
#include "performance/startup_runtime.inl"

// The numeric fixes ([numeric_fixes] in stellaris-engine-fixes.ini; re/numeric_overflow.md).
#include "numeric/numericfixes_runtime.inl"
#include "performance/gui_caches_runtime.inl"
#include "numeric/scriptmath_runtime.inl"
#include "numeric/districtguard_runtime.inl"
#include "numeric/fleets/shipregen_runtime.inl"

// The AI fixes ([ai_fixes]; re/ai.md), the AI fleet trace and the income target shortcut.
#include "ai/aifixes_runtime.inl"

// Script storage: the "@sef:" commands, the stores and their multiplayer copies.
#include "storage/scriptstorage_runtime.inl"

// spawn_system: the new system's hyperlane, spawn_trace and sef_spawn (re/spawn_system.md).
#include "galaxy/spawnsystem_runtime.inl"
// fast_hyperlane_distances: the distance rebuild without its A* while the galaxy only grows.
#include "galaxy/hyperlanedistances_runtime.inl"
// [empire_quotas]: rules for a new galaxy's random empires (re/empire_quotas.md).
#include "galaxy/empirequotas_runtime.inl"
#include "galaxy/empirequotas_mp.inl"
// [gameplay] disable_empire_focus: focus cards are never achieved.
#include "gameplay/empirefocus_runtime.inl"
// [gameplay] multiplicative_modifiers: listed modifier keys multiply their sources.
#include "gameplay/modifiercurve_runtime.inl"
#include "performance/modifiermerge_runtime.inl"
#include "performance/modifierclone_runtime.inl"
#include "performance/designvalues_runtime.inl"
#include "performance/triggerdispatch_runtime.inl"
// [gameplay] modifier_cascade_gate: skip country/relay modifier cascades when unchanged.
#include "gameplay/modifiercascade_runtime.inl"
// [diagnostics] modifier_rebuild_causes: what starts the modifier graph's rebuilds.
#include "performance/rebuildcauses_runtime.inl"
// [gameplay] stockpile_decay: stockpiles above their cap, decaying by the month's end.
#include "gameplay/stockpiledecay_runtime.inl"
// [bugfixes] keep_job_limits_on_load: work switched off stays off when a save is loaded.
#include "gameplay/joblimits_runtime.inl"
// [bugfixes] total_war_shared_occupation: planets allies occupied together are taken in a total war.
#include "gameplay/totalwar_runtime.inl"
// [achievements] allow_modded: achievements with a modified checksum.
#include "gameplay/achievements_runtime.inl"

// The interface additions ([interface]): trade amounts, the planet queue shortcut, Contacts,
// and view navigation / the GUI reload hub.
#include "interface/interface_runtime.inl"
#include "interface/interface_navigation.inl"

// Ctrl+A and mouse selection in the game's edit boxes.
#include "interface/textselect_runtime.inl"

// Shared native GUI button and text-dialog helpers for the starbase and ship designer features.
#include "interface/guihelpers_runtime.inl"
#include "interface/fleetsort_runtime.inl"
// The species view: search, kept scroll position, fewer refreshes (re/species_list.md).
#include "interface/specieslist/specieslist_runtime.inl"

// Starbase templates, auto-upgrade and the shipyard checkbox (re/starbase_templates.md), then
// the ship design library (re/ship_design_library.md).
#include "interface/starbase/starbasetemplates_runtime.inl"
#include "interface/ship_design/shipdesignlibrary_runtime.inl"

// The outliner's Wars group (re/outliner_wars.md).
#include "interface/outlinerwars/outlinerwars_runtime.inl"

// Repeating espionage operations ([interface] espionage_repeat).
#include "interface/espionage/espionagerepeat_runtime.inl"

// New toggles in the fleet automation settings (re/fleet_automation.md).
#include "automation/fleetautomation_runtime.inl"
// The galaxy setup screen's "Empire Quotas" tab.
#include "galaxy/empirequotas_tab.inl"

#include "interface/starbase/starbasetemplates_install.inl"

// ===========================================================================
// Statistics and start-up

std::atomic<ULONGLONG> g_lastSummary{0};

// The 30-second statistics. Only a dev build (build.bat dev, SEF_DEV_STATS) logs them.
void MaybeLogSummary() {
#ifdef SEF_DEV_STATS
    ULONGLONG now = GetTickCount64();
    ULONGLONG last = g_lastSummary.load(std::memory_order_relaxed);
    if (now - last < 30000 || !g_lastSummary.compare_exchange_strong(last, now))
        return;
    LogOutlinerStats();
    if (auto heap = alloc::Stats(); !heap.empty())
        Log(LogLevel::Stats, "allocator", "%s", heap.c_str());
    LogIntelStats();
    LogCombatStats();
    LogAffordStats();
    LogAiDistanceStats();
    LogShipModifierStats();
    LogModifierMergeStats();
    LogModifierCloneStats();
    LogDesignValuesStats();
    LogTriggerDispatchStats();
    combatwork_runtime::Summary();
    numericspeed::Summary();
    LogFactionApprovalStats();
    LogArmyNameStats();
    LogIncomeStats();
    LogLexerStats();
    LogLogNewlinesStats();
    LogDeferredStats();
    LogModifierLookupStats();
    LogFileLookupStats();
    LogSaveFormatStats();
    LogSaveWriterStats();
    LogStartupLookupStats();
    LogScriptReaderStats();
    LogGuiCacheStats();
    LogSpeciesListStats();
    LogModifierCascadeStats();
    LogStockpileDecayStats();
    LogStoreStats();
    LogStockpileStats();
    LogIncomeProductionStats();
    LogAiFixStats();
    LogStarbasePerf();
#endif
}

// ---------------------------------------------------------------------------
// Threads the mod starts
//
// Never from DllMain. Every new thread runs the exe's TLS callback, which enters a lock of the
// game's CRT; a thread started from DllMain can run before the main thread has set that lock up,
// and the game crashed in RtlEnterCriticalSection (4.6.1, the summary and update threads). So
// they start when the game first registers a window class or creates a window: WinMain, well
// after the CRT. If none of those imports can be hooked, they start at once, as before.

struct DeferredThread {
    LPTHREAD_START_ROUTINE fn;
    void* arg;
    const char* what;
};
std::vector<DeferredThread> g_deferredThreads;
std::atomic<bool> g_gameRunning{false};
SRWLOCK g_threadStartLock = SRWLOCK_INIT;

void StartThreadNow(const DeferredThread& t) {
    HANDLE thread = CreateThread(nullptr, 0, t.fn, t.arg, 0, nullptr);
    if (thread)
        CloseHandle(thread);
    else
        Log(LogLevel::Warn, "startup", "could not start the %s thread (Windows error %lu)", t.what, GetLastError());
}

void StartThreadWhenGameRuns(LPTHREAD_START_ROUTINE fn, void* arg, const char* what) {
    AcquireSRWLockExclusive(&g_threadStartLock);
    const bool now = g_gameRunning.load();
    if (!now)
        g_deferredThreads.push_back({fn, arg, what});
    ReleaseSRWLockExclusive(&g_threadStartLock);
    if (now)
        StartThreadNow({fn, arg, what});
}

void OnGameRunning() {
    if (g_gameRunning.load(std::memory_order_acquire))
        return;
    AcquireSRWLockExclusive(&g_threadStartLock);
    std::vector<DeferredThread> pending;
    if (!g_gameRunning.exchange(true))
        pending.swap(g_deferredThreads);
    ReleaseSRWLockExclusive(&g_threadStartLock);
    for (const auto& t : pending)
        StartThreadNow(t);
}

decltype(&RegisterClassExW) g_origRegisterClassExW = nullptr;
decltype(&RegisterClassExA) g_origRegisterClassExA = nullptr;
decltype(&RegisterClassW) g_origRegisterClassW = nullptr;
decltype(&CreateWindowExW) g_origCreateWindowExW = nullptr;
decltype(&CreateWindowExA) g_origCreateWindowExA = nullptr;

ATOM WINAPI RegisterClassExWHook(const WNDCLASSEXW* c) {
    OnGameRunning();
    return g_origRegisterClassExW(c);
}
ATOM WINAPI RegisterClassExAHook(const WNDCLASSEXA* c) {
    OnGameRunning();
    return g_origRegisterClassExA(c);
}
ATOM WINAPI RegisterClassWHook(const WNDCLASSW* c) {
    OnGameRunning();
    return g_origRegisterClassW(c);
}
HWND WINAPI CreateWindowExWHook(DWORD ex, LPCWSTR cls, LPCWSTR name, DWORD style, int x, int y, int w, int h,
                                HWND parent, HMENU menu, HINSTANCE inst, LPVOID param) {
    OnGameRunning();
    return g_origCreateWindowExW(ex, cls, name, style, x, y, w, h, parent, menu, inst, param);
}
HWND WINAPI CreateWindowExAHook(DWORD ex, LPCSTR cls, LPCSTR name, DWORD style, int x, int y, int w, int h,
                                HWND parent, HMENU menu, HINSTANCE inst, LPVOID param) {
    OnGameRunning();
    return g_origCreateWindowExA(ex, cls, name, style, x, y, w, h, parent, menu, inst, param);
}

// From DllMain, whatever the build: the unsupported-build notice uses it too.
void InstallGameRunningSignal() {
    int hooked = 0;
    hooked += HookImport("user32.dll", "RegisterClassExW", reinterpret_cast<void*>(&RegisterClassExWHook),
                         reinterpret_cast<void**>(&g_origRegisterClassExW));
    hooked += HookImport("user32.dll", "RegisterClassExA", reinterpret_cast<void*>(&RegisterClassExAHook),
                         reinterpret_cast<void**>(&g_origRegisterClassExA));
    hooked += HookImport("user32.dll", "RegisterClassW", reinterpret_cast<void*>(&RegisterClassWHook),
                         reinterpret_cast<void**>(&g_origRegisterClassW));
    hooked += HookImport("user32.dll", "CreateWindowExW", reinterpret_cast<void*>(&CreateWindowExWHook),
                         reinterpret_cast<void**>(&g_origCreateWindowExW));
    hooked += HookImport("user32.dll", "CreateWindowExA", reinterpret_cast<void*>(&CreateWindowExAHook),
                         reinterpret_cast<void**>(&g_origCreateWindowExA));
    if (!hooked) {
        Log(LogLevel::Warn, "startup", "no window imports to wait for; the mod's threads start at once");
        g_gameRunning = true;
    }
}

#include "core/updatedialog_runtime.inl"
#include "core/update_startup.inl"
#include "core/crashreport_runtime.inl"

// The hooks that log summaries run only in a game; this covers the load and the main menu.
DWORD WINAPI SummaryThread(void*) {
    for (;;) {
        Sleep(30000);
        LogScriptMathStats(); // a warning, in every build
        LogDistrictGuardStats(); // the same
        LogShipRegenStats();
        MaybeLogSummary();
    }
}

// The multiplayer checksum: result-changing settings in the game's checksum.
#include "storage/mpchecksum_runtime.inl"

void Install(HMODULE self) {
    QueryPerformanceFrequency(&g_qpcFreq);
    const auto& result = gameversion::g_hostBuild;
    Log(LogLevel::Info, "startup", "stellaris-engine-fixes %s, %s SHA-256 %s, image base=%p",
        SEF_RELEASE_VERSION, result.build->label, result.hash, reinterpret_cast<void*>(g_base));
    LONGLONG t0 = Now();
    locate::Image img = locate::Describe(reinterpret_cast<uint8_t*>(g_base));
    std::string error;
    if (!locate::LocateStrings(img, g_str, error)) {
        alloc::ClearEnvironment();
        Log(LogLevel::Error, "startup",
            "failed to locate game strings: %s; no patches installed", error.c_str());
        return;
    }
    alloc::Install(img, &Log); // before the game's CRT allocates anything
    EnsureHooksInitialized();
    g_hooks.BeginBatch();
    // Phase 1: locate targets against the untouched binary, stage hooks and subscribe to hubs.
    // Outliner sorting.
    InstallFleets(img);
    InstallMegastructures(img);
    // Tick pacing and sef_bench, then what uses the tick and date fields they find.
    InstallBench(self, img);
    InstallHeadless(self, img); // after InstallBench: its RenderFrame and CheckTick hooks
    InstallSidebarLayout(self, img);
    InstallFrameProbe(self, img);
    numericspeed::Install(self); // the hull cache shares the AI update hook
    InstallAiFixes(self, img); // after InstallBench: the AI schedule reads the date it finds
    InstallAiFleetTrace(self, img);
    InstallScriptStorage(self, img);
    InstallSpawnSystem(self, img); // after InstallBench: the console, tick and date hooks
    InstallFastDistances(self, img);
    InstallEmpireQuotas(self, img);
    InstallEmpireFocus(self, img);
    InstallModifierCurve(self, img);
    InstallModifierCascade(self, img);
    InstallRebuildCauses(self, img); // after InstallModifierCascade (both hook InvalidateChildren)
    InstallStockpileDecay(self, img); // after InstallBench: the new-day hook
    InstallJobLimits(self, img); // after InstallBench: the frame and tick hooks
    InstallTotalWar(self, img); // after InstallBench: the new-day hook
    InstallAchievements(self, img);
    // [speed] inside the simulation.
    InstallIntel(self, img);
    InstallCombat(self, img);
    InstallMegaAfford(self, img);
    InstallAiDistance(self, img);
    InstallShipModifiers(self, img);
    InstallModifierMerge(self, img);
    InstallModifierClone(self, img);
    InstallDesignValues(self, img);
    InstallTriggerDispatch(self, img);
    combatwork_runtime::Install(self, img);
    InstallFactionApproval(self, img);
    InstallArmyNames(self, img);
    // [numeric_fixes], with the AI's income target shortcut among them.
    InstallIncomeProduction(self, img);
    InstallIncomeArithmetic(self, img);
    InstallIncomeTarget(self, img);
    InstallResourceLedger(self, img);
    InstallResourceRounding(self, img);
    InstallDiplomacyArithmetic(self, img);
    InstallDiplomaticDisplay(self, img);
    InstallFixedPointConversion(self, img);
    InstallFleetStats(self, img);
    InstallFleetPowerArithmetic(self, img);
    InstallResourceMultiplication(self, img);
    InstallNumericDisplay(self, img);
    InstallCountryTotals(self, img);
    InstallDiplomaticVotes(self, img);
    InstallFederationSums(self, img);
    InstallDiplomaticScores(self, img);
    InstallShipFormula(self, img);
    InstallDesignCache(self, img);
    InstallShipDamage(self, img);
    InstallShipStats(self, img);
    InstallComponentDamage(self, img);
    InstallForecastArithmetic(self, img);
    InstallScriptMath(self, img);
    InstallDistrictGuard(self, img);
    InstallShipRegen(self, img);
    // [speed] while the game loads.
    InstallLexer(self, img);
    InstallLogNewlines(self, img);
    InstallModifierDocs(self, img);
    InstallDeferredRefs(self, img);
    InstallModifierLookup(self, img);
    InstallFileLookups(self);
    InstallSaveFormat(self, img);
    InstallSaveWriter(self, img);
    InstallStartupLookups(self, img);
    InstallScriptReader(self, img);
    InstallGuiCaches(self, img);
    // [multiplayer]: reads the settings above from the ini, not their results.
    InstallFleetAutomation(self, img); // after InstallAiFixes (the wars' code it may rewrite)
    InstallMpChecksum(self, img);      // after InstallFleetAutomation: what it installed
    // [interface].
    InstallContactsScroll(self, img);
    InstallViewNavigation(self, img);
    InstallFleetSorting(self, img);
    InstallSpeciesList(self, img);
    InstallTradeAmount(self, img);
    InstallTextSelection(self, img);
    InstallStarbaseTemplates(self, img);
    InstallShipDesignLibrary(self, img);
    InstallEmpireQuotasTab(self, img); // after InstallEmpireQuotas
    InstallOutlinerWars(self, img);
    InstallEspionageRepeat(self, img);
    InstallUiCommandShortcuts(self, img);
    InstallUpdateDialog(self, img);
    crashreport_runtime::Install(self, img);
    // Phase 2: freeze hub subscriber lists, validate/commit all staged hook chains, lock stubs RX.
    g_hubs.Freeze();
    if (!g_hooks.CommitBatch())
        Log(LogLevel::Error, "hooks", "one or more staged hook chains failed to commit");
    else
        Log(LogLevel::Info, "hooks", "committed %zu hook target(s), %zu layer(s)", g_hooks.TargetCount(),
            g_hooks.LayerCount());
    FinalizeExecutableMemory();
    Log(LogLevel::Stats, "startup", "setup_ms=%.0f", 1e3 * (Now() - t0) / g_qpcFreq.QuadPart);
    g_lastSummary = GetTickCount64();
#ifdef SEF_DEV_STATS
    Log(LogLevel::Info, "startup", "dev build: statistics are collected and logged every 30 s");
    const bool summaries = true;
#else
    const bool summaries = g_scriptMathInstalled || g_districtGuardInstalled; // their warnings are logged in every build
#endif
    if (summaries)
        StartThreadWhenGameRuns(&SummaryThread, nullptr, "periodic stats");
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        if (!alloc::g_settings.hostMatches)
            return TRUE; // other programs in the game folder: plain proxy
        ReloadIni(module);
        OpenLog(module, IniInt(module, "logging", "keep_logs", 1) != 0, IniInt(module, "logging", "old_logs_limit", 10));
        InstallGameRunningSignal(); // before anything asks for a thread
        const auto& result = gameversion::g_hostBuild;
        if (result.build) {
            Install(module);
        } else if (result.error) {
            Log(LogLevel::Error, "startup", "cannot hash stellaris.exe (Windows error %lu); no patches installed",
                result.error);
        } else {
            Log(LogLevel::Error, "startup", "unsupported stellaris.exe SHA-256 %s; no patches installed", result.hash);
        }
        // With SEF_AUDIT_EXIT set, end the process once every hook is in: AuditWrite (dev) and the
        // start-up test in tools/validate_builds.py, which reads the log.
        if (GetEnvironmentVariableA("SEF_AUDIT_EXIT", nullptr, 0))
            TerminateProcess(GetCurrentProcess(), 0); // the log is flushed after every line
        StartNoticeAndUpdate(module);
    } else if (reason == DLL_PROCESS_DETACH) {
        StoreExit();
    }
    return TRUE;
}
