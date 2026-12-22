// SEF arithmetic. The hull cache also uses the shared AI update hook.
namespace numericspeed {
devstats::Counter divisions{0}, lookups{0};

struct Setting {
    const char* key;
    numeric::FastPath& path;
    devstats::Counter compared{0};
};
Setting reuse[] = {{"component_damage_cache", shipreuse::component},
                   {"ship_power_cache", shipreuse::power},
                   {"ai_fleet_hull_cache", shipreuse::hull},
                   {"fast_neutral_arithmetic", shipreuse::neutral}};

template <size_t Index> void CheckReuse(bool match) {
    auto& setting = reuse[Index];
    setting.compared.fetch_add(1, std::memory_order_relaxed);
    if (!match)
        Log(LogLevel::Error, setting.key, "MISMATCH, disabled for this process; returning the original calculation");
}

template <size_t Index> void Configure(HMODULE self, bool available) {
    auto& setting = reuse[Index];
    auto& path = setting.path;
    path.verify = nullptr;
    path.enabled = IniOnLogged(self, "speed", setting.key, true, setting.key);
    if (!path.Active())
        return;
    if (!available) {
        path.enabled = false;
        Log(LogLevel::Info, setting.key, "off (required fleet arithmetic disabled)");
        return;
    }
    if (IniOn(self, "speed", (std::string(setting.key) + "_verify").c_str(), false))
        path.verify = CheckReuse<Index>;
    Log(LogLevel::Info, setting.key, "on: verify=%d", path.verify != nullptr);
}

void CheckDivision(bool match) {
    divisions.fetch_add(1, std::memory_order_relaxed);
    if (!match)
        Log(LogLevel::Error, "integer_division", "MISMATCH quotient or remainder, using bitwise division");
}

void CheckLookup(bool match) {
    lookups.fetch_add(1, std::memory_order_relaxed);
    if (!match)
        Log(LogLevel::Error, "numeric_ship_modifiers", "MISMATCH wide modifier value, using scalar lookups");
}

void Install(HMODULE self) {
    const bool stats = IniOn(self, "numeric_fixes", "fleet_stat_arithmetic", false);
    const bool power = IniOn(self, "numeric_fixes", "fleet_power_arithmetic", false);
    Configure<0>(self, stats || power);
    Configure<1>(self, power);
    Configure<2>(self, stats);
    Configure<3>(self, stats || power);

    auto& division = numeric::integerDivision;
    division.enabled = IniOnLogged(self, "speed", "fast_integer_division", true, "integer_division");
    division.verify = division.Active() && IniOn(self, "speed", "fast_integer_division_verify", false)
                          ? CheckDivision : nullptr;
    if (division.Active())
        Log(LogLevel::Info, "integer_division", "on: single-word divisors, verify=%d", division.verify != nullptr);

    auto& lookup = shipstats::numericModifiers;
    lookup.enabled = IniOnLogged(self, "speed", "fast_numeric_ship_modifiers", true, "numeric_ship_modifiers");
    lookup.verify = lookup.Active() && IniOn(self, "speed", "fast_numeric_ship_modifiers_verify", false)
                        ? CheckLookup : nullptr;
    shipstats::useAvx2 = IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) != 0;
    if (lookup.Active())
        Log(LogLevel::Info, "numeric_ship_modifiers", "on: %s numeric lookups, verify=%d",
            shipstats::useAvx2 ? "AVX2" : "SSE2", lookup.verify != nullptr);
}

#ifdef SEF_DEV_STATS
void Summary() {
    for (auto& setting : reuse)
        if (setting.path.verify)
            Log(LogLevel::Stats, setting.key, "compared=%llu disabled=%d", setting.compared.load(),
                !setting.path.Active());
    if (numeric::integerDivision.verify)
        Log(LogLevel::Stats, "integer_division", "compared=%llu disabled=%d", divisions.load(),
            !numeric::integerDivision.Active());
    if (shipstats::numericModifiers.verify)
        Log(LogLevel::Stats, "numeric_ship_modifiers", "compared=%llu disabled=%d", lookups.load(),
            !shipstats::numericModifiers.Active());
}
#endif
} // namespace numericspeed
