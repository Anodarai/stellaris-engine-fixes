// Unit tests for outlinerwars.h: the Wars group's rows and text.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/interface/outlinerwars/outlinerwars.h"

using namespace outlinerwars;

static int g_failures = 0;

static void Expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        printf("FAIL %s\n", what);
    }
}

static void ExpectText(const std::string& got, const std::string& want, const char* what) {
    if (got != want) {
        ++g_failures;
        printf("FAIL %s: got \"%s\", want \"%s\"\n", what, got.c_str(), want.c_str());
    }
}

static Item MakeItem(Kind kind, const char* text, int64_t order, uint32_t id = 1) {
    Item item;
    item.kind = kind;
    item.text = text;
    item.order = order;
    item.id = id;
    item.target = kind == Kind::Fleet || kind == Kind::Incoming ? Target::Fleet : Target::System;
    return item;
}

static std::vector<Block> SampleBlocks() {
    Block war;
    war.warId = 7;
    war.title = "Border War";
    war.summary = Summary(25000, 50000);
    war.items.push_back(MakeItem(Kind::Claim, "Alpha", 0));
    war.items.push_back(MakeItem(Kind::Fleet, "Weak", 10));
    war.items.push_back(MakeItem(Kind::Battle, "Sol", 0));
    war.items.push_back(MakeItem(Kind::Fleet, "Strong", 30));
    war.items.push_back(MakeItem(Kind::Fleet, "Middle", 20));
    Block hostile;
    hostile.title = "Hostile";
    hostile.items.push_back(MakeItem(Kind::Fleet, "Space amoeba", 5));
    return {war, hostile};
}

static void TestRows() {
    auto rows = BuildRows(SampleBlocks(), {});
    std::vector<std::pair<Kind, std::string>> want = {
        {Kind::War, "Border War"},
        {Kind::Summary, "Exhaustion"},
        {Kind::Section, "Battles"},
        {Kind::Battle, "Sol"},
        {Kind::Section, "Enemy fleets"},
        {Kind::Fleet, "Strong"},
        {Kind::Fleet, "Middle"},
        {Kind::Fleet, "Weak"},
        {Kind::Section, "Claims"},
        {Kind::Claim, "Alpha"},
        {Kind::War, "Hostile"},
        {Kind::Section, "Enemy fleets"},
        {Kind::Fleet, "Space amoeba"},
    };
    Expect(rows.size() == want.size(), "row count");
    for (size_t i = 0; i < rows.size() && i < want.size(); ++i) {
        Expect(rows[i].kind == want[i].first, "row kind");
        ExpectText(Plain(rows[i].text), want[i].second, "row text");
    }
    if (rows.size() > 4) {
        ExpectText(rows[4].detail, "3", "section count");
        Expect(rows[3].warId == 7 && rows[12 < rows.size() ? 12 : 0].warId == kHostileBlock, "row war ids");
        Expect(rows[0].id == 7, "war row id");
        ExpectText(Plain(rows[0].detail), "-", "open title");
        ExpectText(Plain(rows[1].detail), "25%/50%", "exhaustion");
        ExpectText(rows[1].detail, "\x11G25%\x11!/\x11Y50%\x11!", "exhaustion colours");
        ExpectText(rows[0].text, "\x11HBorder War\x11!", "war title colour");
        ExpectText(rows[10].text, "\x11RHostile\x11!", "hostile title colour");
        ExpectText(rows[4].text, "\x11PEnemy fleets\x11!", "section colour");
    }
}

static void TestCollapsed() {
    auto rows = BuildRows(SampleBlocks(), {CollapseKey(7, Kind::War)});
    Expect(rows.size() == 4, "collapsed row count");
    if (rows.size() == 4) {
        ExpectText(Plain(rows[0].text), "Border War", "collapsed title");
        ExpectText(Plain(rows[0].detail), "+5", "collapsed count");
        Expect(rows[1].kind == Kind::War && rows[1].warId == kHostileBlock, "hostile follows");
    }
    auto none = BuildRows({}, {});
    Expect(none.empty(), "no blocks, no rows");
    Block empty;
    empty.warId = 3;
    empty.title = "Quiet";
    auto quiet = BuildRows({empty}, {CollapseKey(3, Kind::War)});
    Expect(quiet.size() == 1, "empty collapsed");
    if (!quiet.empty())
        ExpectText(Plain(quiet[0].detail), "+", "empty collapsed title has no count");
}

