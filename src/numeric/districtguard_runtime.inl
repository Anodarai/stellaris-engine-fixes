// [numeric_fixes] remove_all_districts_guard=1: `remove_all_districts = yes` on a colony with no
// districts no longer reads element 0 of the empty array (an access violation when it never held any)
// nor writes the shared null district; EnsurePopJobsAreUpToDate still runs (districtguard.h has the
// code and the stub).
//
// It only changes what happens where the game would crash or write the null district, but like the
// other [numeric_fixes] keys it is opt-in and, when on, part of the multiplayer checksum. Each guarded
// call is counted and logged as a warning (in a release build too), so a modder can find the script.

volatile int64_t g_districtGuardEmpty = 0;
int64_t g_districtGuardEmptyLogged = 0;
bool g_districtGuardInstalled = false;
uint8_t* g_districtGuardAt = nullptr; // the patched read, once installed

void InstallDistrictGuard(HMODULE self, const locate::Image& img) {
    if (!NumericFix(self, "remove_all_districts_guard", "districts"))
        return;
    std::string error;
    districtguard::Location loc;
    if (!districtguard::Locate(img, loc, error)) {
        Log(LogLevel::Error, "districts", "%s; the game's effect stays", error.c_str());
        return;
    }
    uint8_t original[districtguard::kStolen];
    districtguard::Original(loc.colonyReg, loc.dataOffset, original);
    if (memcmp(loc.at, original, sizeof(original)) != 0) {
        Log(LogLevel::Error, "districts", "remove_all_districts at +%llX was already changed; off", Rva(loc.at));
        return;
    }
    std::vector<uint8_t> code = districtguard::BuildStub(loc, &g_districtGuardEmpty);
    uint8_t* stub = AllocNear(loc.at, code.size());
    if (!stub) {
        Log(LogLevel::Error, "districts", "no memory for the stub; off");
        return;
    }
    memcpy(stub, code.data(), code.size());
    unsigned char jump[districtguard::kStolen] = {0xFF, 0x25, 0, 0, 0, 0};
    const uint64_t to = reinterpret_cast<uint64_t>(stub);
    memcpy(jump + 6, &to, sizeof(to));
    for (size_t i = 14; i < sizeof(jump); ++i)
        jump[i] = 0xCC; // never reached: the jump leaves first
    if (!WriteCode(loc.at, jump, sizeof(jump))) {
        Log(LogLevel::Error, "districts", "could not patch remove_all_districts at +%llX; off", Rva(loc.at));
        return;
    }
    g_districtGuardInstalled = true;
    g_districtGuardAt = loc.at;
    Log(LogLevel::Info, "districts", "on: remove_all_districts skips colonies without districts (effect at +%llX)",
        Rva(loc.function));
}

// From the summary thread, in every build: a warning when the guard caught calls since the last one.
void LogDistrictGuardStats() {
    const int64_t n = g_districtGuardEmpty;
    if (n == g_districtGuardEmptyLogged)
        return;
    Log(LogLevel::Warn, "districts",
        "%lld remove_all_districts call(s) on a colony without districts so far, skipped instead of reading "
        "an empty array", static_cast<long long>(n));
    g_districtGuardEmptyLogged = n;
}
