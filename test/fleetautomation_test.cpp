// Unit tests for fleetautomation.h: the survey list's new order, the dangerous dig-site list and
// the mod files it is read from, the toggles' keys and the power check.
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "../src/automation/fleetautomation.h"
#include "../src/storage/mpchecksum.h"

using namespace fleetautomation;

static int g_failures = 0;

static void Expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        printf("FAIL %s\n", what);
    }
}

static std::string Join(const std::vector<size_t>& order) {
    std::string s;
    for (size_t i : order)
        s += std::to_string(i);
    return s;
}

static void ExpectOrder(const std::vector<size_t>& got, const char* want, const char* what) {
    if (Join(got) != want) {
        ++g_failures;
        printf("FAIL %s: got %s, want %s\n", what, Join(got).c_str(), want);
    }
}

static SurveyTarget Survey() { return SurveyTarget(); }
static SurveyTarget Anomaly(bool inBorders, int level) {
    SurveyTarget t;
    t.anomaly = true;
    t.inBorders = inBorders;
    t.level = level;
    return t;
}

static void TestReorder() {
    // 0 survey, 1 anomaly outside lv5, 2 anomaly inside lv3, 3 survey, 4 anomaly outside lv1,
    // 5 anomaly inside lv1.
    const std::vector<SurveyTarget> t = {Survey(), Anomaly(false, 5), Anomaly(true, 3),
                                         Survey(), Anomaly(false, 1), Anomaly(true, 1)};
    ExpectOrder(ReorderSurveyTargets(t, false, false), "012345", "no option keeps the game's order");
    ExpectOrder(ReorderSurveyTargets(t, true, false), "250134", "inside our borders first, in the game's order");
    // Anomaly slots 1, 2, 4, 5 take levels 1 (4), 1 (5), 3 (2), 5 (1); a stable sort keeps 4 before 5.
    ExpectOrder(ReorderSurveyTargets(t, false, true), "045321", "easier first, survey systems keep their slots");
    ExpectOrder(ReorderSurveyTargets(t, true, true), "520431", "inside first, each part easier first");
    ExpectOrder(ReorderSurveyTargets({}, true, true), "", "an empty list");
    const std::vector<SurveyTarget> surveys = {Survey(), Survey(), Survey()};
    ExpectOrder(ReorderSurveyTargets(surveys, true, true), "012", "only systems to survey");
    // Survey systems inside our borders are not anomalies and do not move.
    SurveyTarget inside = Survey();
    inside.inBorders = true;
    ExpectOrder(ReorderSurveyTargets({Anomaly(false, 2), inside, Anomaly(true, 2)}, true, false), "201",
                "a survey system inside our borders keeps its place among the rest");
}

static void TestSiteList() {
    std::set<std::string> sites;
    ParseSiteList(kDefaultDangerousSites, sites);
    Expect(sites == std::set<std::string>{"rubricator_digsite", "broken_world_digsite"}, "the default list");
    sites.clear();
    ParseSiteList("# dangerous sites\r\nFoo_Site, bar;baz\tqux # trailing comment, not_a_key\n\"quoted\"\n,,\n", sites);
    Expect(sites == std::set<std::string>{"foo_site", "bar", "baz", "qux", "quoted"},
           "separators, comments, quotes and lower case");
    sites.clear();
    ParseSiteList("", sites);
    ParseSiteList("   \n# only a comment", sites);
    Expect(sites.empty(), "nothing in an empty or comment-only list");
}

static void TestModFiles() {
    const auto mods = ParseEnabledMods(
        R"({"disabled_dlcs":[],"enabled_mods":["mod/ugc_123.mod","mod\/local.mod"],"other":["x.mod"]})");
    Expect(mods == std::vector<std::string>{"mod/ugc_123.mod", "mod/local.mod"}, "enabled_mods, with \\/");
    Expect(ParseEnabledMods(R"({"enabled_mods":[]})").empty(), "no enabled mods");
    Expect(ParseEnabledMods("").empty() && ParseEnabledMods(R"({"enabled_mods":["a.mod")").empty(),
           "missing or cut-off json");

    Expect(ParseModPath("name=\"X\"\npath=\"C:/Steam/workshop/content/281990/123\"\n") ==
               "C:/Steam/workshop/content/281990/123",
           "an absolute path");
    Expect(ParseModPath("version=\"1\"\r\npath = \"mod/local\"\r\n") == "mod/local", "a relative path, spaces");
    Expect(ParseModPath("name=\"Mod with a path in its name\"\narchive=\"x.zip\"\n").empty(),
           "a key ending in path, or none");
    Expect(ParseModPath("remote_file_id=\"1\"\nreplace_path=\"common/x\"\npath=\"mod/y\"\n") == "mod/y",
           "replace_path is not path");
}

