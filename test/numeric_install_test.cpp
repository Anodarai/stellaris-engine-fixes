// Exercise the numeric, simulation and file-lookup installers against a private
// copy of the mapped game image. No game code runs.
#define SEF_PROXY_WINMM
#include "../src/dllmain.cpp"
#include "combatwork_callbacks.inl"

namespace {
shipreuse::HullTable* outerPlanning;
uint8_t* planningFleet;
int maximumCalls;
uint8_t* __fastcall MockDesign(uint8_t* object) { return object; }
int64_t* __fastcall MockMaximum(int64_t* out, uint8_t*, uint8_t*, uint8_t*, void*) {
    ++maximumCalls;
    *out = 200000;
    return out;
}

uint64_t __fastcall SimulatePlanning(uint8_t* nested) {
    if (!shipreuse::planning)
        return 0;
    int64_t current, maximum;
    FleetHull(planningFleet, &current);
    FleetMaxHull(planningFleet, &maximum);
    if (current != numeric::DecimalToBinary(100000) || maximum != numeric::DecimalToBinary(200000))
        return 0;
    if (nested)
        return shipreuse::planning != outerPlanning ? 17 : 0;
    outerPlanning = shipreuse::planning;
    const auto value = AiUpdateHook(reinterpret_cast<uint8_t*>(1));
    FleetHull(planningFleet, &current);
    return shipreuse::planning == outerPlanning ? value : 0;
}

bool TestPlanningScope() {
    if (!g_originalHull[0] || !g_originalHull[1])
        return false;
    // Resolve one ID to a synthetic null instance using the located layout.
    auto saved = g_fleetStats;
    auto& l = g_fleetStats;
    uint8_t fleet[0x10000]{}, ship[0x4000]{}, *nullShip = ship, *nullFleet = fleet, *db = nullptr;
    uint32_t id = 1, *ids = &id;
    int64_t hull = 100000;
    void* vtable[64]{};
    auto vt = vtable;
    vtable[l.designSlot / 8] = reinterpret_cast<void*>(&MockDesign);
    memcpy(ship + l.designObject, &vt, sizeof vt);
    memcpy(ship + l.hull, &hull, sizeof hull);
    memcpy(fleet + l.fleet.ships, &ids, sizeof ids);
    memcpy(fleet + l.fleet.count, &id, sizeof id);
    memcpy(fleet + l.fleetId, &id, sizeof id);
    l.fleet.shipDb = l.fleetDb = &db;
    l.fleet.nullShip = &nullShip;
    l.nullFleet = &nullFleet;
    l.maximum = MockMaximum;
    planningFleet = fleet;
    auto original = g_origAiUpdate;
    g_origAiUpdate = SimulatePlanning;
    auto value = AiUpdateHook(nullptr);
    g_origAiUpdate = original;
    outerPlanning = nullptr;
    int64_t outside;
    FleetHull(fleet, &outside);
    FleetMaxHull(fleet, &outside);
    g_fleetStats = saved;
    planningFleet = nullptr;
    // Two misses inside planning, three hits (recomputed in verify), two uncached calls after return.
    return value == 17 && !shipreuse::planning && maximumCalls == (shipreuse::hull.verify ? 7 : 4);
}

int sidebarLayouts;
uint8_t* sidebarGridField;
void __fastcall RecordSidebarLayout(uint8_t*) {
    ++sidebarLayouts;
    if (sidebarGridField) {
        uint8_t* replacement = nullptr;
        memcpy(sidebarGridField, &replacement, sizeof(replacement));
    }
}

bool TestSidebarLayout(HMODULE self, const locate::Image& img) {
    std::string error;
    auto* loop = locate::FindOne(img, "sidebar loop", sidebar::kLoop, error);
    if (!loop)
        return false;
    uint8_t original[48];
    memcpy(original, loop, sizeof(original));
    // A different insert overload must leave the entire loop at its original behavior.
    auto* forward = locate::FindOne(img, "grid add forwarding call", sidebar::kForward, error);
    if (!forward)
        return false;
    int32_t displacement = locate::Disp32(forward + 18);
    memset(forward + 18, 0, sizeof(displacement));
    bool rejected = !sidebar::Install(img, error) && memcmp(loop, original, sizeof(original)) == 0;
    memcpy(forward + 18, &displacement, sizeof(displacement));
    if (!rejected)
        return false;
    // Use the same setting and installer as the DLL. Both edits must land in this loop.
    InstallSidebarLayout(self, img);
    original[sidebar::kLayoutFlag] = 0;
    if (memcmp(loop, original, sidebar::kLoopExit) != 0 || loop[sidebar::kLoopExit] != 0xe8 ||
        loop[33] != 0x90 || loop[34] != 0x90 || memcmp(loop + 35, original + 35, sizeof(original) - 35) != 0)
        return false;
    auto* adapter = locate::RelTarget(loop + sidebar::kLoopExit + 1, loop + sidebar::kLoopExit + 5);
    if (!locate::MatchAt(adapter, locate::Parse("49 8B CE FF 25 00 00 00 00")) ||
        At<uintptr_t>(adapter, 9) != reinterpret_cast<uintptr_t>(&sidebar::Finish))
        return false;
    // All supported builds use the named GOG layouts. Check independently of the locator.
    if (sidebar::gridOffset != 0xa58 || sidebar::countOffset != 0x284 || sidebar::layoutSlot != 0x280)
        return false;
    void* vtable[0x280 / 8 + 1]{};
    vtable[0x280 / 8] = reinterpret_cast<void*>(&RecordSidebarLayout);
    uint8_t grid[0x288]{}, gui[0xa60]{};
    auto* tablePtr = vtable;
    auto* gridPtr = grid;
    memcpy(grid, &tablePtr, sizeof(tablePtr));
    memcpy(gui + 0xa58, &gridPtr, sizeof(gridPtr));
    for (int count : {0, 1, 12}) {
        memcpy(grid + 0x284, &count, sizeof(count));
        sidebarLayouts = 0;
        if (sidebar::Finish(gui) != grid || sidebarLayouts != (count > 0 ? 1 : 0))
            return false;
    }
    // The native state pass loads the grid again after the layout callbacks.
    sidebarGridField = gui + 0xa58;
    auto* afterLayout = sidebar::Finish(gui);
    sidebarGridField = nullptr;
    if (afterLayout != nullptr)
        return false;
    memcpy(gui + 0xa58, &gridPtr, sizeof(gridPtr));
    memset(grid, 0, sizeof(tablePtr)); // unreadable layout dispatch at the batch boundary
    return sidebar::Finish(gui) == grid && !sidebar::deferredFlag && loop[sidebar::kLayoutFlag] == 1 &&
           sidebar::Finish(gui) == grid;
}

int nativeLedgerCalls = 0;
void __fastcall NativeLedgerChange(uint8_t*, uint8_t*, int64_t) {
    ++nativeLedgerCalls;
}
void __fastcall NativeLedgerConvert(uint8_t*, void*, uint8_t*, int64_t) {
    ++nativeLedgerCalls;
}
void __fastcall FaultReadingStockpile(uint8_t*, void*, bool) {
    RaiseException(0xe0000001, 0, 0, nullptr);
}

bool TestLedgerFallback() {
    uint8_t registry[0x68]{};
    const int count = 2;
    memcpy(registry + g_resourceLedger.registryCount, &count, sizeof(count));
    struct Resource {
        uint8_t padding[0x18]{};
        int index;
        uint8_t* Bytes() { return reinterpret_cast<uint8_t*>(this); }
    } valid{{}, 0}, pastStockpile{{}, 2}, pastConversion{{}, 1}, negative{{}, -1};
    uint8_t* registryPtr = registry;
    g_resourceLedger.resources = &registryPtr;
    g_resourceLedger.resourceIndex = offsetof(Resource, index);
    g_ledgerOriginalAdd = g_ledgerOriginalRemove = &NativeLedgerChange;
    g_ledgerOriginalConvert = &NativeLedgerConvert;

    void* vtable[0xa8 / 8]{};
    vtable[g_resourceLedger.readSlot] = reinterpret_cast<void*>(&FaultReadingStockpile);
    auto* vtablePtr = vtable;
    auto* economy = reinterpret_cast<uint8_t*>(&vtablePtr);
    LedgerAdd(economy, valid.Bytes(), 1);
    if (!g_ledgerFailed || nativeLedgerCalls != 1)
        return false;

    int64_t balance = 19;
    resourceledger::Table table(&balance, 1, nullptr);
    uint64_t before = resourceledger::skipped.load();
    LedgerAdd(economy, pastStockpile.Bytes(), 1);
    LedgerRemove(economy, negative.Bytes(), 1);
    LedgerConvert(nullptr, &table, pastConversion.Bytes(), -1);
    if (nativeLedgerCalls != 1 || resourceledger::skipped != before + 3 || balance != 19)
        return false;

    LedgerAdd(economy, valid.Bytes(), 1);
    LedgerRemove(economy, valid.Bytes(), 1);
    LedgerConvert(nullptr, &table, valid.Bytes(), -1);
    return nativeLedgerCalls == 4;
}
}

