#include "../src/interface/starbase/starbasetemplates_reserve.h"
#include <cstdio>
#include <cstdlib>

using namespace starbasetemplates;

static void Check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "starbase reserve test failed: %s\n", what);
        std::exit(1);
    }
}

static int64_t Fx(int64_t units) {
    return units * kFixedScale;
}

int main() {
    // 1. EffectiveThresholdFixed
    Check(EffectiveThresholdFixed({ReserveUnit::None, 0}, Fx(15000)) == 0, "inactive threshold");
    Check(EffectiveThresholdFixed({ReserveUnit::Number, 1000}, Fx(15000)) == Fx(1000), "number threshold");
    Check(EffectiveThresholdFixed({ReserveUnit::Percent, 25}, Fx(15000)) == Fx(3750), "percent threshold");
    Check(EffectiveThresholdFixed({ReserveUnit::Percent, 100}, Fx(15000)) == Fx(15000), "100% threshold");
    Check(EffectiveThresholdFixed({ReserveUnit::Percent, 25}, INT64_MAX) == 0, "percent on uncapped");
    Check(EffectiveThresholdFixed({ReserveUnit::Percent, 25}, 0) == 0, "percent on zero cap");
    // Overflow safety for huge maxStockFixed
    Check(EffectiveThresholdFixed({ReserveUnit::Percent, 50}, INT64_MAX - 1) > 0, "large cap percent no overflow");

    // 2. Simple mode: alloys only, number
    ReserveConfig cfg;
    Check(cfg.SetRule("alloys", {ReserveUnit::Number, 1000}), "set alloys number");
    Check(cfg.SetRule("exotic_gases", {ReserveUnit::Number, 50}), "set gases while simple");
    Check(cfg.ActiveCount() == 1, "simple mode counts alloys only");

    {
        // Stock 1200, cost 300 -> remaining 900 < 1000 -> BLOCKED
        std::vector<ResourceSnapshot> snap = {{"alloys", "Alloys", Fx(1200), Fx(15000), Fx(300)},
                                              {"exotic_gases", "Exotic gases", Fx(10), Fx(1000), Fx(5)}};
        auto r = CheckReserve(cfg, snap);
        Check(!r.allowed && r.blockedKey == "alloys", "simple blocks below alloy min");
        Check(ReserveBlockReason(r) == "Waiting: Alloys reserve (1000)", "block reason number");
    }
    {
        // Stock 1300, cost 300 -> remaining 1000 == 1000 -> ALLOWED (even though gases 10-5 < 50, simple mode ignores gases!)
        std::vector<ResourceSnapshot> snap = {{"alloys", "Alloys", Fx(1300), Fx(15000), Fx(300)},
                                              {"exotic_gases", "Exotic gases", Fx(10), Fx(1000), Fx(5)}};
        auto r = CheckReserve(cfg, snap);
        Check(r.allowed, "simple allows exact alloy min and ignores gases");
    }
    {
        // Crucial: order costs 0 alloys (e.g. minerals-only build) -> ALLOWED even though alloys < 1000!
        std::vector<ResourceSnapshot> snap = {{"alloys", "Alloys", Fx(200), Fx(15000), 0},
                                              {"minerals", "Minerals", Fx(500), Fx(15000), Fx(100)}};
        auto r = CheckReserve(cfg, snap);
        Check(r.allowed, "zero cost resource never blocks");
    }

    // 3. Simple mode: percentage of max storage
    Check(cfg.SetRule("alloys", {ReserveUnit::Percent, 25}), "set alloys 25%");
    {
        // Max 15000 -> 25% = 3750. Stock 4000, cost 300 -> remaining 3700 < 3750 -> BLOCKED
        std::vector<ResourceSnapshot> snap = {{"alloys", "Alloys", Fx(4000), Fx(15000), Fx(300)}};
        auto r = CheckReserve(cfg, snap);
        Check(!r.allowed && r.blockedKey == "alloys", "percent blocks below 25%");
        Check(ReserveBlockReason(r) == "Waiting: Alloys reserve (25%)", "block reason percent");
    }
    {
        // Max 15000 -> 25% = 3750. Stock 4050, cost 300 -> remaining 3750 == 3750 -> ALLOWED
        std::vector<ResourceSnapshot> snap = {{"alloys", "Alloys", Fx(4050), Fx(15000), Fx(300)}};
        Check(CheckReserve(cfg, snap).allowed, "percent allows exact 25%");
    }

    // 4. Advanced mode: every resource type, blocks ONLY if required
    cfg.advanced = true;
    Check(cfg.ActiveCount() == 2, "advanced counts alloys + gases");
    {
        // Alloys OK, gases required (cost 5) and 10 - 5 = 5 < 50 -> BLOCKED by gases
        std::vector<ResourceSnapshot> snap = {{"alloys", "Alloys", Fx(5000), Fx(15000), Fx(300)},
                                              {"exotic_gases", "Exotic gases", Fx(10), Fx(1000), Fx(5)}};
        auto r = CheckReserve(cfg, snap);
        Check(!r.allowed && r.blockedKey == "exotic_gases", "advanced blocks on required secondary resource");
        Check(ReserveBlockReason(r) == "Waiting: Exotic gases reserve (50)", "secondary block reason");
    }
    {
        // Alloys OK, gases NOT required (cost 0) even though stock 10 < 50 -> ALLOWED
        std::vector<ResourceSnapshot> snap = {{"alloys", "Alloys", Fx(5000), Fx(15000), Fx(300)},
                                              {"exotic_gases", "Exotic gases", Fx(10), Fx(1000), 0}};
        Check(CheckReserve(cfg, snap).allowed, "advanced ignores unrequired resource");
    }

    // 5. Input parsing
    ReserveRule parsed;
    std::string err;
    Check(ParseReserveInput("500", parsed, err) && parsed == ReserveRule{ReserveUnit::Number, 500}, "parse 500");
    Check(ParseReserveInput(" 2,500 ", parsed, err) && parsed == ReserveRule{ReserveUnit::Number, 2500}, "parse 2,500");
    Check(ParseReserveInput("2.5k", parsed, err) && parsed == ReserveRule{ReserveUnit::Number, 2500}, "parse 2.5k");
    Check(ParseReserveInput("1M", parsed, err) && parsed == ReserveRule{ReserveUnit::Number, 1000000}, "parse 1M");
    Check(ParseReserveInput("25%", parsed, err) && parsed == ReserveRule{ReserveUnit::Percent, 25}, "parse 25%");
    Check(ParseReserveInput("100 %", parsed, err) && parsed == ReserveRule{ReserveUnit::Percent, 100}, "parse 100%");
    Check(ParseReserveInput("0", parsed, err) && !parsed.Active(), "parse 0");
    Check(ParseReserveInput("0%", parsed, err) && !parsed.Active(), "parse 0%");
    Check(ParseReserveInput("off", parsed, err) && !parsed.Active(), "parse off");
    Check(ParseReserveInput("", parsed, err) && !parsed.Active(), "parse empty");
    Check(!ParseReserveInput("-10", parsed, err), "reject negative");
    Check(!ParseReserveInput("101%", parsed, err), "reject >100%");
    Check(!ParseReserveInput("12.5%", parsed, err), "reject decimal percent");
    Check(!ParseReserveInput("abc", parsed, err), "reject garbage");

    // 6. Serialization round-trip and malformed rejection
    const std::string saved = cfg.Serialize();
    ReserveConfig loaded;
    Check(loaded.Deserialize(saved), "deserialize valid");
    Check(loaded.advanced == cfg.advanced && loaded.RuleFor("alloys") == cfg.RuleFor("alloys") &&
              loaded.RuleFor("exotic_gases") == cfg.RuleFor("exotic_gases"),
          "round-trip matches");
    ReserveConfig untouched = loaded;
    Check(!loaded.Deserialize("SEF_RESERVE_99 0 0"), "reject bad header");
    Check(!loaded.Deserialize("SEF_RESERVE_1 0 1 \"alloys\" P 150"), "reject percent > 100");
    Check(!loaded.Deserialize("SEF_RESERVE_1 0 1 \"alloys\" X 10"), "reject bad unit");
    Check(loaded.advanced == untouched.advanced && loaded.rules == untouched.rules, "transactional failure");

    // 7. Panel view model (simple & advanced)
    std::vector<ResourceSnapshot> db = {
        {"energy", "Energy", Fx(5000), Fx(50000), 0},
        {"minerals", "Minerals", Fx(3000), Fx(15000), 0},
        {"alloys", "Alloys", Fx(4200), Fx(15000), 0},
        {"exotic_gases", "Exotic gases", Fx(120), Fx(1000), 0},
        {"time", "Time", 0, 0, 0},
    };
    cfg.advanced = false;
    auto simpleView = BuildReserveView(cfg, db, "", 0, 10, 40, 46);
    Check(simpleView.rows.size() == 9 && !simpleView.rows[0].isPreset && simpleView.rows[1].isPreset, "simple rows");
    Check(simpleView.rows[7].selected, "25% preset highlighted");
    Check(ReserveButtonLabel(cfg) == "Reserve: 25%", "simple button label");

    cfg.advanced = true;
    auto advView = BuildReserveView(cfg, db, "", 0, 10, 40, 46);
    Check(advView.rows.size() == 4, "advanced skips time");
    Check(advView.rows[0].key == "alloys", "alloys sorted first");
    Check(advView.rows[1].key == "exotic_gases", "active rule sorted second");
    Check(ReserveButtonLabel(cfg) == "Reserve: 2 set", "advanced button label");

    std::puts("starbasetemplates_reserve_test: passed");
    return 0;
}
