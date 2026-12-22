// View navigation ([interface] view_navigation; uinavigation_runtime.h) and the hook on
// CGuiView::Reload that attaches its buttons. The same hook attaches the starbase and ship
// designer controls, so it is installed whenever any of those features is on.
//
// dllmain.cpp includes this file inside its anonymous namespace, after starbasetemplates_runtime.inl
// and shipdesignlibrary_runtime.inl; the hook's state is at the end of interface_runtime.inl.

void SortNavigationMilitaryFleets(std::vector<uint32_t>& ids) {
    if (g_fleetMode == fleetsort::Mode::Vanilla || g_fleetFailed || g_inFleetPass || !g_fleet.fleetGroupVtblSlot ||
        *g_fleet.fleetGroupVtblSlot != reinterpret_cast<uintptr_t>(&FleetGroupUpdateHook))
        return;
    g_fleetPassMode = g_fleetMode;
    auto sorted = ids;
    g_fleetKeys.clear();
    std::stable_sort(sorted.begin(), sorted.end(), FleetLess);
    g_fleetKeys.clear();
    if (!g_fleetFailed)
        ids.swap(sorted);
}

bool SortNavigationMegastructures(const std::vector<uint8_t*>& shown, std::vector<uint8_t*>& sorted) {
    return !g_megaFailed && g_mega.groupVtblSlot &&
           *g_mega.groupVtblSlot == reinterpret_cast<uintptr_t>(&MegaGroupUpdateHook) &&
           SortMegastructures(shown, sorted);
}

bool __fastcall GuiReloadHubHook(uint8_t* view) {
    const bool result = g_origNavigationReload(view);
    g_hubs.DispatchGuiReload(view, result);
    return result;
}

bool EnsureGuiReloadHub(const locate::Image& image, std::string* errorOut = nullptr) {
    if (g_guiReloadHubStaged || g_origNavigationReload != nullptr)
        return true;
    std::string error;
    if (!g_navigation.locations.reload && !uinavigation::Locate(image, g_navigation.locations, error)) {
        if (errorOut)
            *errorOut = error;
        return false;
    }
    // Two stack stores, push rdi and sub rsp,20h. No relative operands.
    constexpr size_t stolen = 15;
    if (!RegisterJumpHook("gui_reload", g_navigation.locations.reload, stolen,
                          reinterpret_cast<void*>(&GuiReloadHubHook),
                          reinterpret_cast<void**>(&g_origNavigationReload), hooks::Role::Around)) {
        if (errorOut)
            *errorOut = "could not hook CGuiView::Reload";
        return false;
    }
    g_guiReloadHubStaged = true;
    return true;
}

void ViewNavigationReloadCb(uint8_t* view, bool result, void*) {
    if (result && !g_navigation.disabled) {
        if (!uinavigation::AddControls(g_navigation, view, g_navigationControls))
            Log(LogLevel::Warn, "view_navigation", "could not attach navigation buttons to a view");
    }
}

void InstallViewNavigation(HMODULE self, const locate::Image& image) {
    const bool navigation = IniOnLogged(self, "interface", "view_navigation", true, "view_navigation");
    g_navigation.disabled = !navigation;
    if (!navigation)
        return;

    std::string error;
    if (!EnsureGuiReloadHub(image, &error)) {
        Log(LogLevel::Warn, "view_navigation", "%s", error.c_str());
        return;
    }
    if (!g_fleet.fleetDb || !g_mega.megaDb) {
        Log(LogLevel::Warn, "view_navigation", "could not locate the fleet and megastructure databases");
        g_navigation.disabled = true;
        return;
    }
    g_navigation.fleet = [](uint32_t id) { return ResolveRef(*g_fleet.fleetDb, id, g_fleet.fleetIdOffset); };
    g_navigation.mega = [](uint32_t id) { return ResolveRef(*g_mega.megaDb, id, g_mega.megaIdOffset); };
    g_navigation.fleetId = g_fleet.fleetIdOffset;
    g_navigation.megaId = g_mega.megaIdOffset;
    g_navigation.sortMilitary = SortNavigationMilitaryFleets;
    g_navigation.sortMegas = SortNavigationMegastructures;
    g_hubs.SubscribeGuiReload("view_navigation", &ViewNavigationReloadCb, nullptr, 20);
    Log(LogLevel::Info, "view_navigation",
        "installed next/previous controls for fleets, space combat, megastructures and Diplomacy");
}
