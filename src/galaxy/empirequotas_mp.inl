// [empire_quotas] in multiplayer: every machine makes its own galaxy, so all of them must use the same
// quotas. The host sends its own to every player, itself included, as chat commands the chat never
// shows (mpstore.h has the reasons and the format), and each machine uses what those commands brought:
//   - when the lobby starts the game (CGameSetup::StartSyncPlayers, which only the host runs), before the
//     random seed and the galaxy settings, always, so a game without quotas says so too;
//   - in the lobby, after each change and after the number of players changed, so that the players'
//     Empire Quotas tab shows them.
// Commands execute in the same order everywhere, so the last quotas before the galaxy is made are the
// same on every machine. A player whose game does not take these commands would make another galaxy:
// the checksum has a marker for them (mpchecksum::AddEmpireQuotas) and keeps such a player out.
//
// Included by dllmain.cpp after scriptstorage_runtime.inl, whose session functions it uses with or
// without [script_storage] multiplayer=1, and empirequotas_runtime.inl.

namespace eqmp {

namespace eq = empirequotas;

constexpr char kPrefix[] = "@sef-quotas-1:"; // raise mpchecksum::kQuotasProtocol along with it

bool g_on = false;
mpstore::Assembler g_assembler(kPrefix);
eq::IniSettings g_received; // the host's, for the players' tab
int g_version = 0;          // rises with each change of g_received or of the session
bool g_any = false;         // received in this session
void(__fastcall* g_nextChatExecute)(void*) = nullptr;
void(__fastcall* g_nextStartSync)(void*) = nullptr;
void(__fastcall* g_nextSessionInit)(void*, void*, int, int) = nullptr;

// Whether this machine is the host of a lobby or game now. Single player has a session too, with this
// machine as its host: the game's multiplayer flag is not yet set in a lobby, so it cannot tell them apart
// here. The quotas then go to this machine alone, which does not use them (eqrt::RandomizeHook).
bool IsHost() {
    bool host = false;
    int type = 0;
    return g_on && MpReadSession(MpAnySession(), &host, &type) && host;
}

// The host's quotas to every player. Main thread.
bool Send(const eq::IniSettings& settings, const char* when) {
    uint8_t* session = MpAnySession();
    if (!g_on || !session)
        return false;
    for (const std::string& m : mpstore::MakeMessages(eq::MakeHostText(settings), kPrefix)) {
        if (!MpPostText(session, m.c_str())) {
            Log(LogLevel::Error, "empire_quotas", "multiplayer: the session refused the quotas (%s)", when);
            return false;
        }
    }
    Log(LogLevel::Info, "empire_quotas", "sent the host's quotas to every player (%s): %s, %zu", when,
        settings.enabled ? "on" : "off", settings.rules.size());
    return true;
}

void __fastcall StartSyncHook(void* setup) {
    if (IsHost())
        Send(g_eqSettings, "the game starts");
    g_nextStartSync(setup);
}

void __fastcall SessionInitHook(void* session, void* server, int basicType, int type) {
    g_assembler.Reset();
    g_received = {};
    g_any = false;
    ++g_version;
    eqrt::g_hostRules = {};
    g_nextSessionInit(session, server, basicType, type);
}

// A command of the host's executed. Whatever is wrong with it is wrong on every machine alike.
void Take(const std::string& text) {
    std::string whole, error;
    const auto result = g_assembler.Feed(text, &whole, &error);
    if (result == mpstore::Assembler::Result::Partial)
        return;
    eq::IniSettings settings;
    if (result != mpstore::Assembler::Result::Complete || !eq::ReadHostText(whole, settings)) {
        eqrt::g_hostRules = {};
        Log(LogLevel::Error, "empire_quotas", "multiplayer: could not read the host's quotas (%s); none apply",
            error.empty() ? "unknown format" : error.c_str());
        return;
    }
    std::vector<eq::Rule> rules;
    if (settings.enabled)
        ParseEmpireQuotas(settings.rules, rules);
    Log(LogLevel::Info, "empire_quotas", "took the host's quotas: %s, %zu in all, %zu apply",
        settings.enabled ? "on" : "off", settings.rules.size(), rules.size());
    eqrt::g_hostRules = {std::move(rules), settings.includePlayer};
    g_received = std::move(settings);
    g_any = true;
    ++g_version;
}

void __fastcall ChatExecuteHook(void* command) {
    char text[mpstore::kMaxMessage + 2];
    const int32_t length = MpCopyChatText(command, text, sizeof(text));
    if (length < 0 || !mpstore::IsMessage(text, strlen(text), kPrefix))
        return g_nextChatExecute(command);
    if (MpIsHostCommand(command)) // a player's chat must never replace the host's quotas
        Take(std::string(text, static_cast<size_t>((std::min)(length, static_cast<int32_t>(mpstore::kMaxMessage + 1)))));
}

} // namespace eqmp

// Sets up multiplayer when there are quotas from the ini, or a tab to make them in while other settings
// already change the checksum: a marker for the tab alone would keep players without the mod out and turn
// achievements off for everyone who never used it. True when the checksum needs the marker.
bool InstallEmpireQuotasMp(const locate::Image& img, bool otherSettings) {
    if (!g_eqOn && !g_eqTab)
        return false;
    if (!g_eqOn && !otherSettings) {
        Log(LogLevel::Info, "empire_quotas",
            "off in multiplayer, with no tab in the lobby: no setting that changes the game's results is on, and "
            "quotas would change its checksum (enabled=1 with a rule turns them on there)");
        return false;
    }
    std::string error;
    if (!g_mpStoreOn && !mpstore::Locate(img, g_mpStore, error)) {
        Log(LogLevel::Error, "empire_quotas", "%s; no quotas in multiplayer", error.c_str());
        return false;
    }
    const uint32_t group = g_hooks.BeginGroup("empire_quotas_mp");
    if (!RegisterJumpHook("empire_quotas", g_mpStore.sessionInit, mpstore::kSessionInitStolenBytes,
                          reinterpret_cast<void*>(&eqmp::SessionInitHook),
                          reinterpret_cast<void**>(&eqmp::g_nextSessionInit), hooks::Role::Around, hooks::kFlagNone, 0,
                          group) ||
        !RegisterJumpHook("empire_quotas", g_mpStore.startSync, mpstore::kStartSyncStolenBytes,
                          reinterpret_cast<void*>(&eqmp::StartSyncHook), reinterpret_cast<void**>(&eqmp::g_nextStartSync),
                          hooks::Role::Around, hooks::kFlagNone, 0, group) ||
        !RegisterVtableHook("empire_quotas", g_mpStore.chatExecuteSlot, g_mpStore.chatExecute,
                            reinterpret_cast<void*>(&eqmp::ChatExecuteHook),
                            reinterpret_cast<void**>(&eqmp::g_nextChatExecute), hooks::Role::Around, hooks::kFlagNone, 0,
                            group)) {
        g_hooks.AbortGroup(group);
        Log(LogLevel::Error, "empire_quotas", "could not hook the lobby's commands; no quotas in multiplayer");
        return false;
    }
    eqmp::g_on = true;
    Log(LogLevel::Info, "empire_quotas", "on in multiplayer: the host's quotas go to every player");
    return true;
}
