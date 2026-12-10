// [gameplay] stockpile_decay=1: resources above a country's stockpile cap are kept, and the part above
// the cap decays day by day, faster the further above, until none is left on the last day of the
// month (stockpiledecay.h has the arithmetic, stockpiledecay_patterns.h the game's code).
//
// Keeping: every stockpile change passes the whole table through CEconomyCountryModule::CapTable,
// which clamps each capped resource to [0, its maximum]. The hook copies the table, lets the game
// clamp it, then puts back every value the game brought down to a positive maximum. Clamping a
// negative value to 0, and resources whose maximum is 0 or that are not capped, stay the game's.
//
// Decaying: after each tick that starts a new day (TurnTickHub's AfterNewDay), every
// country's economy module is asked for its maximums (the game's own CapTable on a table of
// INT64_MAX), and each resource above its maximum is set (SetResource) to the maximum plus what
// stockpiledecay::AfterDay leaves of the excess. The game's own calls, in country database order, on
// every client alike; nothing is written into saves, so the date alone says how fast the excess
// goes. Turning it off clamps the excess on the country's next stockpile change.
//
// Selling (4.6.2+, stockpile_decay_sell=1, the default): what decays on a day is offered to the game's
// own surplus seller (the surplus policy's Sell option, stockpiledecay::LocateSale), as if the game's
// cap had removed it: the country's capped_surplus table holds the day's losses for the call and is
// put back afterwards. The seller keeps every rule of its own (the policy flag, the market, which
// resources it trades, whole units, the market currency's room under its cap) and records the sale. Nothing is
// kept between days, so a loss under one unit just decays.
//
// It changes the game's results, so it is opt-in and, as a [gameplay] key, part of the multiplayer
// checksum. A fault turns off both parts; the game's clamp then applies again.

stockpiledecay::Locations g_sd;
int g_sdStrength = 100;          // [gameplay] stockpile_decay_strength, percent
volatile bool g_sdOn = false;    // read by the CapTable hook on any thread
uint8_t** g_sdCountryDb = nullptr;
size_t g_sdCountryId = 0;
using SdCapTableFn = void(__fastcall*)(uint8_t* module, void* table);
using SdGetResourceFn = int64_t*(__fastcall*)(uint8_t* module, int64_t* out, uint8_t* resource);
using SdSetResourceFn = void(__fastcall*)(uint8_t* module, uint8_t* resource, int64_t value);
using SdIsValidFn = bool(__fastcall*)(uint8_t* module);
SdCapTableFn g_sdOrigCapTable = nullptr;

constexpr int kSdMaxResources = 256; // tables above this are left to the game's clamp
devstats::Counter g_sdKept{0}, g_sdDays{0}, g_sdDecayed{0}, g_sdOffered{0};

stockpiledecay::SaleLocations g_sdSale;
bool g_sdSellOn = false;
using SdSellerFn = void(__fastcall*)(uint8_t* market, uint8_t* country);
constexpr int64_t kSdUnit = 100000;                       // the seller sells whole units
constexpr int64_t kSdMaxOffer = 2000000000ll * kSdUnit;  // it counts units in an int
devstats::Timer g_sdDayTimer;

struct SdArray {
    int64_t* values;
    int32_t capacity, count;
};
struct SdTable { // what CapTable reads of a CResourceTable: its array
    SdArray* array;
};

void SdOff(const char* where) {
    if (!g_sdOn)
        return;
    g_sdOn = false;
    Log(LogLevel::Error, "stockpile_decay", "fault %s; off: stockpiles are capped by the game again", where);
}