// Fail the second half of a picker pair after its weight hook is live.
bool TestGovernorInstall(const locate::Image& image) {
    std::string error;
    if (!locate::LocateBuildPlan(image, g_ai, error) || !locate::LocatePlanSkip(image, g_ai, error) ||
        !locate::LocatePlanMultiBuild(image, g_ai, error))
        return false;
    auto failPicker = [](hooks::Kind kind, uint8_t* target, size_t size, const uint8_t* expected, void* head,
                         void* original, void** aux, void* ctx) -> void* {
        if (target == g_gov.perkPickCall)
            return nullptr;
        return HookInstallTarget(kind, target, size, expected, head, original, aux, ctx);
    };
    g_hooks.SetBackend({failPicker, &HookSetHead, &HookRemoveTarget, nullptr, nullptr});
    g_hooks.BeginBatch();
    InstallEconomicGovernor(image, true, true);
    bool failed = !g_hooks.CommitBatch();
    g_hooks.SetBackend({&HookInstallTarget, &HookSetHead, &HookRemoveTarget, &HookBackendLog, nullptr});
    if (!failed || g_planMulti || locate::PatchedBy(g_ai.planMultiBuildJump, 2) ||
        locate::PatchedBy(g_ai.planStopJump, 6))
        return false;
    for (auto call : {g_gov.techWeightCall, g_gov.perkWeightCall, g_gov.perkPickCall, g_gov.planetaryAscensionCall,
                      g_ai.planClearCall, g_ai.planCheckCall})
        if (!call || g_hooks.ChainLength(call) || locate::PatchedBy(call, 5))
            return false;
    g_hooks.BeginBatch();
    InstallEconomicGovernor(image, true, true);
    return g_hooks.CommitBatch() && g_planMulti && locate::PatchedBy(g_ai.planStopJump, 6) &&
           g_hooks.ChainLength(g_gov.perkWeightCall) == 1 && g_hooks.ChainLength(g_gov.perkPickCall) == 1;
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2)
        return 2;
    auto game = gameversion::Read(argv[1]);
    const bool is462 = !strcmp(game.hash, "acacab222b23eac42b350ce6f0eb951b036cde3c6f282625dee33b2b3e710f38") ||
                       !strcmp(game.hash, "290774e81ee6fbec7e10c161acce19e78caeedbce48fe3b06e4f0fdbb78727bd");
    const bool is461 = is462 ||
                       !strcmp(game.hash, "9b78ebc26d2a11e08a9d19bd158cae23e3b01797eb96505c775311f375948c8f") ||
                       !strcmp(game.hash, "2ba71a3d136941267fc15bbb62ec0269e7eb1dab27ad618398ffd3ccbad0f083");
    const bool borealis =
        is461 || !strcmp(game.hash, "6b23d65a93d2a96b1544fed649d1f383a23e84dbe31082ee25897ab4cef0971c") ||
        !strcmp(game.hash, "a33b4fada490395abf20541b0aaf751c81cc5aa73173d34b1e18b54c7dddce71");
    HMODULE self = GetModuleHandleW(nullptr);
    const char* options[] = {
        "resource_amount_rounding",     "fixed_point_conversion",      "fleet_power_arithmetic",
        "resource_multiplication",      "stockpile_arithmetic",        "military_power_display",
        "diplomatic_weight_arithmetic", "fleet_stat_arithmetic",       "income_forecast_arithmetic",
        "income_target_arithmetic",     "income_production_arithmetic", "ship_regen_overflow",
        "script_math_remainder"}; // the last from an older ini: it is in [bugfixes] now
    auto ini = IniPath(self);
    for (auto option : options)
        if (!WritePrivateProfileStringA("numeric_fixes", option, "1", ini.c_str()))
            return 2;
    if (!WritePrivateProfileStringA("speed", "fast_file_lookups", "1", ini.c_str()) ||
        !WritePrivateProfileStringA("speed", "batch_sidebar_layout", "1", ini.c_str()))
        return 2;
    // Both branches get exercised in the Steam/GOG matrix. Each runs in a fresh test process.
    const bool verify = wcsstr(argv[1], L"_gog.exe") != nullptr;
    for (auto key : {"fast_modifier_merge", "fast_trigger_dispatch", "fast_combat_targets",
                     "combat_controller_cache", "fast_bypass_lookup", "fast_integer_division",
                     "fast_numeric_ship_modifiers", "component_damage_cache", "ship_power_cache",
                     "ai_fleet_hull_cache", "fast_neutral_arithmetic"}) {
        // Remove the hull key to exercise the runtime default for existing INIs.
        const char* value = !strcmp(key, "ai_fleet_hull_cache") ? nullptr : "1";
        if (!WritePrivateProfileStringA("speed", key, value, ini.c_str()) ||
            !WritePrivateProfileStringA("speed", (std::string(key) + "_verify").c_str(), verify ? "1" : "0", ini.c_str()))
            return 2;
    }
    // [bugfixes]: on when missing, the old section's value while it has none of its own.
    WritePrivateProfileStringA("numeric_fixes", "test_old_off", "0", ini.c_str());
    WritePrivateProfileStringA("numeric_fixes", "test_new_off", "1", ini.c_str());
    WritePrivateProfileStringA("bugfixes", "test_new_off", "0", ini.c_str());
    WritePrivateProfileStringA("numeric_fixes", "test_new_on", "0", ini.c_str());
    WritePrivateProfileStringA("bugfixes", "test_new_on", "1", ini.c_str());
    ReloadIni(self);
    auto mod = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!mod)
        return 2;
    auto mapped = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(mod) & ~uintptr_t(3));
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(mapped);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(mapped + dos->e_lfanew);
    // IMAGE_RESOURCE mappings are read-only file views. Install into a private image copy,
    // so protection changes work and no game executable on disk can be modified.
    auto base = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, nt->OptionalHeader.SizeOfImage, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!base)
        return 2;
    memcpy(base, mapped, nt->OptionalHeader.SizeOfHeaders);
    auto section = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i)
        memcpy(base + section[i].VirtualAddress, mapped + section[i].VirtualAddress, section[i].Misc.VirtualSize);
    g_base = reinterpret_cast<uintptr_t>(base);
    auto image = locate::Describe(base);
    auto* boundedConversion = borealis ? fixedpointoverflow::LocateBoundedConversion(image) : nullptr;
    std::string roundingError;
    auto* rounding = resourceoverflow::Locate(image, roundingError);
    uint8_t rounded[resourceoverflow::kSize];
    bool expectRounding = rounding && resourceoverflow::Prepare(rounding, rounded);
    InitializeCriticalSection(&g_logLock);
    g_log = stdout;
    numericspeed::Install(self);
    InstallModifierMerge(self, image);
    InstallTriggerDispatch(self, image);
    std::string tickError;
    if (!locate::LocateTicks(image, g_bench, tickError))
        return 2;
    g_hooks.BeginBatch();
    InstallAiFixes(self, image); // hull cache alone, without changing AI scheduling or random streams
    combatwork_runtime::Install(self, image);
    const bool combatInstalled = g_hooks.CommitBatch();
    InstallIncomeProduction(self, image);
    InstallIncomeArithmetic(self, image);
    InstallIncomeTarget(self, image);
    InstallResourceLedger(self, image);
    InstallResourceRounding(self, image);
    InstallDiplomacyArithmetic(self, image);
    InstallDiplomaticDisplay(self, image);
    InstallFixedPointConversion(self, image);
    InstallFleetStats(self, image);
    InstallFleetPowerArithmetic(self, image);
    InstallResourceMultiplication(self, image);
    InstallNumericDisplay(self, image);
    InstallCountryTotals(self, image);
    InstallDiplomaticVotes(self, image);
    InstallFederationSums(self, image);
    InstallDiplomaticScores(self, image);
    InstallShipFormula(self, image);
    InstallDesignCache(self, image);
    InstallShipDamage(self, image);
    InstallShipStats(self, image);
    InstallComponentDamage(self, image);
    InstallForecastArithmetic(self, image);
    InstallScriptMath(self, image);
    InstallDistrictGuard(self, image);
    InstallFileLookups(self);
    int failures = 0;
    auto check = [&](bool valid, const char* name) {
        if (!valid) {
            ++failures;
            printf("FAIL installed %s\n", name);
        }
    };
    check(BugFix(self, "test_missing", "test", "numeric_fixes") && BugFix(self, "test_missing", "test") &&
              !BugFix(self, "test_old_off", "test", "numeric_fixes") &&
              !BugFix(self, "test_new_off", "test", "numeric_fixes") &&
              BugFix(self, "test_new_on", "test", "numeric_fixes"),
          "[bugfixes] defaults and older inis");
    check(numeric::integerDivision.Active() && (numeric::integerDivision.verify != nullptr) == verify,
          "fast_integer_division configuration");
    check(shipstats::numericModifiers.Active() && (shipstats::numericModifiers.verify != nullptr) == verify &&
              shipstats::useAvx2 == (IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) != 0),
          "fast_numeric_ship_modifiers configuration");
    for (auto& setting : numericspeed::reuse)
        check(setting.path.Active() && (setting.path.verify != nullptr) == verify, setting.key);
    check(g_origAiUpdate && !g_aiSchedule && !g_aiRandomCheck, "AI update hook for hull reuse alone");
    check(TestPlanningScope(), "nested planning scope and cleanup");
    check(g_mergeNative && g_mergeVerify == verify &&
              reinterpret_cast<uint8_t*>(g_mergeNative) == g_merge.layout.addEntry &&
              locate::RelTarget(g_merge.call + 1, g_merge.call + 5) != g_merge.layout.addEntry,
          "unscaled modifier merge redirect");
    auto* trigger = verify ? g_dispatch.evaluate : g_dispatch.andFn;
    check(g_triggerNative && g_dispatchVerify == verify && trigger[0] == 0xff && trigger[1] == 0x25 &&
              At<uintptr_t>(trigger, 6) == reinterpret_cast<uintptr_t>(verify ? &TriggerVerifyHook : &TriggerAndHook),
          "trigger dispatch jump");
    check(g_ledgerOriginalAdd && g_ledgerOriginalRemove && g_ledgerOriginalConvert, "single stockpile hooks");
    {
        using namespace combatwork_runtime;
        check(combatInstalled && nativeParallel && targetStats.verify == verify &&
                  combatwork::Callee(targets.parallelCall) != reinterpret_cast<uint8_t*>(nativeParallel),
              "combat targeting loop");
        check(nativeBuild && nativeSettings && controllerStats.verify == verify &&
                  combatwork::Callee(controllers.buildCall) != reinterpret_cast<uint8_t*>(nativeBuild) &&
                  combatwork::Callee(controllers.settingsCall) != reinterpret_cast<uint8_t*>(nativeSettings),
              "target controller scope and settings");
        check(nativeSearch && nativeContains[0] && nativeContains[0] == nativeContains[1] && bypassStats.verify == verify,
              "bypass search and both endpoints");
    }
    check(expectRounding && memcmp(rounding, rounded, sizeof(rounded)) == 0, "whole-unit rounding");
    check(g_fixedConversionInstalled == !borealis, "fixed-point prerequisite");
    if (borealis)
        check(boundedConversion &&
                  locate::MatchAt(boundedConversion, locate::Parse(numericpatterns::kBoundedBinaryToDecimal460)),
              "bounded native fixed-point conversion retained");
    check(g_incomeArithmeticInstalled && g_originalIncomeCalculation, "exact income target");
    check(!g_incomeOn, "legacy shortcut superseded by exact income target");
    auto hooks = [&](bool enabled, const char* name, auto... originals) {
        check(((bool(originals) == enabled) && ...), name);
    };
    hooks(true, "fleet points", g_originalHull[0], g_originalHull[1], g_originalPoints[0], g_originalPoints[1]);
    hooks(true, "fleet power", g_originalFleetPower, g_originalHealthPower);
    check(!g_fleetPowerIncomplete && !g_fleetStatsIncomplete, "complete fleet groups");
    check(g_originalResourceMultiply != nullptr, "resource multiplication");
    check(g_originalMilitaryFormat != nullptr, "military formatter");
    auto blocks = [&](numericpatch::Block* begin, size_t n, bool enabled = true) {
        for (size_t i = 0; i < n; ++i)
            check((begin[i].at && begin[i].at[0] == 0xe9) == enabled, "arithmetic entry jump");
    };
    blocks(g_resourceLedger.batches, 2);
    check(g_diplomacyArithmeticInstalled && g_diplomacyOverflow.blockCount == (borealis ? 34 : 35),
          "complete diplomatic arithmetic group");
    blocks(g_diplomacyOverflow.blocks, g_diplomacyOverflow.blockCount);
    blocks(g_numericDisplay.rounds, 8);
    blocks(g_countryTotals.blocks, 3);
    blocks(g_forecastOverflow.blocks, 3);
    blocks(g_diploScores.blocks, diploscores::kBlockCount);
    blocks(g_diploVotes.blocks, 7);
    blocks(g_federationSums.blocks, federationsums::kCount);
    blocks(g_diploDisplay.blocks, diplodisplay::kCount);
    check(g_incomeProduction.producers.count == (borealis ? 121 : 116), "all income atomic additions");
    blocks(g_incomeProduction.producers.blocks.data(), g_incomeProduction.producers.count);
    blocks(g_incomeProduction.boundaries, 6);
    check(g_incomeProduction.tables.countryReset == is461, "4.6.1 country reset layout");
    if (is461) {
        const auto& production = g_incomeProduction;
        const auto* tables = production.tables.roots[0];
        const auto* budget = production.tables.roots[1];
        // 4.6.2's budget pass saves one more register: its reset call and dispatch sit later.
        check(tables && budget && production.boundaries[0].at == tables + 0xed &&
                  production.boundaries[1].at == budget + (is462 ? 0xfb : 0xec) &&
                  tables[0x5f] == 0xe8 && budget[is462 ? 0x6c : 0x66] == 0xe8,
              "4.6.1 income hooks run after native country reset");
    }
    for (auto original : g_incomeProduction.originals)
        hooks(true, "income production boundaries", original);
    blocks(&g_shipFormula.block, 1);
    hooks(true, "ship maximum stats", g_shipStats.originals[0], g_shipStats.originals[1], g_shipStats.originals[2]);
    blocks(g_componentMath.blocks, 2);
    hooks(true, "ship damage and helpers", g_shipDamage.originals[0], g_shipDamage.originals[1],
          g_shipDamage.originals[2]);
    for (int i = 0; i < 4; ++i)
        hooks(true, "design cache entry hooks", g_designCache.originals[i]);
    hooks(true, "design cache helpers", g_designCache.originals[5], g_designCache.originals[6]);
    blocks(g_designCache.blocks, 6);
    check(g_scriptMathInstalled && g_scriptMathAt && g_scriptMathAt[0] == 0xFF && g_scriptMathAt[1] == 0x25,
          "script math remainder jump");
    check(g_districtGuardInstalled && g_districtGuardAt && g_districtGuardAt[0] == 0xFF && g_districtGuardAt[1] == 0x25,
          "remove_all_districts guard jump");
    check(g_filesOn && g_origCreateFileW && g_origGetAttributes, "file lookup import hooks");
    if (!borealis)
        check(TestSidebarLayout(self, image), "4.5.x left sidebar batch and final layout dispatch");
    g_log = nullptr; // The injected picker failure logs an expected error.
    check(TestGovernorInstall(image), "governor rollback and retry");
    g_log = stdout;
    check(FinalizeExecutableMemory() && !g_execBlocks.empty(), "finalize executable stub blocks");
    for (const ExecBlock& block : g_execBlocks) {
        MEMORY_BASIC_INFORMATION mbi{};
        check(VirtualQuery(block.base, &mbi, sizeof(mbi)) && mbi.Protect == PAGE_EXECUTE_READ,
              "stub block locked PAGE_EXECUTE_READ");
    }
    if (!TestLedgerFallback()) {
        ++failures;
        puts("FAIL native stockpile fallback must check resource slots after an arithmetic fault");
    }
    g_log = nullptr;
    combatcheck::Run(check);
    DeleteCriticalSection(&g_logLock);
    VirtualFree(base, 0, MEM_RELEASE);
    FreeLibrary(mod);
    printf("combined installation: %d failures\n", failures);
    return failures ? 1 : 0;
}
