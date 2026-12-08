// Install the real UI/template hooks into relocated private copies. No game code runs.
#define SEF_PROXY_WINMM
#include "../src/dllmain.cpp"

namespace {
struct InstallCase {
    const char* name;
    bool otherUi;
    bool templates;
    bool autoUpgrade;
    bool reinforce;
    bool designLib;
};
} // namespace

int main(int argc, char** argv) {
    if (argc != 2)
        return 2;
    auto mod = LoadLibraryExA(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!mod)
        return 2;
    auto* mapped = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(mod) & ~uintptr_t(3));
    const auto* sourceNt =
        reinterpret_cast<IMAGE_NT_HEADERS64*>(mapped + reinterpret_cast<IMAGE_DOS_HEADER*>(mapped)->e_lfanew);
    const auto self = GetModuleHandleW(nullptr);
    const auto ini = IniPath(self);
    int failures = 0;
    InitializeCriticalSection(&g_logLock);
    g_log = stdout;

    const InstallCase cases[] = {
        {"all features, other UI off", false, true, true, true, true},
        {"all features, other UI on", true, true, true, true, true},
        {"ship design library without starbase_templates", false, false, false, false, true},
        {"auto-upgrade + reinforce without starbase_templates", false, false, true, true, false},
    };

    for (const InstallCase& tc : cases) {
        auto* base = static_cast<uint8_t*>(
            VirtualAlloc(nullptr, sourceNt->OptionalHeader.SizeOfImage, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!base)
            return 2;
        memcpy(base, mapped, sourceNt->OptionalHeader.SizeOfHeaders);
        const auto* section = IMAGE_FIRST_SECTION(sourceNt);
        for (unsigned i = 0; i < sourceNt->FileHeader.NumberOfSections; ++i)
            memcpy(base + section[i].VirtualAddress, mapped + section[i].VirtualAddress, section[i].Misc.VirtualSize);
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const auto delta = reinterpret_cast<uintptr_t>(base) - nt->OptionalHeader.ImageBase;
        const auto& reloc = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
        size_t offset = 0;
        while (offset < reloc.Size) {
            auto* block = reinterpret_cast<IMAGE_BASE_RELOCATION*>(base + reloc.VirtualAddress + offset);
            if (block->SizeOfBlock < sizeof(*block) || block->SizeOfBlock > reloc.Size - offset)
                return 2;
            auto* entries = reinterpret_cast<uint16_t*>(block + 1);
            for (size_t j = 0; j < (block->SizeOfBlock - sizeof(*block)) / 2; ++j)
                if ((entries[j] >> 12) == IMAGE_REL_BASED_DIR64)
                    *reinterpret_cast<uintptr_t*>(base + block->VirtualAddress + (entries[j] & 0xfff)) += delta;
            offset += block->SizeOfBlock;
        }
        nt->OptionalHeader.ImageBase = reinterpret_cast<uintptr_t>(base);
        g_base = reinterpret_cast<uintptr_t>(base);
        const auto image = locate::Describe(base);
        for (auto key : {"view_navigation", "trade_amount_entry", "planet_queue_first"})
            if (!WritePrivateProfileStringA("interface", key, tc.otherUi ? "1" : "0", ini.c_str()))
                return 2;
        if (!WritePrivateProfileStringA("interface", "starbase_templates", tc.templates ? "1" : "0", ini.c_str()) ||
            !WritePrivateProfileStringA("interface", "starbase_autoupgrade", tc.autoUpgrade ? "1" : "0", ini.c_str()) ||
            !WritePrivateProfileStringA("interface", "shipyard_reinforce_toggle", tc.reinforce ? "1" : "0",
                                        ini.c_str()) ||
            !WritePrivateProfileStringA("interface", "ship_design_library", tc.designLib ? "1" : "0", ini.c_str()))
            return 2;
        ReloadIni(self);

        ResetGuiHelpers();
        g_navigation = {};
        g_origNavigationReload = nullptr;
        g_tradeUi = {};
        g_tradeControls = {};
        g_tradeControlsReady = false;
        g_starbaseTemplatesOn = false;
        g_starbaseReserveOn = false;
        g_autoUpgradeOn = false;
        g_reinforceOn = false;
        g_starbaseTemplateReader = {};
        g_uiPostCommand = nullptr;
        // Presence prerequisites are supplied; save callback behavior has its own runtime harness.
        g_storeOn = true;
        g_globalLoaded = true;
        g_mpStoreOn = false;
        g_origLoad = reinterpret_cast<GameStateLoadFn>(uintptr_t(1));
        g_origStartSave = reinterpret_cast<StartSaveFn>(uintptr_t(1));
        g_origZipAndWrite = reinterpret_cast<decltype(g_origZipAndWrite)>(uintptr_t(1));
        g_origCheckTick = reinterpret_cast<game::CheckTickFn>(uintptr_t(1));
        InstallViewNavigation(self, image);
        InstallTradeAmount(self, image);
        g_sideShowForSlot = nullptr;
        g_sideHide = nullptr;
        g_starbaseViewUpdate = nullptr;
        g_waystationViewUpdate = nullptr;
        g_starbaseIcons = {};
        g_buttonSetAlpha = nullptr;
        g_buttonSetModulate = nullptr;
        g_bench = {};
        g_platformUpgrade = {};
        g_reinforce = {};
        g_calcBuildLocations = nullptr;
        std::string ticksError;
        if (!locate::LocateTicks(image, g_bench, ticksError)) {
            printf("ticks: %s\n", ticksError.c_str());
            return 2;
        }
        InstallStarbaseTemplates(self, image);
        g_designLibOn = false;
        g_designLib = {};
        g_designLibrary.clear();
        g_str = {};
        std::string stringsError;
        if (!locate::LocateStrings(image, g_str, stringsError)) {
            printf("strings: %s\n", stringsError.c_str());
            return 2;
        }
        shipdesignlibrary::Locations designProbe;
        std::string designError;
        const bool designLocated = shipdesignlibrary::Locate(image, designProbe, designError);
        InstallShipDesignLibrary(self, image);
        InstallUiCommandShortcuts(self, image);
        const bool rxOk = FinalizeExecutableMemory();

        const bool expectDialog = tc.templates || (tc.designLib && designLocated);
        const bool dialogHooked =
            !expectDialog ||
            (g_guiDialogReady &&
             *g_guiDialogUi.dialogAcceptSlot == reinterpret_cast<uintptr_t>(&GuiDialogAcceptHook) &&
             *g_guiDialogUi.dialogDestroySlot == reinterpret_cast<uintptr_t>(&GuiDialogDestroyHook));
        const bool templatesOk =
            tc.templates ? (g_starbaseTemplatesOn && g_starbaseReserveOn && g_starbaseTemplateReader.reserveLocated &&
                            g_starbaseViewUpdate && g_waystationViewUpdate &&
                            g_sideShowForSlot && g_sideHide && g_guiTextChange && g_guiButtonMoveTo &&
                            g_guiWindowGetSize && g_starbaseIcons.apply)
                         : !g_starbaseTemplatesOn;
        const bool autoUpgradeOk =
            tc.autoUpgrade ? (g_autoUpgradeOn && g_starbaseViewUpdate && g_platformUpgrade.vtable) : !g_autoUpgradeOn;
        const bool reinforceOk =
            tc.reinforce ? (g_reinforceOn && g_starbaseViewUpdate && g_calcBuildLocations && g_reinforce.shipsQueueRef)
                         : !g_reinforceOn;
        const bool designOk =
            tc.designLib
                ? (designLocated ? g_designLibOn && g_designLib.loadDesign && g_designLib.popupOk && g_designLib.templates
                                 : !g_designLibOn)
                : !g_designLibOn;
        const bool valid = rxOk && g_origNavigationReload && templatesOk && autoUpgradeOk && reinforceOk &&
                           dialogHooked && designOk && (!tc.otherUi || g_uiPostCommand);
        if (tc.designLib && !designLocated)
            printf("ship design library not located on this build (%s); checked that it stays off\n",
                   designError.c_str());
        printf("%s: %s\n", tc.name, valid ? "PASS" : "FAIL");
        failures += !valid;

        g_starbaseTemplatesOn = false;
        g_starbaseReserveOn = false;
        g_autoUpgradeOn = false;
        g_reinforceOn = false;
        g_designLibOn = false;
        g_reinforce = {};
        g_calcBuildLocations = nullptr;
        // The next case's copy may land at the same address: forget this one's patches.
        ResetHooksForTest(base, base + sourceNt->OptionalHeader.SizeOfImage);
        locate::ForgetPatches(base, base + sourceNt->OptionalHeader.SizeOfImage);
        VirtualFree(base, 0, MEM_RELEASE);
    }

    for (const ExecBlock& block : g_execBlocks) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(block.base, &mbi, sizeof(mbi)) || mbi.Protect != PAGE_EXECUTE_READ) {
            printf("FAIL: stub block %p not locked PAGE_EXECUTE_READ (0x%lx)\n",
                   reinterpret_cast<void*>(block.base), mbi.Protect);
            ++failures;
        }
    }

    g_log = nullptr;
    DeleteCriticalSection(&g_logLock);
    FreeLibrary(mod);
    return failures ? 1 : 0;
}
