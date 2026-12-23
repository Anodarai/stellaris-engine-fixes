// The hook that puts the result-changing settings into the game's checksum (mpchecksum.h,
// re/multiplayer.md). Included by dllmain.cpp inside its anonymous namespace, after every feature's
// runtime, since it only reads the ini.

// ---- Multiplayer: result-changing settings in the game's checksum (mpchecksum.h) ----

mpchecksum::Locations g_mpChecksum;
std::string g_mpText; // names the settings that are on; never empty once the hook is in
using ChecksumFinalizeFn = void(__fastcall*)(uint8_t* checksum);
using Md5UpdateFn = void(__fastcall*)(uint8_t* md5, const unsigned char* bytes, uint32_t count);
ChecksumFinalizeFn g_origChecksumFinalize = nullptr;

// Before the game finishes a checksum of its files: the settings' text goes in after the files.
void __fastcall ChecksumFinalizeHook(uint8_t* checksum) {
    reinterpret_cast<Md5UpdateFn>(g_mpChecksum.md5Update)(checksum + g_mpChecksum.md5,
                                                          reinterpret_cast<const unsigned char*>(g_mpText.data()),
                                                          static_cast<uint32_t>(g_mpText.size()));
    Log(LogLevel::Info, "multiplayer", "the game's checksum now includes %s", g_mpText.c_str());
    g_origChecksumFinalize(checksum);
}

void InstallMpChecksum(HMODULE self, const locate::Image& img) {
    const ini::File& ini = IniFile(self);
    if (!ini.Exists())
        return; // without an ini every result-changing setting is off
    std::vector<mpchecksum::Setting> settings;
    for (const char* section : {"numeric_fixes", "ai_fixes", "galaxy", "gameplay"}) {
        if (const ini::Section* sec = ini.FindSection(section)) {
            for (const ini::Entry& entry : sec->entries)
                settings.push_back({section, entry.key, entry.rawValue});
        }
    }
    // Storage in multiplayer only works when every player has it: the host's stores are sent as chat commands.
    mpchecksum::AddScriptStorage(ini.GetInt("script_storage", "enabled", 1) != 0,
                                 ini.GetInt("script_storage", "multiplayer", 0) != 0, settings);
    // Automated fleets choose other targets with these on (fleetautomation_runtime.inl, installed first).
    mpchecksum::AddFleetAutomation(g_faScience, g_faMilitary, g_faArmy, g_faPowerPercent, g_faListsHash, settings);
    // Fixes of the game's bugs, on by default, as installed.
    mpchecksum::AddBugfix("keep_job_limits_on_load", g_jlOn, settings);
    mpchecksum::AddBugfix("total_war_shared_occupation", g_twOn, settings);
    mpchecksum::AddBugfix("script_math_remainder", g_scriptMathInstalled, settings);
    mpchecksum::AddBugfix("remove_all_districts_guard", g_districtGuardInstalled, settings);
    // The keys whose sources multiply (modifiercurve_runtime.inl, installed first).
    mpchecksum::AddModifierCurve(g_mcOn.load(), g_mcKeysHash, settings);
    // New galaxies' random empires (empirequotas_mp.inl): last, since the lobby's tab only comes when the
    // checksum differs from the game's own anyway.
    mpchecksum::AddEmpireQuotas(InstallEmpireQuotasMp(img, !mpchecksum::Fingerprint(settings).empty()), settings);
    g_mpText = mpchecksum::Fingerprint(settings);
    if (g_mpText.empty()) {
        Log(LogLevel::Info, "multiplayer",
            "no setting that changes the game's results is on; the game's checksum is its own");
        return;
    }
    if (ini.GetInt("multiplayer", "settings_in_checksum", 1) == 0) {
        Log(LogLevel::Warn, "multiplayer",
            "settings_in_checksum=0; the game's checksum is its own although these are on: %s. "
            "Players whose settings differ can join each other and may go out of sync",
            g_mpText.c_str());
        return;
    }
    std::string error;
    if (!mpchecksum::Locate(img, g_mpChecksum, error)) {
        Log(LogLevel::Error, "multiplayer", "%s; the game's checksum is its own although these are on: %s",
            error.c_str(), g_mpText.c_str());
        return;
    }
    auto tramp = InstallJumpHook(g_mpChecksum.finalize, mpchecksum::kFinalizeStolenBytes,
                                 reinterpret_cast<void*>(&ChecksumFinalizeHook));
    if (!tramp) {
        Log(LogLevel::Error, "multiplayer",
            "failed to hook CChecksum::Finalize; the game's checksum is its own although these are on: %s",
            g_mpText.c_str());
        return;
    }
    g_origChecksumFinalize = reinterpret_cast<ChecksumFinalizeFn>(tramp);
    Log(LogLevel::Info, "multiplayer",
        "Finalize +%llX, MD5::update +%llX, MD5 +0x%zx; the game's checksum will include the settings that are on",
        Rva(g_mpChecksum.finalize), Rva(g_mpChecksum.md5Update), g_mpChecksum.md5);
}