static void TestOptions() {
    Options o;
    o.Set("unrelated");
    o.Set("sef_automation_clear_hostiles"); // an earlier draft's key, never released
    Expect(!o.Military() && !o.anomaliesInBorders && !o.anomaliesEasiest && !o.skipDangerousSites,
           "unknown keys set nothing");
    Options picked;
    picked.Set("sef_automation_clear_pirates");
    Expect(!picked.Military() && !picked.Clears(kPirates), "a picked category alone clears nothing");
    Options pirates = picked;
    pirates.Set(kClearInBorders);
    Expect(pirates.Military() && pirates.Clears(kPirates) && !pirates.Clears(kTiyanki) && !pirates.Clears(-1),
           "one category");
    Options all;
    all.Set(kClearInBorders);
    Expect(all.Military() && all.Clears(kAmoebas) && all.Clears(kEmpires) && all.Clearing() == (1u << kCategoryCount) - 1,
           "none picked: every category");
    Options reclaim;
    reclaim.Set(kReclaimOccupied);
    Expect(reclaim.Military() && reclaim.reclaim && reclaim.clear == 0, "reclaim alone is a military option");
    for (const Toggle& t : kToggles)
        o.Set(t.key);
    Expect(o.anomaliesInBorders && o.anomaliesEasiest && o.skipDangerousSites && o.reclaim && o.clearInBorders &&
               o.clear == (1u << kCategoryCount) - 1,
           "every toggle's key sets its option");
    for (int c = 0; c < kCategoryCount; ++c)
        Expect(kToggles[kFirstClearToggle + c].key == kCategories[c].key, "clear toggles follow the categories");
    Expect(kToggles[kReclaimToggle].key == kReclaimOccupied, "reclaim is the last military toggle");
    Expect(kToggles[kArmyReclaimToggle].key == kArmyReclaimPlanets && kToggles[kArmyAttackToggle].key == kArmyAttackPlanets,
           "the army toggles follow");
    Expect(o.armyReclaim && o.armyAttack && o.Army(), "the army toggles set their options");
    Options army;
    army.Set(kArmyAttackPlanets);
    Expect(army.Army() && !army.Military() && !army.armyReclaim, "army options are not military ones");
    std::set<std::string> keys;
    for (const Toggle& t : kToggles) {
        keys.insert(std::string(t.key));
        Expect(t.key.size() + 5 < 64, "keys and their _desc fit what the runtime reads");
    }
    Expect(keys.size() == std::size(kToggles), "keys are distinct");
}

static void TestPower() {
    Expect(PowerAllows(150, 100, 150), "exactly 150%");
    Expect(!PowerAllows(149, 100, 150), "just short of 150%");
    Expect(PowerAllows(1, 100, 0), "ratio 0: any fleet");
    Expect(!PowerAllows(100, 0, 150) && !PowerAllows(0, 100, 150) && !PowerAllows(-5, 1, 100) &&
               !PowerAllows(100, 1, -1),
           "no power on either side, or a negative ratio");
    const int64_t big = INT64_MAX;
    Expect(PowerAllows(big, big / 2, 200), "huge powers, no overflow (equal)");
    Expect(!PowerAllows(big - 2, big / 2, 200), "huge powers, no overflow (short)"); // big/2*2 == big-1
    Expect(PowerAllows(big, big, 100) && !PowerAllows(big - 1, big, 100), "huge powers at 100%");
    uint64_t high, low;
    WideMultiply(UINT64_MAX, UINT64_MAX, high, low);
    Expect(high == UINT64_MAX - 1 && low == 1, "WideMultiply at its largest");
}

