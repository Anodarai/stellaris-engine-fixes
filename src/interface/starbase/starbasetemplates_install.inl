void StarbaseReloadCb(uint8_t* view, bool reloaded, void*) {
    AddStarbaseControls(view, reloaded);
}

void StarbaseFrameCb(uint8_t*, void*) {
    StarbaseTemplateFrame();
}

void InstallStarbaseTemplates(HMODULE self, const locate::Image& image) {
    const bool wantTemplates = IniOnLogged(self, "interface", "starbase_templates", true, "starbase_templates");
    const bool wantAutoUpgrade = IniOnLogged(self, "interface", "starbase_autoupgrade", true, "starbase_autoupgrade");
    const bool wantReinforce = IniOnLogged(self, "interface", "shipyard_reinforce_toggle", true, "shipyard_reinforce");
    g_starbaseTemplatesOn = false;
    g_starbaseReserveOn = false;
    g_autoUpgradeOn = false;
    g_reinforceOn = false;
    if (!wantTemplates && !wantAutoUpgrade && !wantReinforce)
        return;

    const char* logComponent = wantTemplates     ? "starbase_templates"
                               : wantAutoUpgrade ? "starbase_autoupgrade"
                                                 : "shipyard_reinforce";
    if (!g_storeOn || !SaveHubReady() || !g_origZipAndWrite || !FrameHubReady() ||
        !EnsureGuiReloadHub(image)) {
        Log(LogLevel::Warn, logComponent, "required storage, frame or GUI hooks unavailable; disabled");
        return;
    }
    std::string error;
    auto& reader = g_starbaseTemplateReader;
    if (!EnsureGuiWidgets(image, error) || !EnsureGameSelection(image, error) ||
        !starbasetemplates::LocateConstruction(image, reader.construction, error) ||
        !starbasetemplates::LocateState(image, reader.fields, error)) {
        Log(LogLevel::Warn, logComponent, "%s; disabled", error.c_str());
        return;
    }
    auto* update = locate::FindOne(image, "starbase view update", starbasetemplates::kViewUpdate, error);
    if (!update) {
        Log(LogLevel::Warn, logComponent, "%s; disabled", error.c_str());
        return;
    }
    // Two stack stores and three pushes, with no relative operands (14 bytes).
    g_starbaseViewUpdate = reinterpret_cast<void (*)(uint8_t*)>(
        InstallJumpHook(update, 14, reinterpret_cast<void*>(&StarbaseViewUpdateHook)));
    if (!g_starbaseViewUpdate) {
        Log(LogLevel::Warn, logComponent, "could not hook view refresh; disabled");
        return;
    }

    // Button alpha/modulation: used by defense platform auto-upgrade and optionally by template row tinting.
    if (wantAutoUpgrade || wantTemplates) {
        std::string colorError;
        g_buttonSetAlpha =
            locate::FindOne(image, "CButtonStandard::SetAlpha", starbasetemplates::kButtonSetAlpha, colorError);
        g_buttonSetModulate = g_buttonSetAlpha
                                  ? locate::FindOne(image, "CButtonStandard::SetModulateColor",
                                                    starbasetemplates::kButtonSetModulate, colorError)
                                  : nullptr;
    }

    // 1. Starbase templates (side-panel template manager, staged construction, waystations).
    if (wantTemplates) {
        std::string tplError;
        // The template editor's slot counts and names. Without them it still works: slots come
        // from "+ slot" and from what templates already hold, names from the keys.
        {
            std::string editorError;
            reader.editorLocated = starbasetemplates::LocateEditor(image, reader.fields, reader.editor, editorError);
            reader.gameFree = reinterpret_cast<void (*)(void*)>(g_str.gameFree);
            if (!reader.editorLocated)
                Log(LogLevel::Warn, "starbase_templates", "%s; the template editor can't read slot counts",
                    editorError.c_str());
            else if (!reader.editor.componentName || !reader.gameFree)
                Log(LogLevel::Warn, "starbase_templates",
                    "module and building names not found; the template editor shows keys");
            if (reader.editorLocated && !reader.editor.componentType)
                Log(LogLevel::Warn, "starbase_templates",
                    "starbase_type not found; the template editor lists every module and building for every kind");
        }
        // Minimum stockpile reserve: exact order cost and country stockpiles/caps. Optional.
        {
            std::string reserveError;
            reader.reserveLocated =
                starbasetemplates::LocateReserve(image, reader.construction, reader.reserve, reserveError);
            g_starbaseReserveOn = reader.reserveLocated;
            if (!reader.reserveLocated)
                Log(LogLevel::Warn, "starbase_templates", "%s; stockpile reserve unavailable", reserveError.c_str());
        }
        g_starbaseIsDesignable = locate::FindOne(image, "designable starbase", starbasetemplates::kIsDesignable, tplError);
        // The management panel lives in the native starbase side view. The patterns carry the
        // side view's field offsets literally, so a layout change fails here rather than at run time.
        g_sideShowForSlot = reinterpret_cast<void (*)(uint8_t*, uint8_t, int)>(
            locate::FindOne(image, "CStarbaseSideView::ShowForSlot", starbasetemplates::kSideShowForSlot, tplError));
        g_sideHide = reinterpret_cast<void (*)(uint8_t*)>(
            locate::FindOne(image, "CStarbaseSideView::Hide", starbasetemplates::kSideHide, tplError));
        const bool sideClearOk =
            locate::FindOne(image, "starbase side view layout", starbasetemplates::kSideClear, tplError) != nullptr;
        if (!g_starbaseIsDesignable || !g_sideShowForSlot || !g_sideHide || !g_guiTextChange || !sideClearOk) {
            Log(LogLevel::Warn, "starbase_templates", "%s; disabled",
                tplError.empty() ? "CInstantTextBox::ChangeString: not found" : tplError.c_str());
        } else if (!EnsureGuiTextDialog(image, tplError)) {
            Log(LogLevel::Warn, "starbase_templates", "%s; disabled", tplError.c_str());
        } else {
            if (!g_guiButtonMoveTo || !g_guiWindowGetSize)
                Log(LogLevel::Warn, "starbase_templates",
                    "button placement or window size unavailable; buttons use the GUI file's placement");
            // Icons on the template panel's rows and on the Templates button: optional.
            {
                std::string icons = "button placement unavailable";
                if (!g_guiButtonMoveTo || !starbasetemplates::LocateIcons(image, g_starbaseIcons, icons)) {
                    g_starbaseIcons = {};
                    Log(LogLevel::Warn, "starbase_templates", "%s; no icons in the template panel", icons.c_str());
                }
            }
            // Waystations have their own view. Without its refresh they get no Templates button; the
            // other kinds are unaffected. The first 15 bytes are three stack stores.
            {
                std::string waystationError;
                auto* waystation = locate::FindOne(image, "waystation view update",
                                                   starbasetemplates::kWaystationViewUpdate, waystationError);
                if (waystation && reinterpret_cast<uint8_t**>(locate::RelTarget(waystation + 42, waystation + 46)) !=
                                      reader.selection.starbaseDatabase) {
                    waystation = nullptr;
                    waystationError = "waystation view cross-check failed";
                }
                if (waystation)
                    g_waystationViewUpdate = reinterpret_cast<void (*)(uint8_t*)>(
                        InstallJumpHook(waystation, starbasetemplates::kWaystationViewUpdateStolen,
                                        reinterpret_cast<void*>(&WaystationViewUpdateHook)));
                if (!g_waystationViewUpdate)
                    Log(LogLevel::Warn, "starbase_templates", "%s; no Templates button in the waystation view",
                        waystation ? "could not hook the waystation view refresh" : waystationError.c_str());
            }
            std::lock_guard<std::mutex> storeLock(g_storeLock);
            const auto& global = StoreFor(pdxstore::Which::Global);
            std::lock_guard<std::mutex> lock(g_starbaseTemplateLock);
            const auto* payload = global.Get(kStarbaseLibraryKey);
            if (payload && !g_starbaseGlobalLibrary.Deserialize(*payload, true)) {
                Log(LogLevel::Error, "starbase_templates",
                    "invalid template library; disabled to preserve stored data");
            } else {
                RebuildStarbaseLibrary();
                g_starbaseTemplatesOn = true;
            }
        }
    }

    // 2. Defense platform auto-upgrade: the defenses tab's own Upgrade command, run monthly.
    if (wantAutoUpgrade) {
        std::string auError;
        if (!g_bench.gameState)
            Log(LogLevel::Warn, "starbase_autoupgrade", "the game date wasn't found (see the ticks line); off");
        else if (!g_buttonSetModulate || !g_guiButtonMoveTo)
            Log(LogLevel::Warn, "starbase_autoupgrade", "%s; off",
                g_guiButtonMoveTo ? "button color modulation unavailable" : "button placement unavailable");
        else if (!starbasetemplates::LocatePlatformUpgrade(image, reader.selection, reader.construction,
                                                           g_platformUpgrade, auError))
            Log(LogLevel::Warn, "starbase_autoupgrade", "%s; off", auError.c_str());
        else
            g_autoUpgradeOn = true;
    }

    // 3. Shipyard checkbox: a hook on the game's choice of shipyards for reinforcements.
    if (wantReinforce) {
        std::string reinforceError;
        if (!g_guiTextChange) {
            Log(LogLevel::Warn, "shipyard_reinforce", "CInstantTextBox::ChangeString unavailable; off");
        } else if (!shipyardreinforce::Locate(image, reader.construction.mainQueue, g_reinforce, reinforceError)) {
            Log(LogLevel::Warn, "shipyard_reinforce", "%s; off", reinforceError.c_str());
        } else {
            g_calcBuildLocations = reinterpret_cast<CalcBuildLocationsFn>(
                InstallJumpHook(g_reinforce.calcBuildLocations, shipyardreinforce::kCalcBuildLocationsStolen,
                                reinterpret_cast<void*>(&CalcBuildLocationsHook)));
            if (g_calcBuildLocations)
                g_reinforceOn = true;
            else
                Log(LogLevel::Warn, "shipyard_reinforce", "could not hook the reinforcement shipyard choice; off");
        }
    }

    if (g_starbaseTemplatesOn || g_autoUpgradeOn || g_reinforceOn) {
        g_hubs.SubscribeGuiReload("starbase_templates", &StarbaseReloadCb, nullptr, 10);
        g_hubs.SubscribeFrame("starbase_templates", &StarbaseFrameCb);
    }

    if (g_starbaseTemplatesOn) {
        Log(LogLevel::Info, "starbase_templates",
            "installed single-player Templates button, side-panel template manager and staged construction%s%s%s",
            g_starbaseReserveOn ? "; stockpile reserve" : "",
            g_autoUpgradeOn ? "; defense platform auto-upgrade" : "",
            g_reinforceOn ? "; shipyard reinforcement checkbox" : "");
    } else {
        if (g_autoUpgradeOn)
            Log(LogLevel::Info, "starbase_autoupgrade", "installed single-player defense platform auto-upgrade");
        if (g_reinforceOn)
            Log(LogLevel::Info, "shipyard_reinforce", "installed single-player shipyard reinforcement checkbox");
    }
}
