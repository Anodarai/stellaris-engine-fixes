// Part of scriptstorage_runtime.inl: repeating espionage operations' per-save state, which lives
// in the save store's sidecar. Lock order: store -> espionageRepeat.
std::mutex g_espionageRepeatLock;
espionagerepeat::Schedule g_espionageRepeat;
std::atomic<bool> g_espionageRepeatOn{false};
std::atomic<int64_t> g_espionageRepeatLastDay{-1};
constexpr char kEspionageRepeatKey[] = "sef.espionage.repeat.v1";

// Called with g_storeLock held. A refused serialization leaves existing data intact.
bool CaptureEspionageRepeat() {
    if (!g_espionageRepeatOn || StoreMultiplayer())
        return true;
    std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
    pdxstore::Store save = g_saveStore;
    if (g_espionageRepeat.networks.empty())
        save.Remove(kEspionageRepeatKey);
    else if (!save.Set(kEspionageRepeatKey, g_espionageRepeat.Serialize()))
        return false;
    g_saveStore = std::move(save);
    return true;
}

// Called with g_storeLock held. Never carry repeat schedules across loads or new games.
void RestoreEspionageRepeat() {
    std::lock_guard<std::mutex> lock(g_espionageRepeatLock);
    g_espionageRepeat.networks.clear();
    g_espionageRepeatLastDay = -1;
    if (!g_espionageRepeatOn || StoreMultiplayer())
        return;
    const auto* saved = g_saveStore.Get(kEspionageRepeatKey);
    if (saved && !g_espionageRepeat.Deserialize(*saved)) {
        g_espionageRepeatOn = false;
        Log(LogLevel::Error, "espionage_repeat", "invalid saved repeat list; disabled to preserve sidecar");
    }
}
