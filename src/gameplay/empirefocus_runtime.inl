// [gameplay] disable_empire_focus=1: empire focus cards are never achieved.
//
// Every day the game checks each empire's active focus cards against their condition_for_achievement;
// late in a game that is 0.5-2.5% of the main thread, depending on which cards empires hold, most of
// it the Improve Relations card (development_focus_130) looking at every relation's opinion
// (re/script_profile_461.md section 4).
// With this on, the check answers "not achieved" without running (empirefocus_patterns.h), so no card
// completes and no focus progress or reward is earned. Cards stay on screen and can still be
// dismissed; nothing else changes and nothing is written into saves, so turning it off again resumes
// the game's own checks on the next day. It changes the game's results: it is opt-in and, as a
// [gameplay] key, part of the multiplayer checksum.

void InstallEmpireFocus(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "gameplay", "disable_empire_focus", false)) {
        Log(LogLevel::Info, "empire_focus", "the game's own (disable_empire_focus=0)");
        return;
    }
    std::string error;
    uint8_t* call = empirefocus::LocateCardCheck(img, error);
    if (!call) {
        Log(LogLevel::Error, "empire_focus", "%s; focus cards stay the game's", error.c_str());
        return;
    }
    if (memcmp(call, empirefocus::kCallBytes, sizeof(empirefocus::kCallBytes)) != 0 ||
        !WriteCode(call, empirefocus::kNeverBytes, sizeof(empirefocus::kNeverBytes))) {
        Log(LogLevel::Error, "empire_focus", "could not patch the card check at +%llX; focus cards stay the game's",
            Rva(call));
        return;
    }
    Log(LogLevel::Info, "empire_focus", "off: focus cards are never achieved (card check at +%llX)", Rva(call));
}
