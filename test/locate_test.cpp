// Runs the patterns (core/locate.h and each feature's *_patterns.h) against stellaris.exe mapped as an image (no code runs) and checks the results
// against what Ghidra found for the build analysed in re/fleet_outliner_sort.md.
// Usage: locate_test.exe <path to stellaris.exe> [--expect-known]
//   --expect-known  also compare with the addresses of SHA-256 400DF27C...7A83
#include <windows.h>

#include <cstdio>
#include <cstring>

#include "../src/ai/aibossthreat.h"
#include "../src/ai/aihousingneed.h"
#include "../src/ai/aiplanetautomation.h"
#include "../src/ai/aigovernor.h"
#include "../src/ai/aigovernor_patterns.h"
#include "../src/ai/planorders.h"
#include "../src/ai/aifleettrace.h"
#include "../src/ai/aiwarguard.h"
#include "../src/ai/ai_patterns.h"
#include "../src/core/locate.h"
#include "../src/core/crashreport_patterns.h"
#include "../src/core/updatedialog_patterns.h"
#include "../src/gameplay/achievements_patterns.h"
#include "../src/gameplay/empirefocus_patterns.h"
#include "../src/gameplay/modifiercurve_patterns.h"
#include "../src/gameplay/stockpiledecay_patterns.h"
#include "../src/gameplay/joblimits_patterns.h"
#include "../src/interface/specieslist/specieslist_patterns.h"
#include "../src/gameplay/totalwar_patterns.h"
#include "../src/galaxy/empirequotas_patterns.h"
#include "../src/gameplay/modifiercascade_patterns.h"
#include "../src/numeric/scriptmath.h"
#include "../src/numeric/districtguard.h"
#include "../src/interface/uinavigation_runtime.h"
#include "../src/performance/heap_patterns.h"
#include "../src/performance/outliner_patterns.h"
#include "../src/performance/save_patterns.h"
#include "../src/performance/startup_patterns.h"
#include "../src/performance/gui_cache_patterns.h"
#include "../src/performance/speed_patterns.h"
#include "../src/performance/modifiermerge_patterns.h"
#include "../src/performance/modifierclone_patterns.h"
#include "../src/performance/designvalues_patterns.h"
#include "../src/performance/rebuildcauses_patterns.h"
#include "../src/performance/triggerdispatch_patterns.h"
#include "../src/performance/combatwork_patterns.h"
#include "../src/performance/modifierlookup.h"
#include "../src/performance/tick_patterns.h"
#include "../src/performance/headless_patterns.h"
#include "../src/storage/storage_patterns.h"

static bool TestNavigationPlacement() {
    using namespace uinavigation;
    alignas(8) uint8_t parent[0x690]{};
    alignas(8) uint8_t close[0x2b0]{}, focus[0x2b0]{}, modAction[0x2b0]{}, flag[0x2b0]{};
    uint8_t* buttons[] = {close, focus, modAction, flag};
    game::String names[] = {Text("close"), Text("focus"), Text("giga_mega_highlight_on"), Text("flag")};
    Field<uint8_t**>(parent, 0x668) = buttons;
    Field<int>(parent, 0x674) = 4;
    Field<game::String*>(parent, 0x680) = names;
    Field<int>(parent, 0x68c) = 4;
    Field<Point>(close, 0x1a8) = {-45, 7};
    Field<Point>(focus, 0x1a8) = {-80, 7};
    Field<Point>(modAction, 0x1a8) = {-185, 7};
    Field<Point>(flag, 0x1a8) = {-198, 7};
    Field<int32_t>(close, 0x2a0) = 1;
    Field<int32_t>(focus, 0x2a0) = 1;
    Field<int32_t>(modAction, 0x2a0) = 1;
    Field<Point>(close, 0x2a4) = {660, 60};

    ArrowPlacement placement{};
    return LocateArrowPlacement(parent, placement) && placement.previous.x == -257 && placement.next.x == -221 &&
           placement.next.y == 7 && placement.orientation == 1 && placement.windowSize.x == 660;
}

static bool TestContactsReturn() {
    using namespace uinavigation;
    struct ViewState {
        uintptr_t* methods;
        bool shown;
        bool fromContacts;
    };
    uintptr_t diplomacyMethods[15]{}, contactsMethods[15]{};
    diplomacyMethods[0x38 / 8] = reinterpret_cast<uintptr_t>(+[](uint8_t* object) {
        auto& state = *reinterpret_cast<ViewState*>(object);
        state.shown = false;
        state.fromContacts = false;
    });
    contactsMethods[0x70 / 8] =
        reinterpret_cast<uintptr_t>(+[](uint8_t* object) { return reinterpret_cast<ViewState*>(object)->shown; });
    contactsMethods[0x40 / 8] = reinterpret_cast<uintptr_t>(
        +[](uint8_t* object, bool show) { reinterpret_cast<ViewState*>(object)->shown = show; });
    ViewState diplomacy{diplomacyMethods, true, false};
    ViewState contacts{contactsMethods, false, false};
    auto* contactsPtr = reinterpret_cast<uint8_t*>(&contacts);
    auto* idler = reinterpret_cast<uint8_t*>(&contactsPtr);
    ContactsReturn locations{nullptr, &idler, offsetof(ViewState, fromContacts), 0};
    auto* view = reinterpret_cast<uint8_t*>(&diplomacy);
    CloseDiplomacyFromButton(locations, view);
    if (diplomacy.shown || contacts.shown)
        return false;
    diplomacy.shown = diplomacy.fromContacts = true;
    CloseDiplomacyFromButton(locations, view);
    return !diplomacy.shown && contacts.shown;
}

static bool TestBossThreatStub(aibossthreat::Locations found) {
    constexpr uint8_t setup[] = {
        0x53, 0x41, 0x56, // push rbx; push r14
        0x48, 0x8B, 0xD9, // mov rbx, rcx
        0x48, 0x8B, 0xC2, // mov rax, rdx
        0x4D, 0x8B, 0xF0, // mov r14, r8
    };
    constexpr uint8_t finish[] = {0x41, 0x5E, 0x5B, 0xC3}; // pop r14; pop rbx; ret
    auto buffer = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!buffer)
        return false;
    auto end = buffer + 64 - sizeof(finish);
    found.resume = end;
    const auto code = aibossthreat::ThreatStub(found);
    memcpy(buffer, setup, sizeof(setup));
    memcpy(buffer + sizeof(setup), code.data(), code.size());
    memcpy(end, finish, sizeof(finish));
    FlushInstructionCache(GetCurrentProcess(), buffer, 64);

    using Estimate = void (*)(const int64_t*, int64_t, int64_t*);
    auto estimate = reinterpret_cast<Estimate>(buffer);
    std::vector<int64_t> fleet(found.cachedPower / sizeof(int64_t) + 1);
    constexpr int64_t floor = 40000LL << 15;
    constexpr int64_t avatar = 119032LL << 15;
    const struct {
        int64_t cached;
        int64_t minimum;
        int64_t expected;
    } cases[] = {
        {0, floor, floor},
        {-1, floor, floor},
        {floor, floor, floor},
        {avatar, floor, avatar},
        {avatar, INT64_MAX, INT64_MAX},
        {INT64_MAX, floor, INT64_MAX},
    };
    bool ok = true;
    for (const auto& test : cases) {
        fleet.back() = test.cached;
        int64_t result = -1;
        estimate(fleet.data(), test.minimum, &result);
        if (result != test.expected)
            ok = false;
    }
    VirtualFree(buffer, 0, MEM_RELEASE);
    return ok;
}

