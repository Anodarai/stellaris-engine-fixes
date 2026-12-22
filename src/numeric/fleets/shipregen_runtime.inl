// [numeric_fixes] ship_regen_overflow=1: a ship's hull, armor or shields plus a day's regeneration (or a
// full repair) that passes the fixed-point range is clamped to the maximum instead of wrapping to 1 hit
// point (shipregen.h has the sites and the stub; re/numeric_overflow.md, "Ship regeneration").
//
// Changes results only where the game's sum would wrap, which needs about 46 trillion hit points or
// more; like the other [numeric_fixes] keys it is opt-in and, when on, part of the multiplayer
// checksum. Each overflow is counted; the count is logged (as a warning, in every build) within
// 30 seconds.

volatile int64_t g_shipRegenOverflows = 0;
int64_t g_shipRegenLogged = 0;

void InstallShipRegen(HMODULE self, const locate::Image& img) {
    if (!NumericFix(self, "ship_regen_overflow", "ship_regen"))
        return;
    std::vector<shipregen::Site> sites;
    std::string error;
    if (!shipregen::Locate(img, sites, error)) {
        Log(LogLevel::Error, "ship_regen", "%s; the game's additions stay", error.c_str());
        return;
    }
    // Every stub first; then the jumps, taking back those written if one fails.
    std::vector<std::vector<uint8_t>> jumps;
    for (const shipregen::Site& site : sites) {
        if (locate::PatchedBy(site.at, shipregen::kStolen)) {
            Log(LogLevel::Error, "ship_regen", "the addition at +%llX was already changed; off", Rva(site.at));
            return;
        }
        std::vector<uint8_t> code =
            shipregen::BuildStub(site, site.at + site.sub, site.at + site.keep, &g_shipRegenOverflows);
        uint8_t* stub = AllocNear(site.at, code.size());
        if (!stub) {
            Log(LogLevel::Error, "ship_regen", "no memory for the stubs; off");
            return;
        }
        memcpy(stub, code.data(), code.size());
        std::vector<uint8_t> jump = {0xFF, 0x25, 0, 0, 0, 0};
        const uint64_t to = reinterpret_cast<uint64_t>(stub);
        jump.insert(jump.end(), reinterpret_cast<const uint8_t*>(&to), reinterpret_cast<const uint8_t*>(&to) + 8);
        jumps.push_back(std::move(jump));
    }
    for (size_t i = 0; i < sites.size(); ++i) {
        if (!WriteCode(sites[i].at, jumps[i].data(), jumps[i].size())) {
            for (size_t j = 0; j < i; ++j)
                WriteCode(sites[j].at, sites[j].bytes, shipregen::kStolen);
            Log(LogLevel::Error, "ship_regen", "could not patch the addition at +%llX; off", Rva(sites[i].at));
            return;
        }
    }
    Log(LogLevel::Info, "ship_regen",
        "on: hull/armor/shield additions past the fixed-point range clamp to the maximum (%zu sites, first +%llX)",
        sites.size(), Rva(sites.front().at));
}

// From the summary thread, in every build: a warning when additions overflowed since the last one.
void LogShipRegenStats() {
    const int64_t n = g_shipRegenOverflows;
    if (n == g_shipRegenLogged)
        return;
    Log(LogLevel::Warn, "ship_regen",
        "%lld hit-point addition(s) past the fixed-point range so far, clamped to the maximum instead of "
        "leaving 1 hit point", static_cast<long long>(n));
    g_shipRegenLogged = n;
}
