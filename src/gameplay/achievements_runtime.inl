// [achievements] allow_modded=1: achievements can be earned with a modified checksum.
//
// At start-up the game compares its files' checksum with the vanilla one and keeps the answer in
// the achievement manager; a mod that changes game files, or a stellaris-engine-fixes setting in the
// multiplayer checksum, makes it "modified" and no achievement can be earned. With this on, the
// manager is told "unmodified" (achievements_patterns.h). The checksum itself is untouched: the main
// menu's version tooltip still says it is modified, and multiplayer still compares the real one. The
// game's other conditions stay: single player, a save not marked as cheated (console commands), and
// whatever an achievement asks for itself (Victorious: Ironman). It changes no game results, so it is
// not part of the multiplayer checksum.

void InstallAchievements(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "achievements", "allow_modded", false)) {
        Log(LogLevel::Info, "achievements", "the game's own (allow_modded=0)");
        return;
    }
    std::string error;
    uint8_t* setz = achievements::LocateChecksumFlag(img, error);
    if (!setz) {
        Log(LogLevel::Error, "achievements", "%s; achievements stay the game's", error.c_str());
        return;
    }
    if (memcmp(setz, achievements::kSetzBytes, sizeof(achievements::kSetzBytes)) != 0 ||
        !WriteCode(setz, achievements::kAlwaysBytes, sizeof(achievements::kAlwaysBytes))) {
        Log(LogLevel::Error, "achievements", "could not patch the checksum flag at +%llX; achievements stay the game's",
            Rva(setz));
        return;
    }
    Log(LogLevel::Info, "achievements", "allowed with a modified checksum (flag at +%llX)", Rva(setz));
}