static bool TestWarRefreshStub(const aiwarguard::Locations& war) {
    // Match the native flag write's inputs: RDI points to the AI, EAX is the negated bool.
    constexpr uint8_t setup[] = {0x57, 0x48, 0x8B, 0xF9, 0x8B, 0xC2}; // push rdi; mov rdi, rcx; mov eax, edx
    constexpr uint8_t finish[] = {0x5F, 0xC3};                        // pop rdi; ret
    auto buffer = static_cast<uint8_t*>(VirtualAlloc(nullptr, 128, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!buffer)
        return false;
    auto end = buffer + 126;
    auto code = aiwarguard::RefreshStub(war, end);
    memcpy(buffer, setup, sizeof(setup));
    memcpy(buffer + sizeof(setup), code.data(), code.size());
    memcpy(end, finish, sizeof(finish));
    FlushInstructionCache(GetCurrentProcess(), buffer, 128);

    using SetPrepareWar = void (*)(uint32_t*, int);
    auto set = reinterpret_cast<SetPrepareWar>(buffer);
    std::vector<uint32_t> ai(war.aiFlags / sizeof(uint32_t) + 1);
    auto& flags = ai.back();
    constexpr uint32_t other = 0x400;
    constexpr uint32_t preparing = aiwarguard::kPreparing;
    constexpr uint32_t dirty = aiwarguard::kNeedStrategicWarData;
    const struct {
        uint32_t before;
        int prepare;
        uint32_t after;
    } cases[] = {
        {other, 0, other},
        {other, -1, other | preparing},
        {other | preparing, -1, other | preparing},
        {other | preparing, 0, other | dirty},
        {other | preparing | dirty, 0, other | dirty},
        {other | dirty, -1, other | preparing | dirty},
    };
    bool ok = true;
    for (const auto& test : cases) {
        flags = test.before;
        set(ai.data(), test.prepare);
        if (flags != test.after)
            ok = false;
    }
    VirtualFree(buffer, 0, MEM_RELEASE);
    return ok;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("usage: locate_test <stellaris.exe> [--expect-known]\n");
        return 2;
    }
    setvbuf(stdout, nullptr, _IONBF, 0); // keep what was printed if a lookup crashes
    bool expectKnown = argc > 2 && strcmp(argv[2], "--expect-known") == 0;

    HMODULE mod = LoadLibraryExA(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!mod) {
        printf("FAIL: cannot map %s (error %lu)\n", argv[1], GetLastError());
        return 1;
    }
    auto base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(mod) & ~uintptr_t(3));
    locate::Image img = locate::Describe(base);
    locate::StringLocations str;
    locate::Locations loc;
    std::string error;
    ULONGLONG t0 = GetTickCount64();
    bool ok = locate::LocateStrings(img, str, error) && locate::Locate(img, loc, error);
    ULONGLONG ms = GetTickCount64() - t0;
    if (!ok) {
        printf("FAIL: %s\n", error.c_str());
        return 1;
    }
    printf("located everything in %llu ms\n", ms);

    auto rva = [&](const void* p) { return static_cast<unsigned long long>(static_cast<const uint8_t*>(p) - base); };
    int failures = 0;
    auto expect = [&](const char* what, unsigned long long got, unsigned long long want) {
        bool good = !expectKnown || got == want;
        printf("  %-24s 0x%llX%s\n", what, got, good ? "" : "  MISMATCH");
        if (!good) {
            printf("    want 0x%llX\n", want);
            ++failures;
        }
    };
    auto* crashLaunch = crashreport::LocateLaunch(img, error);
    if (!crashLaunch) {
        printf("FAIL Crash reporter launch: %s\n", error.c_str());
        ++failures;
    } else {
        expect("Crash reporter launch", rva(crashLaunch), 0x1cacd61);
    }

    auto* contactsReset = uinavigation::LocateContactsScrollReset(img, error);
    if (!contactsReset) {
        printf("FAIL Contacts scroll: %s\n", error.c_str());
        ++failures;
    } else {
        expect("Contacts scroll reset", rva(contactsReset), 0xff030f);
    }
    uinavigation::ContactsReturn contactsReturn;
    if (!uinavigation::LocateContactsReturn(img, contactsReturn, error)) {
        printf("FAIL Contacts return: %s\n", error.c_str());
        ++failures;
    } else {
        expect("Diplomacy close binding", rva(contactsReturn.closeCallbackLoad), 0x116e0b5);
        // 4.5.x: +0x1da9/+0xd80; 4.6.0: +0x1f99/+0xe28.
        bool layout45 = contactsReturn.fromContacts == 0x1da9 && contactsReturn.contactsView == 0xd80;
        bool layout46 = contactsReturn.fromContacts == 0x1f99 && contactsReturn.contactsView == 0xe28;
        if (!(layout45 || (!expectKnown && layout46))) {
            printf("FAIL Contacts return layout\n");
            ++failures;
        }
    }
    if (!TestNavigationPlacement()) {
        printf("FAIL navigation arrow placement\n");
        ++failures;
    }
    if (!TestContactsReturn()) {
        printf("FAIL explicit Diplomacy close and Contacts return\n");
        ++failures;
    }
    uinavigation::Locations navigation;
    if (!uinavigation::Locate(img, navigation, error)) {
        printf("FAIL view navigation: %s\n", error.c_str());
        ++failures;
    } else {
        expect("CGuiView::Reload", rva(navigation.reload), 0x1a7f7b0);
        expect("Diplomacy::Show", rva(navigation.showDiplomacy), 0x11719b0);
        const std::vector<uint32_t> ids{4, 8, 2};
        using uinavigation::Adjacent;
        // 4.5.x: selection +0xa8c, trigger count +0x23fc, Contacts view +0xd80; 4.6.0: +0xb1c, +0x28d4, +0xe28.
        bool layout45 = navigation.selectionCount == 0xa8c && navigation.megaTriggerCount == 0x23fc &&
                        navigation.contactsView == 0xd80;
        bool layout46 = !expectKnown && navigation.selectionCount == 0xb1c && navigation.megaTriggerCount == 0x28d4 &&
                        navigation.contactsView == 0xe28;
        if (!(layout45 || layout46) || navigation.fleetClass != 0x1280 || navigation.megaTarget != 0x4b0 ||
            navigation.countryId != 0x20 || navigation.diplomacyTarget != 0x698 || Adjacent(ids, 2, true) != 4 ||
            Adjacent(ids, 4, false) != 2 ||
            Adjacent(ids, 8, true) != 2 || Adjacent(ids, 10, false) != 2 || Adjacent({}, 8, true) != UINT32_MAX) {
            printf("FAIL view navigation layout or adjacent selection\n");
            ++failures;
        }
    }

    expect("compare", rva(loc.compare), 0x14b3270);
    expect("fleetGroupUpdate", rva(loc.fleetGroupUpdate), 0x14b34c0);
    expect("fleetGroupVtblSlot", rva(loc.fleetGroupVtblSlot), 0x2455490);
    expect("fleetDb", rva(loc.fleetDb), 0x31129d8);
    expect("shipDb", rva(loc.shipDb), 0x3114c58);
    expect("buildString", rva(str.buildString), 0x33b960);
    expect("gameFree", rva(str.gameFree), 0x20218a4);
    expect("fleetIdOffset", loc.fleetIdOffset, 0x30);
    expect("shipIdOffset", loc.shipIdOffset, 0x18);
    expect("fleetShipsOffset", loc.fleetShipsOffset, 0x320);
    expect("fleetShipCountOffset", loc.fleetShipCountOffset, 0x32c);
    expect("fleetNameSubobject", loc.fleetNameSubobject, 0x50);
    expect("fleetNameVtblOffset", loc.fleetNameVtblOffset, 0x30);
    expect("shipDateOffset", loc.shipDateOffset, 0xf98);

    // The name function the fleet's vtable slot points to (CFleet::GetLocalizedName).
    if (expectKnown) {
        bool thunk = locate::IsFleetNameThunk(str, base + 0x1af370);
        printf("  fleet name thunk at 0x1AF370 %s\n", thunk ? "recognized" : "NOT recognized");
        if (!thunk)
            ++failures;
    }

    locate::MegaLocations mega;
    if (!locate::LocateMega(img, mega, error)) {
        printf("FAIL megastructures: %s\n", error.c_str());
        return 1;
    }
    printf("located megastructures\n");
    expect("mega groupUpdate", rva(mega.groupUpdate), 0x14bf270);
    expect("mega groupVtblSlot", rva(mega.groupVtblSlot), 0x2452930);
    expect("mega entryUpdate", rva(mega.entryUpdate), 0x14bea10);
    expect("mega typeGetName", rva(mega.typeGetName), 0x3b25e0);
    expect("megaDb", rva(mega.megaDb), 0x3114c68);
    expect("megaIdOffset", mega.megaIdOffset, 0x8);
    expect("megaTypeOffset", mega.megaTypeOffset, 0x178);
    expect("megaCustomNameFlag", mega.megaCustomNameFlag, 0x148);
    expect("megaCustomName", mega.megaCustomName, 0x120);
    expect("typeIdOffset", mega.typeIdOffset, 0x8);

    locate::TickLocations bench;
    if (!locate::LocateTicks(img, bench, error)) {
        printf("FAIL benchmark: %s\n", error.c_str());
        return 1;
    }
    locate::FleetHistoryLocations history;
    locate::FleetTabs fleetTabs;
    if (!locate::LocateFleetHistory(img, loc, bench.gameState, history, error) ||
        !locate::LocateFleetTabs(img, fleetTabs, error)) {
        printf("FAIL fleet sorting: %s\n", error.c_str());
        return 1;
    }
    printf("fleet create +%llX (%zu bytes), merge +%llX, outliner list update +%llX, tab type +%zx\n",
           rva(history.create), history.createStolen, rva(history.merge), rva(fleetTabs.listUpdate), fleetTabs.tabType);
    expect("fleet creation", rva(history.create), 0x2689b0);
    expect("fleet merge", rva(history.merge), 0xc84e50);
    expect("fleet outliner tab type", fleetTabs.tabType, 0xe4);
    printf("located the benchmark's functions\n");
    expect("console Execute", rva(bench.execute), 0x1b43650);
    expect("consoleLockedFlag", bench.consoleLockedFlag, 0xa9);
    expect("RunCommandNow", rva(bench.runCommand), 0x1b13120);
    expect("g_bAddToHistory", rva(bench.addToHistory), 0x2813d72);
    expect("CConsole::_pInstance", rva(bench.console), 0x3159310);
    expect("CheckTick", rva(bench.checkTick), 0x934e20);
    expect("idlerSpeed", bench.idlerSpeed, 0x590);
    expect("idlerPaused", bench.idlerPaused, 0x594);
    expect("gGameSpeedTurnTimes", rva(bench.speedTurnTimes), 0x23a8868);
    expect("HandleTurnTick", rva(bench.turnTick), 0x251800);
    expect("stateTick", bench.stateTick, 0x8);
    expect("stateDate", bench.stateDate, 0xc0);
    expect("RenderFrame", rva(bench.renderFrame), 0x24bdd0);
    combatwork::Targets targets;
    combatwork::ControllerSites controllers;
    combatwork::BypassSites bypass;
    if (!combatwork::LocateTargets(img, targets, error) ||
        !combatwork::LocateControllers(img, bench, controllers, error) ||
        !combatwork::LocateBypasses(img, bypass, error)) {
        printf("FAIL combat or bypass: %s\n", error.c_str());
        return 1;
    }
    printf("combat work: loop +%llX type %u, controller +%llX, search +%llX checks +%llX/+%llX\n",
           rva(targets.parallelCall), targets.initialType, rva(controllers.settingsCall), rva(bypass.searchCall),
           rva(bypass.contains[0]), rva(bypass.contains[1]));
    expect("combat targeting loop", rva(targets.parallelCall), 0xa0c12a);
    expect("combat country flags", rva(controllers.settingsCall), 0xa0b8ff);
    expect("bypass path search", rva(bypass.searchCall), 0x765421);
    expect("bypass origin", rva(bypass.contains[0]), 0x7762c7);
    expect("bypass destination", rva(bypass.contains[1]), 0x7762e1);
    locate::TickPhaseCalls phases;
    if (!locate::LocateTickPhases(bench, phases, error)) {
        printf("FAIL tick phases: %s\n", error.c_str());
        ++failures;
    } else {
        printf("tick phase calls: micro +%llX, AI +%llX, daily +%llX, monthly +%llX, yearly +%llX\n",
               rva(phases.micro), rva(phases.ai), rva(phases.daily), rva(phases.monthly), rva(phases.yearly));
        locate::FleetLoopCall loop;
        if (!locate::LocateFleetLoop(img, phases, loop, error)) {
            printf("FAIL MicroUpdate fleet loop: %s\n", error.c_str());
            ++failures;
        } else {
            printf("MicroUpdate fleet loop: targeting call +%llX, MicroUpdateSerial call +%llX\n",
                   rva(loop.targetsCall), rva(loop.serialCall));
        }
        locate::MonthCheckpointCalls month;
        if (!locate::LocateMonthCheckpoints(img, phases, month, error)) {
            printf("FAIL monthly checkpoints: %s\n", error.c_str());
            ++failures;
        } else {
            printf("monthly checkpoints: MonthlyUpdate +%llX, colony monthly +%llX, UpdatePopJobs calls +%llX +%llX, "
                   "manager calls %s +%llX +%llX\n",
                   rva(month.monthly), rva(month.colonyMonthly), rva(month.popJobs[0]), rva(month.popJobs[1]),
                   month.managers[0] ? "(4.6+)" : "(none)", month.managers[0] ? rva(month.managers[0]) : 0ull,
                   month.managers[1] ? rva(month.managers[1]) : 0ull);
        }
    }
    locate::BenchControls controls;
    if (!locate::LocateBenchControls(img, bench, controls, error)) {
        printf("FAIL benchmark controls: %s\n", error.c_str());
        return 1;
    }
    expect("SetGameSpeed", rva(controls.setSpeed), 0x934c50);
    expect("SetPaused", rva(controls.setPaused), 0x935340);
    locate::BenchReload reload;
    // 4.6.0 loads a save through a request passed to the idler instead of a pending path on it;
    // sef_bench's multi-run reload is not ported there and must say so. The checks below do not depend on it.
    if (!locate::LocateBenchReload(img, reload, error)) {
        if (locate::IsLoadRequestBuild(img)) {
            printf("SKIP benchmark reload: %s\n", error.c_str());
        } else {
            printf("FAIL benchmark reload: %s\n", error.c_str());
            ++failures;
        }
    } else {
        expect("pending local save", reload.path, 0xe98);
    }
    if (!locate::LocateGamestateDump(img, error)) {
        printf("FAIL gamestate dump: %s\n", error.c_str());
        return 1;
    }
    if (!locate::LocateScriptProfiler(img, error)) {
        printf("FAIL script profiler: %s\n", error.c_str());
        return 1;
    }
    locate::HeadlessLocations headless;
    if (!locate::LocateHeadless(img, headless, error)) {
        printf("FAIL headless: %s\n", error.c_str());
        return 1;
    }
    uint8_t* usableThreads = locate::LocateNumUsableThreads(img, error);
    if (!usableThreads) {
        printf("FAIL headless worker count: %s\n", error.c_str());
        return 1;
    }
    printf("located the headless renderer, frame cap and worker count\n");
    expect("CInGameIdler::RenderInternal", rva(headless.renderInternal), 0x92b970);
    expect("g_vMaxFPS", rva(headless.maxFps), 0x3114e8c);
    expect("GetNumUsableThreads", rva(usableThreads), 0x1b46e20);
    expect("g_bFrameSmoothing", rva(bench.frameSmoothing), 0x2807830);
    expect("NUM_COMMANDS_PER_TURN", rva(bench.commandsPerTurn), 0x31157d8);
    expect("g_nTicksPerTurn", rva(bench.ticksPerTurn), 0x2807834);
    expect("g_CurrentGameState", rva(bench.gameState), 0x3114700);
    expect("idlerMultiplayer", bench.idlerMultiplayer, 0x180);

    locate::SaveLocations saves;
    if (!locate::LocateSaves(img, saves, error)) {
        printf("FAIL saves: %s\n", error.c_str());
        return 1;
    }
    printf("located saving and loading\n");
    expect("StartSaveToPath", rva(saves.startSave), 0xa890d0);
    expect("CGameState::Load", rva(saves.load), 0x264110);
    expect("OnNewGameStarted", rva(saves.newGame), 0x2710d0);
    expect("g_bIsReadingSaveFile", rva(saves.readingSave), 0x3114e21);
    locate::SaveWriteLocations saveWrite;
    if (!locate::LocateSaveWrite(img, saves, saveWrite, error)) {
        printf("FAIL save write: %s\n", error.c_str());
        return 1;
    }
    printf("located save completion\n");
    expect("ZipAndWrite", rva(saveWrite.zipAndWrite), 0xa8a1f0);
    expect("save parameters", saveWrite.paramsOffset, 0x70);
    expect("archive destructor", rva(saveWrite.destroyArchive), 0x1b3af20);
    expect("PHYSFS_close", rva(saveWrite.closeFile), 0x1b685e0);
    expect("cloud write", rva(saveWrite.cloudWrite), 0x1c9f270);
    expect("zip AddFile", rva(saveWrite.addFile), 0x1d03420);

    locate::VariableLocations vars;
    locate::LogScriptLocations logs;
    locate::MultiplayerLocations mp;
    uint8_t *effectCommand = nullptr, *readExecute = nullptr;
    if (!locate::LocateVariables(img, vars, error) ||
        !locate::LocateLogScript(img, vars.effectName, vars.triggerName, logs, error) ||
        !locate::LocateMultiplayer(img, mp, error) ||
        !locate::LocateEffectCommand(img, bench.gameState, &effectCommand, &readExecute, error)) {
        printf("FAIL script storage: %s\n", error.c_str());
        return 1;
    }
    locate::LocalObserved observed;
    if (!locate::LocateLocalObserved(img, readExecute, observed, error)) {
        printf("FAIL local observed country: %s\n", error.c_str());
        return 1;
    }
    printf("located script storage\n");
    expect("CGameState::GetLocalObserved", rva(observed.get), 0x2659f0);
    expect("country id offset", observed.countryId, 0x20);
    expect("AccessVariablePointer", rva(vars.access), 0x9f7df0);
    expect("GetVariablePointer", rva(vars.get), 0x9f7ec0);
    expect("variables find", rva(vars.find), 0x227390);
    expect("CVariables::SetVariable", rva(vars.set), 0x7aae10);
    expect("variables map", vars.map, 0x8);
    expect("entry empty", vars.entryEmpty, 0x4);
    expect("entry value", vars.entryValue, 0x38);
    expect("variable effect name", vars.effectName, 0xc0);
    expect("variable trigger name", vars.triggerName, 0x220);
    expect("storage logEffect", rva(logs.logEffect), 0x1743450);
    expect("storage logTrigger", rva(logs.logTrigger), 0x19a7cf0);
    expect("log effect text", logs.logEffectText, 0xc0);
    expect("log trigger text", logs.logTriggerText, 0x220);
    expect("log text call", rva(logs.textCall), 0x17434f3);
    expect("ProcessString", rva(logs.processString), 0x9d3140);
    expect("multiplayer session", rva(mp.session), 0x3114e68);
    expect("multiplayer flag", mp.flag, 0x180);
    expect("storage effect command", rva(effectCommand), 0xec6390);
    expect("storage readExecute", rva(readExecute), 0xec58f0);
    locate::IntelLocations intel;
    if (!locate::LocateIntel(img, intel, error)) {
        printf("FAIL fleet intel: %s\n", error.c_str());
        return 1;
    }
    printf("located the fleet intel lookup\n");
    expect("intel lookup", rva(intel.lookup), 0x755bf0);
    expect("automation search", rva(intel.search), 0xe6e7d0);
    expect("selfObject", intel.selfObject, 0x2c48);
    expect("selfId", intel.selfId, 0x20);
    expect("selfRelation", rva(intel.selfRelation), 0x28522b0);
    expect("relData", intel.relData, 0x2c58);
    expect("relCount", intel.relCount, 0x2c64);
    expect("relObject", intel.relObject, 0x8);
    expect("defaultRelation", rva(intel.defaultRelation), 0x3114150);
    expect("relVirtual", intel.relVirtual, 0x38);
    expect("relFlags", intel.relFlags, 0x60);
    expect("relSharedBit", intel.relSharedBit, 25);
    expect("countryDb", rva(intel.countryDb), 0x3114c38);
    expect("nullCountry", rva(intel.nullCountry), 0x3112ea0);
    expect("countryId", intel.countryId, 0x20);
    expect("ownerIntel", intel.ownerIntel, 0x12e8);
    expect("hashFind", rva(intel.hashFind), 0xaf11a0);
    expect("noOwnIntel", intel.noOwnIntel, 0x314c);
    expect("ownIntelExpired", rva(intel.ownIntelExpired), 0x74ab60);
    expect("sysData", intel.sysData, 0x110);
    expect("sysCount", intel.sysCount, 0x11c);
    expect("sysKey", intel.sysKey, 0x8);
    expect("subData", intel.subData, 0x18);
    expect("subCount", intel.subCount, 0x24);
    expect("subValue", intel.subValue, 0xc);

    locate::CombatLocations combat;
    if (!locate::LocateCombat(img, combat, error)) {
        printf("FAIL combat map: %s\n", error.c_str());
        return 1;
    }
    printf("located the combat participants map\n");
    expect("combat insert", rva(combat.insert), 0x2c5e10);
    expect("combat map count", rva(combat.count), 0x34ee700);
    expect("countFirst", combat.countFirst, 0x14);
    expect("countLast", combat.countLast, 0xa4);
    expect("tail", combat.tail, 0xa8);

    locate::MegaAffordLocations afford;
    if (!locate::LocateMegaAfford(img, afford, error)) {
        printf("FAIL megastructure CanAfford: %s\n", error.c_str());
        return 1;
    }
    printf("located the AI's megastructure placement\n");
    expect("CanAfford", rva(afford.canAfford), 0xd50770);
    expect("FindBestPositionForMegaStructure", rva(afford.findBest), 0xbd7df0);

    locate::AiDistanceLocations aiDist;
    if (!locate::LocateAiDistance(img, aiDist, error)) {
        printf("FAIL AI fleet distance sort: %s\n", error.c_str());
        return 1;
    }
    printf("located the AI's fleet distance sort\n");
    expect("GetDistance", rva(aiDist.getDistance), 0x6a0400);
    expect("fleet sort insertion call", rva(aiDist.insertionCall), 0xc01b6a + 44);
    expect("fleet sort stable call", rva(aiDist.stableCall), 0xc01b6a + 122);

    modifiermerge::Locations merge;
    triggerdispatch::Targets triggers;
    if (!modifiermerge::Locate(img, merge, error) || !triggerdispatch::Locate(img, triggers, error)) {
        printf("FAIL modifier merge or trigger dispatch: %s\n", error.c_str());
        return 1;
    }
    printf("located merge call +%llX, trigger Evaluate +%llX, AND +%llX, OR +%llX, NOR +%llX, scripted +%llX\n",
           rva(merge.call), rva(triggers.evaluate), rva(triggers.andFn), rva(triggers.orFn), rva(triggers.norFn),
           rva(triggers.scripted));
    expect("unscaled modifier merge call", rva(merge.call), 0x231927);
    expect("CTrigger::Evaluate", rva(triggers.evaluate), 0x344bb0);
    expect("CAndTrigger::ActualEvaluate", rva(triggers.andFn), 0x346a00);

    // 4.6.0 and later only; 4.5.x's Clone is another vtable slot with another layout.
    modclone::Locations modClone;
    if (!modclone::Locate(img, modClone, error)) {
        if (locate::IsLoadRequestBuild(img)) {
            printf("FAIL modifier clone: %s\n", error.c_str());
            ++failures;
        } else {
            printf("SKIP modifier clone (before 4.6.0): %s\n", error.c_str());
        }
    } else {
        printf("located CPdxModifier::Clone 0x%llX, record calls return to 0x%llX/0x%llX, refcount 0x%llX/0x%llX\n",
               rva(modClone.clone), rva(modClone.returns[0]), rva(modClone.returns[1]), rva(modClone.bump),
               rva(modClone.release));
    }

    // 4.6.0 and later only: 4.5.x reads no extra components.
    designvals::Locations designValues;
    if (!designvals::Locate(img, designValues, error)) {
        if (locate::IsLoadRequestBuild(img)) {
            printf("FAIL design values: %s\n", error.c_str());
            ++failures;
        } else {
            printf("SKIP design values (before 4.6.0): %s\n", error.c_str());
        }
    } else {
        printf("located RecalcSpecialValues call 0x%llX -> 0x%llX, implementation +0x%X, frame +0x%X\n",
               rva(designValues.site), rva(designValues.recalc), designValues.layout.implOffset, designValues.frame);
    }

    // [diagnostics] modifier_rebuild_causes: every Windows build.
    rebuildcauses::Locations rebuild;
    if (!rebuildcauses::Locate(img, rebuild, error)) {
        printf("FAIL modifier rebuild causes: %s\n", error.c_str());
        ++failures;
    } else {
        printf("located the modifier flush 0x%llX (flags +%X/+%X/+%X), Invalidate 0x%llX, PerformImmediate 0x%llX\n",
               rva(rebuild.update), rebuild.disabled, rebuild.busy, rebuild.dirty, rva(rebuild.invalidate),
               rva(rebuild.performImmediate));
    }

    locate::ShipModifierLocations shipMod;
    if (!locate::LocateShipModifiers(img, shipMod, error)) {
        printf("FAIL ship modifier lookups: %s\n", error.c_str());
        return 1;
    }
    printf("located the ship modifier lookups\n");
    expect("CShipSize::GetModifierValue", rva(shipMod.getValue), 0xd29dd0);

    // 4.6.0 and later only; 4.5.x works approval out differently and the setting says so.
    locate::FactionApprovalLocations faction;
    if (!locate::LocateFactionApproval(img, faction, error)) {
        if (locate::IsLoadRequestBuild(img)) {
            printf("FAIL faction approval: %s\n", error.c_str());
            ++failures;
        } else {
            printf("SKIP faction approval (before 4.6.0): %s\n", error.c_str());
        }
    } else {
        printf("located the faction approval: CalcApprovalEffect 0x%llX, IsFulfilled 0x%llX, multiplier 0x%llX\n",
               rva(faction.calcApproval), rva(faction.isFulfilled), rva(faction.multiplier));
        printf("  approval +0x%X/+0x%X, types 0x%X/0x%X, faction country +0x%X, country id +0x%X, "
               "modifiers +0x%X/+0x%X\n",
               faction.approval[0], faction.approval[1], faction.type[0], faction.type[1], faction.factionCountry,
               faction.countryId, faction.countryModifier, faction.factionModifier);
        if (faction.type[0] == faction.type[1] || faction.approval[0] == faction.approval[1]) {
            printf("FAIL faction approval: both branches read the same approval or modifier type\n");
            ++failures;
        }
    }

    // Every Windows build 4.5.2-4.6.1.
    locate::ArmyNameLocations armyNames;
    if (!locate::LocateArmyNames(img, armyNames, error)) {
        printf("FAIL army names: %s\n", error.c_str());
        ++failures;
    } else {
        const auto& l = armyNames.layout;
        printf("located the army name loops: calls +%llX +%llX, Serialize +%llX, SVariable::Serialize +%llX; key +0x%X, "
               "variables +0x%X/+0x%X, value +0x%X\n",
               rva(armyNames.sites[0]), rva(armyNames.sites[1]), rva(armyNames.serialize), rva(armyNames.varSerialize),
               l.key, l.varsData, l.varsSize, l.varValue);
    }

    uint8_t* focusCheck = empirefocus::LocateCardCheck(img, error);
    if (!focusCheck) {
        printf("FAIL empire focus card check: %s\n", error.c_str());
        return 1;
    }
    printf("located the empire focus card check at 0x%llX\n", rva(focusCheck));
    expect("focus card check", rva(focusCheck), 0x96a131 + empirefocus::kEvaluateCall);

    uint8_t* checksumFlag = achievements::LocateChecksumFlag(img, error);
    if (!checksumFlag) {
        printf("FAIL achievement checksum flag: %s\n", error.c_str());
        return 1;
    }
    printf("located the achievement checksum flag at 0x%llX\n", rva(checksumFlag));
    expect("achievement checksum flag", rva(checksumFlag), 0x1b97d2 + achievements::kSetz);

    modifiercurve::Locations curve;
    if (!modifiercurve::Locate(img, curve, error)) {
        printf("FAIL modifier add functions: %s\n", error.c_str());
        return 1;
    }
    printf("located the modifier add functions at 0x%llX, 0x%llX, 0x%llX (definitions 0x%llX, stride 0x%X, "
           "category +0x%X, mask +0x%X, types +0x%X/+0x%X, entries +0x%X/+0x%X)\n",
           rva(curve.addEntry), rva(curve.addEntryScaled), rva(curve.addValueOnly),
           rva(reinterpret_cast<uint8_t*>(curve.definitions)), curve.stride, curve.category, curve.mask, curve.types,
           curve.count, curve.entries, curve.entryCount);
    expect("AddModifierEntry", rva(curve.addEntry), 0x231400);
    expect("AddModifierEntry (scaled)", rva(curve.addEntryScaled), 0x231640);
    expect("AddModifierValueOnly", rva(curve.addValueOnly), 0x3e6aa0);
    if (curve.stride != 0xb0 || curve.category != 0x9c || curve.settings != 0xa8 || curve.mask != 0xac ||
        curve.types != 0x10 || curve.count != 0x1c || curve.entries != 0x38 || curve.entryCount != 0x44) {
        printf("FAIL modifier layout differs from 4.5.2-4.6.1's\n");
        ++failures;
    }
    joblimits::Locations jobs;
    if (!joblimits::Locate(img, jobs, error)) {
        printf("FAIL job limits: %s\n", error.c_str());
        return 1;
    }
    printf("located the job limits: call 0x%llX of CreateAndDestroyJobs 0x%llX (colony id +0x%X, jobs +0x%X; job id +0x%X, "
           "type +0x%X, maximum +0x%X, limits +0x%X +0x%X)\n",
           rva(jobs.createCall), rva(jobs.create), jobs.colonyId, jobs.colonyJobs, jobs.jobId, jobs.jobType, jobs.maximum,
           jobs.manual, jobs.automated);
    expect("CreateAndDestroyJobs", rva(jobs.create), 0xb328b0);
    if (jobs.colonyId != 0x10 || jobs.jobId != 0x10 || jobs.jobType != 0x18) {
        printf("FAIL job limits: the colony or job layout differs from 4.5.2-4.6.2's\n");
        ++failures;
    }
    specieslist::Locations list;
    if (!specieslist::Locate(img, list, error)) {
        printf("FAIL species list: %s\n", error.c_str());
        return 1;
    }
    printf("located the species list: Update 0x%llX, UpdateSpeciesList 0x%llX, UpdateItem 0x%llX, GetBaseSpecies 0x%llX "
           "(mode +0x%X, rows +0x%X, selected +0x%X, listbox +0x%X; header +0x%X, open +0x%X, species +0x%X; id +0x%X; "
           "sluggish +0x%X, scrollbar +0x%X value +0x%X)\n",
           rva(list.update), rva(list.list), rva(list.updateItem), rva(list.baseSpecies), list.mode, list.items,
           list.selected, list.listbox, list.header, list.open, list.species, list.speciesId, list.sluggish,
           list.scrollbar, list.scrollValue);
    printf("located its rows: PerFrameUpdate 0x%llX, SetScissorRectangle 0x%llX, COverlappingElementsBox::Update 0x%llX "
           "(object +0x%X), CheckIsParentsRendered 0x%llX\n",
           rva(list.rowFrame), rva(list.rowScissor), rva(list.overlap), list.overlapOrigo, rva(list.rendered));
    if (list.overlapOrigo != 0x1a0 || list.header != 0x270 || list.species != 0x288 || list.speciesId != 0x10 || list.sluggish != 0x2ec ||
        list.scrollbar != 0x288 || list.scrollValue != 0xd8) {
        printf("FAIL species list: the row or list box layout differs from 4.5.2-4.6.2's\n");
        ++failures;
    }
    totalwar::Locations total;
    if (!totalwar::Locate(img, total, error)) {
        printf("FAIL total war occupation: %s\n", error.c_str());
        return 1;
    }
    printf("located the total war hand-over: ForEachCedeablePlanet 0x%llX, GetWarWith 0x%llX, IsTotalWar 0x%llX, together "
           "0x%llX, lambda 0x%llX (system id +0x%X, planets +0x%X, owner +0x%X; planet id +0x%X, carrier +0x%X; country id "
           "+0x%X, valid +0x%X; war valid +0x%X, attackers +0x%X, goals +0x%X +0x%X, threat +0x%X)\n",
           rva(total.cedePlanets), rva(total.getWarWith), rva(total.isTotalWar), rva(total.together), rva(total.lambdaVtbl),
           total.systemId, total.systemPlanets, total.systemOwner, total.planetId, total.planetCarrier, total.countryId,
           total.countryValid, total.warValid, total.attackers, total.attackerGoal, total.defenderGoal, total.threat);
    expect("CGalacticObject::ForEachCedeablePlanet", rva(total.cedePlanets), 0x878800);
    if (total.systemId != 8 || total.attackers != 0x88 || total.attackerGoal != 0xd8 || total.defenderGoal != 0xf8) {
        printf("FAIL total war occupation: the war layout differs from 4.5.2-4.6.2's\n");
        ++failures;
    }
    stockpiledecay::Locations stockpile;
    if (!stockpiledecay::Locate(img, stockpile, error)) {
        printf("FAIL stockpile cap: %s\n", error.c_str());
        return 1;
    }
    printf("located the stockpile cap: CapTable 0x%llX, SetResource 0x%llX, GetResource 0x%llX (resources 0x%llX "
           "+0x%X, index +0x%X, country module +0x%X, IsValid slot +0x%X)\n",
           rva(stockpile.capTable), rva(stockpile.setResource), rva(stockpile.getResource),
           rva(reinterpret_cast<uint8_t*>(stockpile.resources)), stockpile.resourceArray, stockpile.resourceIndex,
           stockpile.countryModule, stockpile.moduleValidSlot);
    expect("CEconomyCountryModule::CapTable", rva(stockpile.capTable), 0x7fefd0);
    expect("CEconomyCountryModule::SetResource", rva(stockpile.setResource), 0x7feee0);
    if (stockpile.resourceArray != (locate::IsLoadRequestBuild(img) ? 0x58u : 0x8u) ||
        stockpile.resourceIndex != (locate::IsLoadRequestBuild(img) ? 0x8u : 0x18u)) {
        printf("FAIL stockpile cap: the resource layout is not 4.5's or 4.6's\n");
        ++failures;
    }
    {
        // The Sell surplus policy came with 4.6.2, and with it the save key of its sales.
        static const char kKey[] = "last_month_surplus_sales";
        bool hasPolicy = false;
        for (const auto& s : img.data)
            hasPolicy |= std::search(s.begin, s.end, kKey, kKey + sizeof kKey) != s.end;
        stockpiledecay::SaleLocations sale;
        std::string saleError;
        const bool found = stockpiledecay::LocateSale(img, sale, saleError);
        if (found)
            printf("located the surplus seller at 0x%llX (market +0x%X, capped_surplus +0x%X, game state 0x%llX)\n",
                   rva(sale.seller), sale.market, sale.surplus, rva(reinterpret_cast<uint8_t*>(sale.gameState)));
        else
            printf("no surplus seller: %s\n", saleError.c_str());
        if (found != hasPolicy) {
            printf("FAIL surplus seller: %s, but the build %s the surplus policy\n", found ? "found" : "not found",
                   hasPolicy ? "has" : "lacks");
            ++failures;
        } else if (found && (sale.surplus != 0x2898 || sale.market != 0x950 ||
                             reinterpret_cast<uint8_t**>(sale.countryDb) == nullptr)) {
            printf("FAIL surplus seller: layout differs from Steam 4.6.2's\n");
            ++failures;
        }
    }
    {
        // [empire_quotas]: 4.6.2 only (the solver was compiled differently before); the build with the
        // Sell surplus policy is the one it must be found in.
        static const char kKey[] = "last_month_surplus_sales";
        bool is462 = false;
        for (const auto& s : img.data)
            is462 |= std::search(s.begin, s.end, kKey, kKey + sizeof kKey) != s.end;
        empirequotas::Locations quotas;
        std::string quotaError;
        const bool found = empirequotas::Locate(img, quotas, quotaError);
        if (found)
            printf("located the empire generator at 0x%llX (solver call 0x%llX, DoStart 0x%llX called at 0x%llX, civic "
                   "draw 0x%llX, civic fill called at 0x%llX, nomad shuffle 0x%llX, DLC mask 0x%llX; designs +0x%X x 0x%X, flag +0x%X, classes +0x%X; solver ethics +0x%X, candidates "
                   "+0x%X..+0x%X; databases +0x%X/+0x%X)\n",
                   rva(quotas.randomize), rva(quotas.solveCall), rva(quotas.doStart), rva(quotas.doStartCall),
                   rva(quotas.civicDrawCall), rva(quotas.fillCivicsCall), rva(quotas.nomadShuffleCall), rva(quotas.dlcMask), quotas.designs, quotas.designSize, quotas.randomizedFlag, quotas.classes,
                   quotas.ethics, quotas.preferredEthics, quotas.potentialOrigins, quotas.civicsDb.objects,
                   quotas.civicsDb.count);
        if (found)
            printf("located the government solver's copy 0x%llX, _Config assignment 0x%llX and destructor 0x%llX\n",
                   rva(quotas.solverCopy), rva(quotas.configAssign), rva(quotas.solverDestroy));
        else
            printf("no empire generator: %s\n", quotaError.c_str());
        if (found != is462) {
            printf("FAIL empire generator: %s on a build %s 4.6.2\n", found ? "found" : "not found",
                   is462 ? "that is" : "before");
            ++failures;
        } else if (found &&
                   (quotas.solveCall - quotas.randomize != 0x873 || quotas.doStartCall >= quotas.doStart ||
                    quotas.randomizeCalls.size() != 2 || quotas.designs != 0x80 || quotas.designSize != 0xcc0 ||
                    quotas.randomizedFlag != 0x80 || quotas.classes != 0x38 || quotas.ethics != 0x18 ||
                    quotas.origin != 0x50 || quotas.potentialEthics != 0x3e0 || quotas.civicsDb.objects != 0x58 ||
                    quotas.civicsDb.count != 0x64)) {
            printf("FAIL empire generator: layout differs from 4.6.2's\n");
            ++failures;
        }
        empirequotas::TabLocations tab;
        const bool tabFound = found && empirequotas::LocateTab(img, quotas, tab, quotaError);
        if (tabFound)
            printf("located the setup screen's Update 0x%llX, PdxLocalize 0x%llX, IsPlayable of civics 0x%llX, authorities "
                   "0x%llX and ethics 0x%llX, IsRandomized 0x%llX (origin flag +0x%X, hidden +0x%X, potential +0x%X/+0x%X)\n",
                   rva(tab.update), rva(tab.localize), rva(tab.civicPlayable), rva(tab.authorityPlayable),
                   rva(tab.ethicPlayable), rva(tab.classRandomized), tab.civicIsOrigin, tab.hidden, tab.civicPotential,
                   tab.authorityPotential);
        if (is462 && (!tabFound || tab.civicIsOrigin != 0x8a4 || tab.hidden != 0x71 || tab.civicPotential != 0x238 ||
                      tab.authorityPotential != 0x158)) {
            printf("FAIL empire quotas tab: %s\n", tabFound ? "layout differs from 4.6.2's" : quotaError.c_str());
            ++failures;
        }
        empirequotas::LobbyLocations lobby;
        const bool lobbyFound = is462 && empirequotas::LocateLobby(img, lobby, quotaError);
        if (lobbyFound)
            printf("located the multiplayer lobby's Update 0x%llX, its game state 0x%llX and player count +0x%X\n",
                   rva(lobby.update), rva(reinterpret_cast<const uint8_t*>(lobby.gameState)), lobby.humanCount);
        if (is462 && (!lobbyFound || lobby.humanCount != 0x24)) {
            printf("FAIL empire quotas lobby tab: %s\n", lobbyFound ? "layout differs from 4.6.2's" : quotaError.c_str());
            ++failures;
        }
    }
    uint8_t* mathRemainder = scriptmath::LocateRemainder(img, error);
    if (!mathRemainder) {
        printf("FAIL script math remainder: %s\n", error.c_str());
        return 1;
    }
    printf("located the script math remainder at 0x%llX\n", rva(mathRemainder));
    expect("script math remainder", rva(mathRemainder), 0x1bb34d0);
    districtguard::Location districts;
    if (!districtguard::Locate(img, districts, error)) {
        printf("FAIL remove_all_districts: %s\n", error.c_str());
        return 1;
    }
    printf("located remove_all_districts\n");
    expect("RemoveAllDistricts", rva(districts.function), 0x1727070);
    expect("RemoveAllDistricts read", rva(districts.at), 0x1727151);

    locate::IncomeTargetLocations income;
    if (!locate::LocateIncomeTarget(img, income, error)) {
        printf("FAIL AI income targets: %s\n", error.c_str());
        return 1;
    }
    printf("located the AI's income target loop\n");
    expect("income target loop", rva(income.loop), 0xb52e70);
    expect("CalcScalingSubplans call", rva(income.scalingCall), 0xb52ed4);
    expect("CalcScalingSubplans", rva(income.calcScaling), 0xb53940);

    // The AI fixes: each part on its own, as stellaris-engine-fixes locates them.
    locate::AiFixLocations ai;
    struct {
        const char* what;
        bool (*locate)(const locate::Image&, locate::AiFixLocations&, std::string&);
    } aiParts[] = {
        {"the build plan", locate::LocateBuildPlan},
        {"the opportunist pass", locate::LocateOpportunist},
        {"the war distance malus", locate::LocateWarDistance},
        {"the truce division", locate::LocateTruce},
        {"the expansion data refresh", locate::LocateExpansionRefresh},
        {"the queued ships count", locate::LocateQueuedShips},
        {"the design sections", locate::LocateDesignSections},
        {"the AI's day counters", locate::LocateAiSchedule},
        {"the AI's saved random", locate::LocateSavedRandom},
        {"the build plan's skip", locate::LocatePlanSkip},
        {"the build plan's multi-build", locate::LocatePlanMultiBuild},
        {"the idle colony ship count", locate::LocateColonizerIdle},
        {"the construction ship's range", locate::LocateStationRange},
        {"the survey blacklist's clear", locate::LocateSurveyBlacklist},
        {"the unassigned fleet walk", locate::LocateFleetWalk},
        {"the leave-war claims call", locate::LocateLeaveWarClaims},
        {"the lost rival priority", locate::LocateRivalPriority},
    };
    for (auto& part : aiParts) {
        if (!part.locate(img, ai, error)) {
            printf("FAIL AI fixes, %s: %s\n", part.what, error.c_str());
            return 1;
        }
    }
    // This setting must also locate independently when both other walk fixes are off.
    locate::AiFixLocations multi;
    if (!locate::LocatePlanMultiBuild(img, multi, error) || multi.planCheckCall != ai.planCheckCall ||
        multi.planMultiBuildJump != ai.planMultiBuildJump || multi.planContinue != ai.planContinue) {
        printf("FAIL standalone multi-build locator: %s\n", error.c_str());
        return 1;
    }
    planorders::Pass orders, concurrent;
    if (orders.Admit(nullptr) || !orders.Admit(&ai) || !orders.Admit(&multi) || orders.Admit(&ai) ||
        orders.Size() != 2 || !concurrent.Admit(&ai)) {
        printf("FAIL duplicate planet orders or shared order history\n");
        return 1;
    }
    orders.Clear();
    if (orders.Size() || !orders.Admit(&ai) || concurrent.Admit(&ai)) {
        printf("FAIL resetting a weekly build plan\n");
        return 1;
    }
    printf("located the AI fixes\n");
    aibossthreat::Locations boss;
    if (!aibossthreat::Locate(img, boss, error)) {
        printf("FAIL AI boss threat floor: %s\n", error.c_str());
        return 1;
    }
    if (!TestBossThreatStub(boss)) {
        printf("FAIL AI boss threat floor stub\n");
        return 1;
    }
    printf("located and tested the AI boss threat floor\n");
    expect("boss estimate store", rva(boss.site), 0xba4abf);
    expect("cached fleet power", boss.cachedPower, 0x308);
    aihousingneed::Locations housing;
    if (!aihousingneed::Locate(img, housing, error)) {
        printf("FAIL AI housing need: %s\n", error.c_str());
        return 1;
    }
    if (aihousingneed::NeedWithoutIdle(500000, 200000) != 300000 || aihousingneed::NeedWithoutIdle(500000, 900000) != 0 ||
        aihousingneed::NeedWithoutIdle(-100000, 50000) != -100000 || aihousingneed::NeedWithoutIdle(500000, 0) != 500000) {
        printf("FAIL AI housing need arithmetic\n");
        return 1;
    }
    printf("located the AI housing need and the colony's available jobs\n");
    expect("housing need", rva(housing.needs), 0xb4d780);
    expect("colony jobs", housing.jobsData, 0x38);
    expect("job workforce", housing.workforce, 0x90);
    expect("job type", housing.jobType, 0x18);
    expect("job available for AI", housing.availableForAi, 0xab1);
    aiplanetautomation::Locations automation;
    if (!aiplanetautomation::Locate(img, automation, error)) {
        printf("FAIL AI planet automation: %s\n", error.c_str());
        return 1;
    }
    aigovernor::Locations gov;
    if (!aigovernor::Locate(img, automation.function, gov, error)) {
        printf("FAIL AI economic governor: %s\n", error.c_str());
        return 1;
    }
    {
        // Offline unit tests for aigovernor.h pure logic.
        const int64_t wPop = aigovernor::AdjustTechWeight("tech_robotic_workers", 100000);
        const int64_t wMega = aigovernor::AdjustTechWeight("tech_orbital_arc_furnace", 100000);
        const int64_t wTier = aigovernor::AdjustTechWeight("tech_alloys_1", 100000);
        const int64_t wNorm = aigovernor::AdjustTechWeight("tech_lasers_2", 100000);
        const int64_t wFill = aigovernor::AdjustTechWeight("tech_embassy_complex", 100000);
        if (!(wPop > wMega && wMega > wTier && wTier > wNorm && wNorm > wFill && wFill > 0)) {
            printf("FAIL AI governor tech weight ordering\n");
            return 1;
        }
        const int64_t picks[] = {wFill, wPop, wNorm};
        if (aigovernor::PickBestTechIndex(picks, 3, 42) != 1) {
            printf("FAIL AI governor deterministic tech argmax\n");
            return 1;
        }
        if (aigovernor::AdjustDesignationScore("col_city", 160000) != 10000 ||
            aigovernor::AdjustDesignationScore("col_research", 100000) != 300000 ||
            aigovernor::AdjustDesignationScore("col_foundry", 100000) != 400000 ||
            aigovernor::AdjustDesignationScore("col_mining", 100000) != 100000) {
            printf("FAIL AI governor designation scoring\n");
            return 1;
        }
        int64_t cat0[2] = {100000, 0};
        int64_t cat1[2] = {300000, 0};
        int64_t* cats[2] = {cat0, cat1};
        int64_t stocks[2] = {12000000, 12000000};
        int64_t balance[2] = {200000, -100000};
        cat0[1] = 100000;
        if (aigovernor::DistributeStockpileUpkeep(cats, 2, 2, stocks, balance) != 1 ||
            cat0[0] != 125000 || cat1[0] != 375000 || cat0[1] != 100000) {
            printf("FAIL AI governor upkeep stockpile distribution\n");
            return 1;
        }
        cat0[0] = cat1[0] = 50000LL * aigovernor::kFixedScale;
        stocks[0] = 6000000LL * aigovernor::kFixedScale;
        balance[0] = 100000LL * aigovernor::kFixedScale;
        if (aigovernor::DistributeStockpileUpkeep(cats, 2, 1, stocks, balance) != 1 ||
            cat0[0] != 75000LL * aigovernor::kFixedScale || cat1[0] != cat0[0] ||
            aigovernor::ScaleFixed(INT64_MIN, 2, 1) != -aigovernor::kMaxSafeFixed ||
            aigovernor::ScaleFixed(INT64_MAX, 3, 1) != aigovernor::kMaxSafeFixed) {
            printf("FAIL AI governor wide scaling\n");
            return 1;
        }
        // Phase 2: Job-slot micro unit tests.
        if (aigovernor::TargetJobWorkforceLimit("soldier", 40000000) != 0 ||
            aigovernor::TargetJobWorkforceLimit("clerk", 10000000) != 0 ||
            aigovernor::TargetJobWorkforceLimit("trader", 50000000) != 20000000 ||
            aigovernor::TargetJobWorkforceLimit("trader", 20000000) != -1 ||
            aigovernor::TargetJobWorkforceLimit("physicist", 50000000) != -1) {
            printf("FAIL AI governor job micro targeting\n");
            return 1;
        }
        // Phase 3: Building build-plan weight unit tests.
        if (aigovernor::AdjustBuildingPlanWeight("building_robot_assembly_plant", 100000) != 2000000 ||
            aigovernor::AdjustBuildingPlanWeight("building_research_lab_1", 100000) != 300000 ||
            aigovernor::AdjustBuildingPlanWeight("building_stronghold", 800000) != 100000 ||
            aigovernor::AdjustBuildingPlanWeight("building_hydroponics_farm", 100000) != 100000) {
            printf("FAIL AI governor building plan weighting\n");
            return 1;
        }
        // Phase 4: Traditions & Ascension Perks unit tests.
        if (aigovernor::AdjustTraditionCategoryWeight("tradition_genetics", 100000) != 5000000 ||
            aigovernor::AdjustTraditionCategoryWeight("tradition_prosperity", 100000) != 1000000 ||
            aigovernor::AdjustTraditionCategoryWeight("tradition_subterfuge", 400000) != 100000 ||
            aigovernor::AdjustAscensionPerkWeight("ap_engineered_evolution", 100000) != 5000000 ||
            aigovernor::AdjustAscensionPerkWeight("ap_arcology_project", 100000) != 3000000 ||
            aigovernor::AdjustAscensionPerkWeight("ap_mastery_of_nature", 600000) != 100000) {
            printf("FAIL AI governor tradition/perk weighting\n");
            return 1;
        }
        // Phase 5: Building upgrades & District build-plan unit tests.
        if (aigovernor::AdjustUpgradePlanWeight("building_research_lab_2", 100000) != 1000000 ||
            aigovernor::AdjustUpgradePlanWeight("building_stronghold", 800000) != 100000 ||
            aigovernor::AdjustUpgradePlanWeight("building_autochthon_monument", 100000) != 400000 ||
            aigovernor::AdjustDistrictPlanWeight("district_arcology_arms_industry", 100000) != 400000 ||
            aigovernor::AdjustDistrictPlanWeight("district_ark_harvest", 100000) != 400000 ||
            aigovernor::AdjustDistrictPlanWeight("district_ark_city", 400000) != 100000) {
            printf("FAIL AI governor upgrade/district weighting\n");
            return 1;
        }
        // Phase 6: Personality-aware trade/science/militarist steering unit tests.
        const auto pTrade = aigovernor::ClassifyPersonality("peaceful_traders");
        const auto pSci = aigovernor::ClassifyPersonality("erudite_explorers");
        const auto pMil = aigovernor::ClassifyPersonality("fanatic_purifiers");
        if (pTrade != aigovernor::Personality::Trade || pSci != aigovernor::Personality::Science ||
            pMil != aigovernor::Personality::Militarist ||
            aigovernor::TargetJobWorkforceLimit("trader", 50000000, pTrade) != -1 ||
            aigovernor::AdjustDesignationScore("col_city", 100000, pTrade) != 150000 ||
            aigovernor::AdjustBuildingPlanWeight("building_commercial_zone", 100000, pTrade) != 300000 ||
            aigovernor::AdjustTraditionCategoryWeight("tradition_mercantile", 100000, pTrade) != 1500000 ||
            aigovernor::AdjustDistrictPlanWeight("district_rw_commercial", 100000, pTrade) != 200000 ||
            aigovernor::AdjustBuildingPlanWeight("building_research_lab_1", 100000, pSci) != 500000 ||
            aigovernor::AdjustBuildingPlanWeight("building_foundry_1", 100000, pMil) != 500000) {
            printf("FAIL AI governor personality-aware weighting\n");
            return 1;
        }
        // Phase 7 + 10: Open-job overbuilding gate (ignoring enforcers/idle worlds), excess-farmer trim, precincts.
        if (!aigovernor::IsAlwaysUsefulBuilding("building_robot_assembly_plant") ||
            !aigovernor::IsAlwaysUsefulBuilding("building_research_institute") ||
            !aigovernor::IsAlwaysUsefulBuilding("building_research_lab_1") ||
            !aigovernor::IsIdleJob("civilian") || aigovernor::IsIdleJob("miner") ||
            !aigovernor::IsIgnoredOpenJob("enforcer") || aigovernor::IsIgnoredOpenJob("artisan") ||
            aigovernor::AdjustBuildingPlanWeight("building_precinct_house", 100000) != 100000 ||
            aigovernor::ApplyOpenJobGate(160000, 450LL * 100000, false) != 160000 ||
            aigovernor::ApplyOpenJobGate(160000, 600LL * 100000, false) != 40000 ||
            aigovernor::ApplyOpenJobGate(160000, 1100LL * 100000, false) != 10000 ||
            aigovernor::ApplyOpenJobGate(160000, 1100LL * 100000, true) != 160000 ||
            aigovernor::ShouldSkipDistrict("district_city", 300LL * 100000, false) ||
            !aigovernor::ShouldSkipDistrict("district_city", 600LL * 100000, false) ||
            aigovernor::ShouldSkipDistrict("district_ark_harvest", 600LL * 100000, false) ||
            !aigovernor::ShouldSkipDistrict("district_farming", 0, true) ||
            aigovernor::ShouldSkipDistrict("district_farming", 0, false) ||
            aigovernor::TargetJobWorkforceLimit("farmer", 60000000, aigovernor::Personality::Balanced,
                                                aigovernor::Runway::Normal) != -1 ||
            aigovernor::TargetJobWorkforceLimit("farmer", 60000000, aigovernor::Personality::Balanced,
                                                aigovernor::Runway::Surplus) != 40000000 ||
            aigovernor::TargetJobWorkforceLimit("farmer", 20000000, aigovernor::Personality::Balanced,
                                                aigovernor::Runway::Surplus) != 0 ||
            aigovernor::TargetJobWorkforceLimit("farmer", 0, aigovernor::Personality::Balanced,
                                                aigovernor::Runway::Short, 60LL * 100000, -1, 40000000) != 20000000) {
            printf("FAIL AI governor Phase 7 overbuilding gate / farmer trim\n");
            return 1;
        }
        // Phase 8-9: Stability guard, naval-cap soldier economics, and resource runway unit tests.
        if (aigovernor::SoldierNavalCapValue(100LL * 100000, 100LL * 100000) != -1 ||
            aigovernor::SoldierNavalCapValue(110LL * 100000, 100LL * 100000) != 0 ||
            aigovernor::SoldierNavalCapValue(130LL * 100000, 100LL * 100000) != 1 ||
            aigovernor::ClassifyRunway(300LL * 100000, 50LL * 100000) != aigovernor::Runway::Normal ||
            aigovernor::ClassifyRunway(0, 0) != aigovernor::Runway::Normal ||
            aigovernor::ClassifyRunway(1000LL * 100000, -100LL * 100000) != aigovernor::Runway::Short ||
            aigovernor::ClassifyRunway(5000LL * 100000, -100LL * 100000) != aigovernor::Runway::Surplus ||
            aigovernor::ClassifyRunway(2000LL * 100000, 30LL * 100000) != aigovernor::Runway::Surplus ||
            aigovernor::AdjustDesignationScore("col_factory", 3200000, aigovernor::Personality::Balanced,
                                               aigovernor::Runway::Surplus) != 100000 ||
            aigovernor::AdjustDesignationScore("col_factory", 100000, aigovernor::Personality::Balanced,
                                               aigovernor::Runway::Short) != 300000 ||
            aigovernor::AdjustAscensionPerkWeight("ap_arcology_project", 100000) <=
                aigovernor::AdjustAscensionPerkWeight("ap_one_vision", 100000) ||
            !aigovernor::IsAscensionPathPerk("ap_mind_over_matter") ||
            aigovernor::IsAscensionPathPerk("ap_one_vision") ||
            !aigovernor::IsWorldAscensionPerk("ap_arcology_project") ||
            !aigovernor::IsWorldAscensionPerk("ap_hive_worlds") ||
            !aigovernor::IsWorldAscensionPerk("ap_machine_worlds") ||
            aigovernor::IsWorldAscensionPerk("ap_technological_ascendancy") ||
            aigovernor::TargetJobWorkforceLimit("soldier", 0, aigovernor::Personality::Balanced,
                                                aigovernor::Runway::Normal, 35LL * 100000, -1,
                                                400LL * 100000) != -1 ||
            aigovernor::TargetJobWorkforceLimit("trader", 200LL * 100000, aigovernor::Personality::Balanced,
                                                aigovernor::Runway::Normal, 35LL * 100000, -1,
                                                600LL * 100000, true) != 400LL * 100000 ||
            aigovernor::AdjustDesignationScore("col_research", 100000, pSci, aigovernor::Runway::Short) != 100000 ||
            aigovernor::TargetJobWorkforceLimit("soldier", 0, aigovernor::Personality::Balanced,
                                                aigovernor::Runway::Normal, 70LL * 100000, 1,
                                                400LL * 100000) != 200LL * 100000 ||
            aigovernor::TargetJobWorkforceLimit("soldier", 200LL * 100000, aigovernor::Personality::Balanced,
                                                aigovernor::Runway::Normal, 70LL * 100000, 0,
                                                400LL * 100000) != -1 ||
            aigovernor::AdjustBuildingPlanWeight("building_stronghold", 800000, aigovernor::Personality::Balanced,
                                                 35LL * 100000, -1) != 800000 ||
            aigovernor::AdjustBuildingPlanWeight("building_stronghold", 800000, aigovernor::Personality::Balanced,
                                                 70LL * 100000, 1) != 800000) {
            printf("FAIL AI governor Phase 8-9 stability/naval-cap/runway economics\n");
            return 1;
        }
    }
    printf("located and tested the AI economic governor\n");
    printf("located the planet automation gate and the country's colonies\n");
    expect("planet automation", rva(automation.function), 0x6f6390);
    expect("planet automation gate", rva(automation.gateJz), 0x6f63c4);
    expect("country human ids", automation.humans, 0x314c);
    expect("country colonies", automation.coloniesData, 0x2708);
    expect("colony automation flag", automation.enabled, 0xf28);
    aiwarguard::Locations war;
    if (!aiwarguard::Locate(img, war, error)) {
        printf("FAIL AI war plan check: %s\n", error.c_str());
        return 1;
    }
    if (!TestWarRefreshStub(war)) {
        printf("FAIL AI war plan cancellation refresh\n");
        return 1;
    }
    printf("located the AI declaration check and tested the cancellation refresh\n");
    aifleettrace::Locations fleetTrace;
    if (!aifleettrace::Locate(img, fleetTrace)) {
        printf("FAIL AI fleet trace: signatures or call targets changed\n");
        ++failures;
    } else {
        printf(
            "located the AI fleet trace: group target/system/mission/fleets/country +0x%zx/+0x%zx/+0x%zx/+0x%zx/+0x%zx, "
            "available +0x%zx, ids +0x%zx/+0x%zx, strategy list %u (+0x%zx/+0x%zx, target +0x%zx)\n",
            fleetTrace.groupTarget, fleetTrace.groupSystem, fleetTrace.groupMission, fleetTrace.groupFleetCount,
            fleetTrace.groupCountry, fleetTrace.availableCount, fleetTrace.systemId, fleetTrace.countryId,
            fleetTrace.hostileList, fleetTrace.strategiesEntries, fleetTrace.strategiesCount, fleetTrace.entryTarget);
        // The offsets the trace hard-coded before it read them from the code.
        expect("trace group target", fleetTrace.groupTarget, 0x10);
        expect("trace group system", fleetTrace.groupSystem, 0x18);
        expect("trace group mission", fleetTrace.groupMission, 0x30);
        expect("trace group fleet count", fleetTrace.groupFleetCount, 0x54);
        expect("trace group country", fleetTrace.groupCountry, 0x58);
        expect("trace available count", fleetTrace.availableCount, 0x14);
        expect("trace system id", fleetTrace.systemId, 8);
        expect("trace country id", fleetTrace.countryId, 0x20);
        expect("trace minister module", fleetTrace.ministerModule, 8);
        expect("trace module AI slot", fleetTrace.moduleAiSlot, 0x28);
        expect("trace AI strategies slot", fleetTrace.aiStrategiesSlot, 0x20);
        expect("trace hostile list", fleetTrace.hostileList, 14);
        expect("trace strategy entries", fleetTrace.strategiesEntries, 8);
        expect("trace strategy count", fleetTrace.strategiesCount, 0x14);
        expect("trace strategy entry target", fleetTrace.entryTarget, 8);
    }
    expect("war score", rva(war.score), 0xc3cc20);
    expect("war declaration eligibility", rva(war.isPossible), 0x9ac4b0);
    expect("war cancellation flag write", rva(war.refresh), 0x6c347c);
    expect("plan walk", rva(ai.planWalk), 0xbc36b0);
    expect("plan stop jump", rva(ai.planStopJump), 0xbc378f);
    expect("plan item check call", rva(ai.planCheckCall), 0xbc3788);
    expect("plan item check", rva(ai.planCheck), 0xbc3ce0);
    expect("plan continue", rva(ai.planContinue), 0xbc3c89);
    expect("plan multi-build jump", rva(ai.planMultiBuildJump), 0xbc3c60);
    expect("colonizer idle count", rva(ai.colonizerIdle), 0xbb67ee);
    expect("colonizer ship count", ai.colonizerShipCount, 0x32c);
    expect("BuildStation", rva(ai.buildStation), 0xbbf870);
    expect("outpost penalty load", rva(ai.penaltyLoadOutpost), 0xbbe795);
    expect("station penalty load", rva(ai.penaltyLoadStation), 0xbbf728);
    expect("station penalty", rva(ai.stationPenalty), 0x3151db8);
    expect("survey blacklist jump", rva(ai.blacklistJump), 0xbb58b9);
    expect("fleet walk ship count exit", rva(ai.fleetWalkExits[0]), 0xc0ed80);
    expect("fleet walk system exit", rva(ai.fleetWalkExits[1]), 0xc0ede5);
    expect("fleet walk continue", rva(ai.fleetWalkContinue), 0xc0ef72);
    expect("minister strategy", ai.ministerStrategy, 0x88);
    expect("plan array", ai.planArray, 0x30);
    expect("plan Clear call", rva(ai.planClearCall), 0xbc3cc6);
    expect("plan Clear", rva(ai.planClear), 0xb551a0);
    expect("null buildable", rva(ai.nullBuildable), 0x3112f60);
    expect("ResolveColony", rva(ai.resolveColony), 0xbf5d70);
    expect("colony check object", ai.colonyCheckObject, 0x8);
    expect("colony check slot", ai.colonyCheckSlot, 0x8);
    expect("HasQueued...Construction", rva(ai.hasQueued), 0xdd2270);
    expect("opportunist pass", rva(ai.opportunist), 0xb79f0b);
    expect("opportunist join", rva(ai.opportunistJoin), 0xb7a06b);
    expect("target slot", ai.targetSlot, 0x88);
    expect("country wars", ai.countryWars, 0x2ba8);
    expect("country war count", ai.countryWarCount, 0x2bb4);
    expect("country personality", ai.countryPersonality, 0x33f8);
    expect("opportunist flag", ai.personalityOpportunist, 0x54);
    expect("country id", ai.countryId, 0x20);
    expect("country fleet power", ai.countryPower, 0x2f30);
    expect("war id", ai.warId, 0x20);
    expect("war attackers", ai.warAttackers, 0x80);
    expect("war defenders", ai.warDefenders, 0x98);
    expect("participant stride", ai.memberStride, 0x18);
    expect("participant id", ai.memberId, 0x8);
    expect("AI countryDb", rva(ai.countryDb), 0x3114c38);
    expect("AI nullCountry", rva(ai.nullCountry), 0x3112ea0);
    expect("warDb", rva(ai.warDb), 0x3114d10);
    expect("nullWar", rva(ai.nullWar), 0x3113758);
    expect("war distance malus", rva(ai.warDistance), 0xc3d27d);
    expect("MALUS_DISTANCE", rva(ai.malusDistance), 0x31159e8);
    expect("MALUS", rva(ai.malus), 0x3151e60);
    expect("malus skipped", rva(ai.malusSkip), 0xc3d2a4);
    expect("truce operand", rva(ai.truceOperand), 0xc3c762);
    expect("BOXED_IN_MULT", rva(ai.boxedInMult), 0x3115ba0);
    expect("expansion year check", rva(ai.expansionYears), 0xb6f8ee);
    expect("queued ships owned test", rva(ai.queuedOwnedTest), 0xb831b8);
    expect("seed-0 sections call", rva(ai.sectionsSeedZeroCall), 0xbb7c4e);
    expect("CAICore::Update", rva(ai.aiUpdate), 0x1afdd20);
    expect("AI core id", ai.coreId, 0x328);
    expect("AI random position", ai.randomPosition, 0x32c);
    expect("AI random seed", ai.randomSeed, 0x330);
    expect("AI week counter", ai.weekCounter, 0x334);
    expect("AI month counter", ai.monthCounter, 0x338);
    expect("AI year counter", ai.yearCounter, 0x33c);
    expect("saved random_count jump", rva(ai.savedRandomJumps[0]), 0xb77b02);
    expect("saved random_seed jump", rva(ai.savedRandomJumps[1]), 0xb77b41);
    expect("g_bUseSavedRandom", rva(ai.useSavedRandom), 0x3114e38);
    expect("leave-war claims call", rva(ai.leaveClaimsCall), 0xbab9b1);
    expect("CalcNumClaims", rva(ai.calcNumClaims), 0x6a6b30);
    expect("diplomacy module owner", ai.moduleOwner, 0x10);
    expect("country diplomacy module", ai.countryDiplomacy, 0x2a90);
    expect("diplomacy module IsValid slot", ai.moduleValidSlot, 0x80);
    expect("lost rival priority", rva(ai.rivalLostPriority), 0xb7d436);

    locate::LexerLocations lexer;
    if (!locate::LocateLexer(img, lexer, error)) {
        printf("FAIL token strings: %s\n", error.c_str());
        return 1;
    }
    printf("located the token strings' table\n");
    expect("RebuildLookup", rva(lexer.rebuild), 0x1bb5b20);
    expect("lexer instance", rva(lexer.instance), 0x1bb5ab0);
    expect("SetSizeAndEmplace", rva(lexer.setSize), 0x38d290);
    expect("CString assign", rva(lexer.assign), 0x15bcf0);
    expect("table", lexer.array, 0x68);
    expect("table data", lexer.data, 0x70);
    expect("table size", lexer.count, 0x7c);
    expect("wanted", lexer.wanted, 0x80);
    expect("dynamic data", lexer.dynData, 0x58);
    expect("dynamic count", lexer.dynCount, 0x64);
    expect("token name", lexer.tokenName, 0x10);

    locate::DeferredRefLocations deferred;
    if (!locate::LocateDeferredRefs(img, deferred, error)) {
        printf("FAIL deferred references: %s\n", error.c_str());
        return 1;
    }
    printf("located the deferred references: list +0x%zx/+0x%zx, entries 0x%zx bytes, owner +0x%zx\n", deferred.data,
           deferred.count, deferred.entrySize, deferred.owner);
    expect("deferred Register_Internal", rva(deferred.registerRef), 0x1bb8b90);
    expect("deferred Unregister", rva(deferred.unregister), 0x1bb8e60);
    if (deferred.data != 8 || deferred.count != 0x14 || deferred.entrySize != 0xa8 || deferred.owner != 0x60) {
        printf("FAIL deferred references: unexpected layout\n");
        return 1;
    }

    modlookup::Locations modLookup;
    if (!modlookup::Locate(img, modLookup, error)) {
        printf("FAIL modifier lookup: %s\n", error.c_str());
        return 1;
    }
    printf("located the modifier definition lookups\n");
    expect("TryAddDynamicModifier loop", rva(modLookup.loop), 0x36e318);
    expect("GetTypeFromToken", rva(modLookup.getType), 0x36df40);
    if (modLookup.stride != 0xb0 || modLookup.token != 0x90 || modLookup.type != 0x94) {
        printf("FAIL modifier lookup: unexpected layout\n");
        return 1;
    }

    locate::ModifierDocsLocations docs;
    if (!locate::LocateModifierDocs(img, docs, error)) {
        printf("FAIL modifier documentation: %s\n", error.c_str());
        return 1;
    }
    printf("located the modifier documentation\n");
    expect("LogDefinitions", rva(docs.logDefinitions), 0x36d540);

    locate::LogNewlinesLocations logNewlines;
    if (!locate::LocateLogNewlines(img, logNewlines, error)) {
        printf("FAIL logger newlines: %s\n", error.c_str());
        return 1;
    }
    printf("located the logger newline loop: +%llX, CString::Replace +%llX\n",
           static_cast<unsigned long long>(rva(logNewlines.loop)),
           static_cast<unsigned long long>(rva(logNewlines.stringReplace)));
    expect("logger newline loop", rva(logNewlines.loop), 0x1b3ff34);

    locate::SaveFormatLocations saveFmt;
    if (!locate::LocateSaveFormat(img, saveFmt, error)) {
        printf("FAIL save format: %s\n", error.c_str());
        return 1;
    }
    printf("located save format: sprintf +%llX, snprintf +%llX\n",
           static_cast<unsigned long long>(rva(saveFmt.sprintfFn)),
           static_cast<unsigned long long>(rva(saveFmt.snprintfFn)));
    expect("CRT sprintf", rva(saveFmt.sprintfFn), 0xd38aa0);
    expect("CRT snprintf", rva(saveFmt.snprintfFn), 0x1b62610);

    locate::SaveWriterLocations saveWriter;
    if (!locate::LocateSaveWriter(img, saveWriter, error)) {
        printf("FAIL save writer: %s\n", error.c_str());
        return 1;
    }
    printf("located save writer: WriteData +%llX, WriteToken +%llX, WriteString +%llX\n",
           static_cast<unsigned long long>(rva(saveWriter.writeData)),
           static_cast<unsigned long long>(rva(saveWriter.writeToken)),
           static_cast<unsigned long long>(rva(saveWriter.writeString)));
    expect("CMemoryFile::WriteData", rva(saveWriter.writeData), 0x1b49f40);
    expect("CWriter::WriteTokenText", rva(saveWriter.writeToken), 0x16aa50);
    expect("CWriter::WriteIndent", rva(saveWriter.writeIndent), 0x1bb4510);
    expect("CWriter::WriteCString", rva(saveWriter.writeCString), 0x1bb57f0);
    expect("CWriter::WriteString", rva(saveWriter.writeString), 0x1bb3ff0);

    locate::StartupLookupLocations startupLookups;
    if (!locate::LocateStartupLookups(img, startupLookups, error)) {
        printf("FAIL startup lookups: %s\n", error.c_str());
        return 1;
    }
    printf("located startup lookups: TryRead +%llX, AddDyn +%llX, FindVar +%llX, GlobVar +%llX, EffRem +%llX\n",
           static_cast<unsigned long long>(rva(startupLookups.tryReadPatch)),
           static_cast<unsigned long long>(rva(startupLookups.addDynPatch)),
           static_cast<unsigned long long>(rva(startupLookups.findVar)),
           static_cast<unsigned long long>(rva(startupLookups.globVarPatch)),
           static_cast<unsigned long long>(rva(startupLookups.effectRemPatch)));

    locate::ScriptReaderLocations scriptReader;
    if (!locate::LocateScriptReader(img, startupLookups.addDynPatch, scriptReader, error)) {
        printf("FAIL script reader: %s\n", error.c_str());
        return 1;
    }
    printf("located script reader: ProcessArgs +%llX, ReplaceAll +%llX, TraitFind +%llX, StaticMod +%llX\n",
           static_cast<unsigned long long>(rva(scriptReader.processArgs)),
           static_cast<unsigned long long>(rva(scriptReader.replaceAll)),
           scriptReader.traitFind ? static_cast<unsigned long long>(rva(scriptReader.traitFind)) : 0ull,
           scriptReader.staticModFind ? static_cast<unsigned long long>(rva(scriptReader.staticModFind)) : 0ull);
    {
        // The operands read out of the two lookups (one byte late once crashed the game while it
        // loaded traits): where the trait function's pattern matches, its checks must pass, and the
        // null instances must be globals in the image.
        std::string ignored;
        const bool traitPattern = locate::FindOne(img, "trait find", locate::kStartupTraitFind, ignored) != nullptr;
        auto inImage = [&](const void* p) {
            const auto a = reinterpret_cast<const uint8_t*>(p);
            for (const auto& s : img.data)
                if (a >= s.begin && a + 8 <= s.end)
                    return true;
            return false;
        };
        if (traitPattern && !scriptReader.traitFind) {
            printf("FAIL script reader: the trait lookup matched but its operands don't agree\n");
            return 1;
        }
        if (scriptReader.traitFind) {
            printf("  trait groups +0x%zx, slot 0x%zx, mask +0x%zx, extra +0x%zx\n", scriptReader.traitGroups,
                   scriptReader.traitSlotSize, scriptReader.traitGroupsMask, scriptReader.traitGroupsExtra);
            if (!inImage(scriptReader.nullTrait)) {
                printf("FAIL script reader: the null trait is not a global in the image\n");
                return 1;
            }
        }
        if (scriptReader.staticModFind) {
            printf("  static modifiers +0x%zx, removed +0x%zx\n", scriptReader.staticModObjects,
                   scriptReader.staticModRemoved);
            if (!inImage(scriptReader.nullStaticMod)) {
                printf("FAIL script reader: the null static modifier is not a global in the image\n");
                return 1;
            }
        }
    }

    locate::DesignUpkeepLocations designUpkeep;
    if (!locate::LocateDesignUpkeep(img, designUpkeep, error)) {
        printf("FAIL design upkeep: %s\n", error.c_str());
        return 1;
    }
    printf("located design upkeep: CalcUpkeep +%llX, Global +%llX, PerRes +%llX\n",
           static_cast<unsigned long long>(rva(designUpkeep.calcUpkeep)),
           static_cast<unsigned long long>(rva(designUpkeep.applyGlobalMult)),
           static_cast<unsigned long long>(rva(designUpkeep.applyPerResMult)));

    locate::GuiCacheLocations guiLoc;
    if (!locate::LocateGuiCaches(img, guiLoc, error)) {
        printf("FAIL gui caches: %s\n", error.c_str());
        return 1;
    }
    printf("located gui caches: IdlerUpd +%llX, SessionUpd +%llX, Upgrade +%llX, CanMove +%llX, TT +%llX/+%llX\n",
           static_cast<unsigned long long>(rva(guiLoc.idlerUpdate)),
           static_cast<unsigned long long>(rva(guiLoc.sessionUpdate)),
           static_cast<unsigned long long>(rva(guiLoc.canAffordUpgrade)),
           static_cast<unsigned long long>(rva(guiLoc.calcCanMoveTo)),
           static_cast<unsigned long long>(rva(guiLoc.ttHandlerSite)),
           static_cast<unsigned long long>(rva(guiLoc.ttBuildSite)));

    locate::ModifierCascadeLocations modCascade;
    if (!locate::LocateModifierCascade(img, modCascade, error)) {
        printf("FAIL modifier cascade: %s\n", error.c_str());
        return 1;
    }
    printf("located modifier cascade: InvChild +%llX, AddInv +%llX, Update +%llX, relay +0x%zx\n",
           static_cast<unsigned long long>(rva(modCascade.invalidateChildren)),
           static_cast<unsigned long long>(rva(modCascade.addInvalid)),
           static_cast<unsigned long long>(rva(modCascade.nodeUpdate)), modCascade.relayNodeOffset);

    updatedialog::Locations updateDialog;
    if (!updatedialog::LocateUpdateDialog(img, updateDialog, error)) {
        printf("FAIL update dialog: %s\n", error.c_str());
        return 1;
    }
    printf("located update dialog: Idle +%llX, OK +%llX (0x%zx), YesNo +%llX (0x%zx)\n",
           static_cast<unsigned long long>(rva(updateDialog.idlerIdle)),
           static_cast<unsigned long long>(rva(updateDialog.okCtor)), updateDialog.okSize,
           static_cast<unsigned long long>(rva(updateDialog.yesNoCtor)), updateDialog.yesNoSize);
    expect("CGameIdler::Idle", rva(updateDialog.idlerIdle), 0x332ef0);
    expect("CPopupMessageOK::CPopupMessageOK", rva(updateDialog.okCtor), 0x23f520);
    expect("CPopupMessageYesNo::CPopupMessageYesNo", rva(updateDialog.yesNoCtor), 0xa8b660);

    locate::CrtHeapLocations crt;
    if (!locate::LocateCrtHeap(img, crt, error)) {
        printf("FAIL CRT heap: %s\n", error.c_str());
        return 1;
    }
    printf("located the CRT heap\n");
    expect("_malloc_base", rva(crt.malloc), 0x2055ca8);
    expect("_calloc_base", rva(crt.calloc), 0x2055bc8);
    expect("_realloc_base", rva(crt.realloc), 0x2058250);
    expect("_free_base", rva(crt.free), 0x205579c);
    expect("_msize_base", rva(crt.msize), 0x204bff0);
    expect("__acrt_heap", rva(crt.heap), 0x3111180);

    printf(failures ? "%d FAILURES\n" : "PASS\n", failures);
    return failures ? 1 : 0;
}