static void TestTrim() {
    Block block;
    block.warId = 9;
    block.title = "Big";
    for (int i = 0; i < 5; ++i)
        block.items.push_back(MakeItem(Kind::Fleet, ("f" + std::to_string(i)).c_str(), i));
    block.items.push_back(MakeItem(Kind::Claim, "c", 0));
    TrimItems(block, 3);
    Expect(block.items.size() == 4, "trim keeps 3 fleets and the claim");
    Expect(block.more[static_cast<size_t>(Kind::Fleet)] == 2, "trim counts the rest");
    Expect(ItemCount(block) == 6, "item count includes dropped");
    auto rows = BuildRows({block}, {});
    // title, section, f4 f3 f2, "2 more", section, claim
    Expect(rows.size() == 8, "trimmed row count");
    if (rows.size() == 8) {
        ExpectText(rows[1].detail, "5", "section counts dropped items");
        ExpectText(rows[2].text, "f4", "strongest kept first");
        ExpectText(Plain(rows[5].text), "2 more", "more row");
    }
    auto collapsed = BuildRows({block}, {CollapseKey(9, Kind::War)});
    if (!collapsed.empty())
        ExpectText(Plain(collapsed[0].detail), "+6", "collapsed count includes dropped");
}

static void TestCollapsedSection() {
    // Enemy fleets closed in war 7: its heading stays, with "+3", and its items go.
    auto rows = BuildRows(SampleBlocks(), {CollapseKey(7, Kind::Fleet)});
    Expect(rows.size() == 10, "closed section row count");
    if (rows.size() == 10) {
        Expect(rows[4].kind == Kind::Section && rows[4].id == static_cast<uint32_t>(Kind::Fleet), "section row id");
        ExpectText(Plain(rows[4].detail), "+3", "closed section count");
        Expect(rows[5].kind == Kind::Section, "next section follows");
        Expect(rows[8].kind == Kind::Section && rows[9].kind == Kind::Fleet, "other war's section stays open");
    }
    Expect(rows.size() > 2 && rows[2].id == static_cast<uint32_t>(Kind::Battle), "open section id");
    Expect(CollapseKey(7, Kind::War) != CollapseKey(7, Kind::Fleet) &&
               CollapseKey(kHostileBlock, Kind::Fleet) != CollapseKey(7, Kind::Fleet),
           "keys differ");
}

static void TestFormats() {
    ExpectText(FormatPower(-5), "0", "negative power");
    ExpectText(FormatPower(950LL * 32768), "950", "power");
    ExpectText(FormatPower(12345LL * 32768), "12.3k", "power k");
    ExpectText(FormatPower(4560000LL * 32768), "4.56M", "power M");
    ExpectText(FormatPower(7000000000LL * 32768), "7.00B", "power B");
    ExpectText(FormatPercent(0), "0%", "percent 0");
    ExpectText(FormatPercent(100000), "100%", "percent 100");
    ExpectText(FormatPercent(12345), "12%", "percent round down");
    ExpectText(FormatPercent(12500), "13%", "percent round half up");
    ExpectText(FormatPercent(-1), "0%", "percent negative");
    ExpectText(FormatPercent(288), "<1%", "percent tiny");
    ExpectText(FormatPercent(500), "1%", "percent half rounds up");
    ExpectText(Paint('R', "x"), "\x11Rx\x11!", "paint");
    ExpectText(Paint('R', ""), "", "paint nothing");
    ExpectText(Plain("\x11Ra\x11!b\x11Gc\x11!"), "abc", "plain");
    Expect(ExhaustionColour(0, true) == 'G' && ExhaustionColour(50000, true) == 'Y' &&
               ExhaustionColour(90000, true) == 'R' && ExhaustionColour(90000, false) == 'G',
           "exhaustion colours");
    Item battle = MakeItem(Kind::PastBattle, "Sol", 0);
    battle.detail = "won";
    battle.value = 1;
    ExpectText(ItemDetail(battle), "\x11Gwon\x11!", "won is green");
    battle.value = 0;
    ExpectText(ItemDetail(battle), "\x11Rwon\x11!", "lost is red");
    // The epoch is 43,800,000 hours before 0.01.01.
    ExpectText(FormatDate(43800000), "0.01.01", "date epoch");
    ExpectText(FormatDate(43800000 + (2200 * 360 + 31) * 24), "2200.02.02", "date");
    ExpectText(FormatDate(43800000 + (2450 * 360 + 359) * 24 + 23), "2450.12.30", "date last hour of year");
}

int main() {
    TestRows();
    TestCollapsed();
    TestTrim();
    TestCollapsedSection();
    TestFormats();
    if (g_failures) {
        printf("%d failures\n", g_failures);
        return 1;
    }
    printf("outlinerwars_test: ok\n");
    return 0;
}