// Copies the values, or false if the table is not one to touch.
bool SdCopySeh(void* table, int64_t* copy, int* count) {
    __try {
        const SdArray* a = static_cast<SdTable*>(table)->array;
        if (!a || a->count <= 0 || a->count > kSdMaxResources || !a->values)
            return false;
        *count = a->count;
        memcpy(copy, a->values, sizeof(int64_t) * a->count);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int SdRestoreSeh(void* table, const int64_t* before, int count) {
    int kept = 0;
    __try {
        int64_t* v = static_cast<SdTable*>(table)->array->values;
        for (int i = 0; i < count; ++i) {
            if (v[i] > 0 && v[i] < before[i] && before[i] != INT64_MAX) { // brought down to a positive maximum
                v[i] = before[i];
                ++kept;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
    return kept;
}

void __fastcall SdCapTableHook(uint8_t* module, void* table) {
    int64_t before[kSdMaxResources];
    int count = 0;
    const bool keep = g_sdOn && SdCopySeh(table, before, &count);
    g_sdOrigCapTable(module, table);
    if (!keep)
        return;
    const int kept = SdRestoreSeh(table, before, count);
    if (kept < 0)
        SdOff("restoring a stockpile above its cap");
    else if (kept)
        g_sdKept += kept;
}

bool SdObjectValid(uint8_t* object, uint32_t slot) {
    return (*reinterpret_cast<SdIsValidFn*>(*reinterpret_cast<uint8_t**>(object) + slot))(object);
}

void SdRestoreSurplusSeh(SdArray* a, const int64_t* saved, int count) {
    __try {
        memcpy(a->values, saved, sizeof(int64_t) * count);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// Offers the day's losses (indexed like the resource database) to the game's seller; false on a fault.
bool SdSellSeh(uint8_t* country, const int64_t* loss, int count) {
    SdArray* a = nullptr;
    int64_t saved[kSdMaxResources];
    int n = 0;
    __try {
        uint8_t* state = *g_sdSale.gameState;
        if (!state)
            return true;
        uint8_t* market = *reinterpret_cast<uint8_t**>(state + g_sdSale.market);
        if (!market || !SdObjectValid(market + g_sdSale.marketValid, g_sdSale.marketValidSlot) ||
            !SdObjectValid(country + g_sdSale.countryValid, g_sdSale.countryValidSlot))
            return true;
        a = *reinterpret_cast<SdArray**>(country + g_sdSale.surplus);
        if (!a || !a->values || a->count <= 0 || a->count > kSdMaxResources)
            return true;
        n = a->count;
        memcpy(saved, a->values, sizeof(int64_t) * n);
        for (int i = 0; i < n; ++i)
            a->values[i] = i < count ? loss[i] : 0;
        reinterpret_cast<SdSellerFn>(g_sdSale.seller)(market, country);
        memcpy(a->values, saved, sizeof(int64_t) * n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (n)
            SdRestoreSurplusSeh(a, saved, n);
        return false;
    }
}

// One country's decay, and the sale of what decayed; false on a fault (`sellFault` when the sale
// faulted). Called with the module checked valid.
bool SdDecayCountrySeh(uint8_t* country, uint8_t* module, int daysLeft, uint64_t* decayed, bool* sellFault) {
    __try {
        uint8_t* db = *g_sd.resources;
        const auto* resources = reinterpret_cast<const SdArray*>(db + g_sd.resourceArray);
        const int count = resources->count;
        if (count <= 0 || count > kSdMaxResources)
            return true;
        int64_t max[kSdMaxResources];
        for (int i = 0; i < count; ++i)
            max[i] = INT64_MAX;
        SdArray array{max, count, count};
        SdTable table{&array};
        g_sdOrigCapTable(module, &table); // each capped resource's maximum; the rest stay INT64_MAX
        auto** list = reinterpret_cast<uint8_t**>(resources->values);
        int64_t loss[kSdMaxResources] = {};
        bool offer = false;
        for (int i = 0; i < count; ++i) {
            if (max[i] <= 0 || max[i] == INT64_MAX)
                continue;
            uint8_t* resource = list[i];
            int64_t stock = 0;
            reinterpret_cast<SdGetResourceFn>(g_sd.getResource)(module, &stock, resource);
            if (stock <= max[i])
                continue;
            const int64_t left = stockpiledecay::AfterDay(stock - max[i], max[i], daysLeft, g_sdStrength);
            reinterpret_cast<SdSetResourceFn>(g_sd.setResource)(module, resource, max[i] + left);
            ++*decayed;
            loss[i] = (std::min)(stock - max[i] - left, kSdMaxOffer);
            offer |= loss[i] >= kSdUnit;
        }
        if (offer && g_sdSellOn) {
            ++g_sdOffered;
            if (!SdSellSeh(country, loss, count))
                *sellFault = true;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The economy module of the country in database slot `slot`, or null; `country` is set with it.
uint8_t* SdModuleSeh(uint8_t* db, uint32_t slot, uint8_t** countryOut, bool* fault) {
    __try {
        uint8_t* country = *reinterpret_cast<uint8_t**>(*reinterpret_cast<uint8_t**>(db + 0x18) + 8 + slot * 16ull);
        if (!country || (*reinterpret_cast<uint32_t*>(country + g_sdCountryId) & 0xFFFFFF) != slot)
            return nullptr;
        uint8_t* module = *reinterpret_cast<uint8_t**>(country + g_sd.countryModule);
        if (!module)
            return nullptr;
        *countryOut = country;
        return SdObjectValid(module, g_sd.moduleValidSlot) ? module : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *fault = true;
        return nullptr;
    }
}

bool SdCountryCountSeh(uint8_t** dbGlobal, uint8_t** db, uint32_t* count) {
    __try {
        *db = *dbGlobal;
        *count = *db ? *reinterpret_cast<uint32_t*>(*db + 0x20) : 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SdAfterNewDay(uint8_t*, int32_t hours) {
    if (!g_sdOn)
        return;
    const int daysLeft = stockpiledecay::DaysLeft(hours);
    if (daysLeft <= 0)
        return;
    const LONGLONG start = devstats::Ticks();
    uint8_t* db = nullptr;
    uint32_t count = 0;
    if (!SdCountryCountSeh(g_sdCountryDb, &db, &count)) {
        SdOff("reading the country database");
        return;
    }
    uint64_t decayed = 0;
    for (uint32_t slot = 0; slot < count && g_sdOn; ++slot) {
        bool fault = false, sellFault = false;
        uint8_t* country = nullptr;
        uint8_t* module = SdModuleSeh(db, slot, &country, &fault);
        if (fault) {
            SdOff("reading a country's economy");
            return;
        }
        if (module && !SdDecayCountrySeh(country, module, daysLeft, &decayed, &sellFault)) {
            SdOff("decaying a country's stockpile");
            return;
        }
        if (sellFault) {
            g_sdSellOn = false;
            Log(LogLevel::Error, "stockpile_decay", "fault selling the decayed excess; selling off, decay stays on");
        }
    }
    ++g_sdDays;
    g_sdDecayed += decayed;
    g_sdDayTimer.AddSince(start);
}

void SdAfterNewDayCb(uint8_t* state, int32_t hours, void*) {
    SdAfterNewDay(state, hours);
}

void InstallStockpileDecay(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "gameplay", "stockpile_decay", false)) {
        Log(LogLevel::Info, "stockpile_decay", "the game's caps (stockpile_decay=0)");
        return;
    }
    g_sdStrength = (std::max)(0, (std::min)(IniInt(self, "gameplay", "stockpile_decay_strength", 100), 10000));
    std::string error;
    // [ai_fixes]' opportunist fix, when on, already rewrote the code LocateOpportunist reads offsets
    // from; it found them first (outlinerwars::LocateWars does the same).
    locate::AiFixLocations countries;
    if (g_ai.countryDb)
        countries = g_ai;
    if (!stockpiledecay::Locate(img, g_sd, error) ||
        (!countries.countryDb && !locate::LocateOpportunist(img, countries, error))) {
        Log(LogLevel::Error, "stockpile_decay", "%s; stockpiles stay capped", error.c_str());
        return;
    }
    if (!TurnTickHubReady()) {
        Log(LogLevel::Error, "stockpile_decay", "the tick hook ([speed]) is not in; stockpiles stay capped");
        return;
    }
    g_sdCountryDb = countries.countryDb;
    g_sdCountryId = countries.countryId;
    if (!RegisterJumpHook("stockpile_decay", g_sd.capTable, stockpiledecay::kCapTableStolenBytes,
                          reinterpret_cast<void*>(&SdCapTableHook), reinterpret_cast<void**>(&g_sdOrigCapTable),
                          hooks::Role::Around)) {
        Log(LogLevel::Error, "stockpile_decay", "could not hook CapTable at +%llX; stockpiles stay capped",
            Rva(g_sd.capTable));
        return;
    }
    if (!IniOn(self, "gameplay", "stockpile_decay_sell", true)) {
        Log(LogLevel::Info, "stockpile_decay", "the decayed excess is not sold (stockpile_decay_sell=0)");
    } else if (std::string why; !stockpiledecay::LocateSale(img, g_sdSale, why)) {
        Log(LogLevel::Info, "stockpile_decay", "the decayed excess is not sold: %s", why.c_str());
    } else if (g_sdSale.countryDb != g_sdCountryDb || g_sdSale.countryId != g_sdCountryId) {
        Log(LogLevel::Error, "stockpile_decay", "the surplus sale loop's countries disagree; the decayed excess is not sold");
    } else {
        g_sdSellOn = true;
        Log(LogLevel::Info, "stockpile_decay",
            "the decayed excess goes to the surplus seller +%llX (market +0x%X, capped_surplus +0x%X)",
            Rva(g_sdSale.seller), g_sdSale.market, g_sdSale.surplus);
    }
    g_sdOn = true;
    g_hubs.SubscribeAfterNewDay("stockpile_decay", &SdAfterNewDayCb);
    Log(LogLevel::Info, "stockpile_decay",
        "on, strength %d%%: CapTable +%llX, SetResource +%llX, GetResource +%llX; resources +0x%X, index +0x%X, "
        "country module +0x%X (IsValid slot +0x%X)",
        g_sdStrength, Rva(g_sd.capTable), Rva(g_sd.setResource), Rva(g_sd.getResource), g_sd.resourceArray,
        g_sd.resourceIndex, g_sd.countryModule, g_sd.moduleValidSlot);
}

#ifdef SEF_DEV_STATS
void LogStockpileDecayStats() {
    if (!g_sdOrigCapTable)
        return;
    const auto t = g_sdDayTimer.Total();
    Log(LogLevel::Stats, "stockpile_decay", "on=%d sell=%d kept=%llu days=%llu decayed=%llu offered=%llu day_ms=%.2f max_day_us=%.0f",
        g_sdOn ? 1 : 0, g_sdSellOn ? 1 : 0, g_sdKept.load(), g_sdDays.load(), g_sdDecayed.load(), g_sdOffered.load(), t.calls ? t.ms / t.calls : 0.0,
        t.maxUs);
}
#endif