static void TestTypes() {
    TypeTable table;
    for (int c = 0; c < kCategoryCount; ++c)
        AddTypes(table, c, kCategories[c].defaultTypes);
    Expect(Classify(table, "amoeba", false, true) == kAmoebas, "amoebas by type");
    Expect(Classify(table, "tiyanki", false, false) == kTiyanki, "tiyanki, not hostile, by type");
    Expect(Classify(table, "pirate", false, true) == kPirates && Classify(table, "marauder_raiders", false, false) == kMarauders,
           "pirates and marauders");
    Expect(Classify(table, "guardian_dragon", false, true) == kLeviathans, "leviathans");
    Expect(Classify(table, "default", true, false) == kEmpires && Classify(table, "swarm", false, true) == kEmpires,
           "an empire at war, a hostile crisis");
    Expect(Classify(table, "default", false, false) == -1 && Classify(table, "", false, false) == -1,
           "neither listed nor hostile");
    Expect(Classify(table, "pirate", true, true) == kPirates, "a listed type keeps its category at war");
    Expect(CategoryByName("other_fauna") == kOtherFauna && CategoryByName("nothing") == -1, "category names");

    const int unknown = AddTypeLines(table, "# a mod's fauna\r\n"
                                            "other_fauna = space_whale, Space_Squid\n"
                                            "tiyanki: amoeba   # moved\n"
                                            "empires = default\n"
                                            "unknown_category = x\n"
                                            "no separator here\n");
    Expect(unknown == 2, "empires and unknown categories are not lists");
    Expect(Classify(table, "space_whale", false, false) == kOtherFauna &&
               Classify(table, "space_squid", false, false) == kOtherFauna,
           "a mod's types, lower-cased");
    Expect(Classify(table, "amoeba", false, true) == kTiyanki, "the last list wins");
    Expect(Classify(table, "default", false, false) == -1 && Classify(table, "x", false, false) == -1,
           "the refused lines add nothing");
}

static void TestWay() {
    Expect(OnTheWay(5, 5, 10), "exactly on the way");
    Expect(OnTheWay(5, 6, 10) && !OnTheWay(5, 7, 10), "up to a tenth longer");
    Expect(!OnTheWay(20, 5, 10), "beyond the target");
    Expect(!OnTheWay(-100000, 5, 10) && !OnTheWay(5, -1, 10) && !OnTheWay(5, 5, -100000), "no route");
    Expect(OnTheWay(0, 10, 10), "where the fleet is (the runtime skips that system)");
    Expect(CanBeat(10, 0, 150) && !CanBeat(0, 0, 150) && CanBeat(15, 10, 150) && !CanBeat(14, 10, 150),
           "CanBeat: nothing to fight, no power, the ratio");
}

static void TestArmies() {
    Options both, reclaim, invade;
    both.Set(kArmyReclaimPlanets);
    both.Set(kArmyAttackPlanets);
    reclaim.Set(kArmyReclaimPlanets);
    invade.Set(kArmyAttackPlanets);
    ArmyPlanet ours;
    ours.ours = ours.enemyController = true;
    ArmyPlanet theirs;
    theirs.enemyController = true;
    Expect(ArmyGoalFor(both, ours) == kArmyReclaim && ArmyGoalFor(both, theirs) == kArmyInvade, "reclaim and invade");
    Expect(ArmyGoalFor(reclaim, theirs) == kArmyNone && ArmyGoalFor(invade, ours) == kArmyNone,
           "each toggle only its own planets");
    ArmyPlanet ally = theirs;
    ally.enemyController = false; // an ally's, or one we already hold
    Expect(ArmyGoalFor(both, ally) == kArmyNone, "planets no enemy controls are left alone");
    ArmyPlanet starbase = ours;
    starbase.enemyStarbase = true;
    ArmyPlanet fleets = theirs;
    fleets.enemyFleets = true;
    Expect(ArmyGoalFor(both, starbase) == kArmyNone && ArmyGoalFor(both, fleets) == kArmyNone,
           "not under an enemy's starbase or near its fleets");

    const int64_t ratio = 3 << 14; // 1.5 in the game's >> 15
    Expect(ArmiesCanWin(150, 100, ratio, 15) && !ArmiesCanWin(149, 100, ratio, 15), "the game's ratio");
    Expect(ArmiesCanWin(1, 0, ratio, 15) && !ArmiesCanWin(0, 0, ratio, 15), "undefended, but armies needed");
    Expect(ArmiesNeed(100, ratio, 15) == 150, "the need is the check's threshold");
}

static void TestSplit() {
    Expect(GroupKey(0x01000a2f) == "sef_ag_01000a2f" && GroupKey(0).size() == 15, "group keys stay inline");
    uint32_t planet = 0;
    Expect(ParseGroupKey(GroupKey(0xfedcba98), planet) && planet == 0xfedcba98, "group keys read back");
    Expect(!ParseGroupKey("sef_ag_0100A2F", planet) && !ParseGroupKey(kArmySplit, planet), "other keys aren't group keys");
    Options o;
    o.Set(kArmySplit);
    o.Set(GroupKey(5));
    o.Set(GroupKey(6));
    Expect(o.armySplit && o.groupPlanets == 2 && !o.Army(), "the split toggle and the group keys");
    Expect(kToggles[kArmySplitToggle].key == kArmySplit, "the split toggle comes after the army toggles");
    Expect(kToggles[kClearInBordersToggle].key == kClearInBorders, "the clear toggle is last");

    // The menus: the main list keeps the switches, the options panel the details.
    auto layout = [](uint8_t fleetClass, bool split) {
        std::string out;
        for (const MenuToggle& t : MenuToggles(fleetClass, true, true, true, split))
            out += (t.detail ? "+" : "") + std::to_string(t.index) + " ";
        return out;
    };
    Expect(layout(kScienceClass, true) == "+0 +1 +2 ", "science ships: all three in the panel");
    std::string military = std::to_string(kClearInBordersToggle) + " " + std::to_string(kReclaimToggle) + " ";
    for (size_t i = kFirstClearToggle; i < kReclaimToggle; ++i)
        military += "+" + std::to_string(i) + " ";
    Expect(layout(kMilitaryClass, true) == military, "military fleets: clear and reclaim, the categories in the panel");
    Expect(layout(kArmyClass, true) == std::to_string(kArmyReclaimToggle) + " " + std::to_string(kArmyAttackToggle) +
                                           " +" + std::to_string(kArmySplitToggle) + " ",
           "army fleets: reclaim and invade, splitting in the panel");
    Expect(layout(kArmyClass, false).find('+') == std::string::npos, "army fleets without splitting: no panel");
    Expect(MenuToggles(kScienceClass, false, true, true, true).empty() && MenuToggles(1, true, true, true, true).empty(),
           "nothing for a class that is off or another class");

    // Ships 50, 40, 30, 20, 10; planets needing 45 and 25: the anchor is the 10. Planet 1 (25) gets
    // the 30, planet 0 (45) the 50; the 40 and 20 go to the smaller margins.
    SplitPlan p = PlanSplit({50, 40, 30, 20, 10}, {45, 25});
    Expect(p.anchor == 4 && p.planets.size() == 2 && p.planets[0] == 1 && p.planets[1] == 0, "the planets needing least first");
    Expect(p.parts.size() == 2 && p.parts[0][0] == 2 && p.parts[1][0] == 0, "the smallest ship that covers each");
    size_t ships = 0;
    for (const auto& part : p.parts)
        ships += part.size();
    Expect(ships == 4, "every ship but the anchor lands");

    // Two ships of 30 for a planet needing 50 when no single ship covers it.
    p = PlanSplit({30, 30, 20, 5}, {50, 20});
    Expect(p.planets.size() == 2 && p.anchor == 3, "several ships for one planet");
    // Not enough for two planets: no split.
    Expect(PlanSplit({30, 20, 5}, {40, 40}).parts.empty(), "one planet covered: no split");
    Expect(PlanSplit({30, 30}, {10, 10}).parts.empty(), "two ships: nothing left for the anchor");
    // A planet nobody can cover is left out, the others still split.
    p = PlanSplit({30, 30, 30, 1}, {20, 1000, 20});
    Expect(p.planets.size() == 2 && p.planets[0] == 0 && p.planets[1] == 2, "uncoverable planets are left out");
}

static void TestChecksum() {
    std::vector<mpchecksum::Setting> off;
    mpchecksum::AddFleetAutomation(false, false, false, 150, 7, off);
    Expect(mpchecksum::Fingerprint(off).empty(), "nothing installed adds nothing to the checksum");
    std::vector<mpchecksum::Setting> a, b, c, d, e;
    mpchecksum::AddFleetAutomation(true, true, false, 150, 7, a);
    mpchecksum::AddFleetAutomation(true, true, false, 150, 8, b);
    mpchecksum::AddFleetAutomation(true, true, false, 200, 7, c);
    mpchecksum::AddFleetAutomation(true, true, true, 150, 7, d);
    mpchecksum::AddFleetAutomation(false, false, true, 150, 7, e);
    const std::string fa = mpchecksum::Fingerprint(a);
    Expect(!fa.empty() && fa != mpchecksum::Fingerprint(b) && fa != mpchecksum::Fingerprint(c) &&
               fa != mpchecksum::Fingerprint(d),
           "other lists, another power ratio or armies give another checksum");
    Expect(!mpchecksum::Fingerprint(e).empty(), "armies alone enter the checksum");
}

int main() {
    TestReorder();
    TestSiteList();
    TestModFiles();
    TestOptions();
    TestPower();
    TestTypes();
    TestWay();
    TestArmies();
    TestSplit();
    TestChecksum();
    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("OK\n");
    return 0;
}
