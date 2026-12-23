// Unit tests for empirequotas_editor.h: writing rules, rewriting the ini, and the tab's screens.
#include <cstdio>

#include "../src/core/ini.h"
#include "../src/galaxy/empirequotas_editor.h"

namespace eq = empirequotas;
using eq::Do;

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++failures;                                                 \
        }                                                               \
    } while (0)

static std::string Again(const char* line) {
    eq::Rule r, r2;
    std::string error;
    if (!eq::ParseRule(line, r, error) || !eq::ParseRule(eq::FormatRule(r), r2, error))
        return "error: " + error;
    CHECK(eq::FormatRule(r2) == eq::FormatRule(r));
    return eq::FormatRule(r);
}

static eq::Catalog TestCatalog() {
    eq::Catalog c;
    c.parts[eq::kEthics] = {{"ethic_militarist", "Militarist"}, {"ethic_xenophobe", "Xenophobe"}};
    c.parts[eq::kAuthority] = {{"auth_corporate", "Corporate"}, {"auth_imperial", "Imperial"}};
    for (int i = 0; i < 90; ++i)
        c.parts[eq::kCivics].push_back({"civic_" + std::to_string(i), "Civic " + std::to_string(i)});
    c.parts[eq::kSpeciesClass] = {{"LITHOID", "Lithoid"}};
    return c;
}

// The cell with this action (and arg), or null.
static const eq::Cell* At(const std::vector<eq::Cell>& cells, Do action, int arg = 0) {
    for (const eq::Cell& c : cells)
        if (c.action == action && c.arg == arg)
            return &c;
    return nullptr;
}

// Cells are inside the panel and none overlap.
static void CheckLayout(eq::Editor& e, const eq::Catalog& catalog) {
    const int sizes[][2] = {{612, 432}, {640, 533}, {800, 770}, {800, 1135}}; // the first: vanilla's lobby
    for (const auto& size : sizes) {
        auto cells = e.Render(size[0], size[1], catalog);
        CHECK(!cells.empty());
        for (size_t i = 0; i < cells.size(); ++i) {
            const auto& a = cells[i].rect;
            CHECK(a.x >= 0 && a.y >= 0 && a.w > 0 && a.h > 0 && a.x + a.w <= size[0] && a.y + a.h <= size[1]);
            for (size_t j = i + 1; j < cells.size(); ++j) {
                const auto& b = cells[j].rect;
                const bool apart = a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
                CHECK(apart);
            }
        }
    }
}

int main() {
    // A rule survives being written.
    CHECK(Again("name=gestalt percent=34 ethics=ethic_gestalt_consciousness") ==
          "name=gestalt percent=34 ethics=ethic_gestalt_consciousness");
    CHECK(Again("percent=12.5 authority=a,b not_species_class=MACHINE,ROBOT max=0") ==
          "max=0 percent=12.5 authority=a,b not_species_class=MACHINE,ROBOT");
    CHECK(Again("min=2 max=3 ethics=a ethics_any=b,c civics_any=d not_civics=e origin=o nomadic=no") ==
          "min=2 max=3 ethics=a ethics_any=b,c civics_any=d not_civics=e origin=o nomadic=no");
    CHECK(Again("percent=0 nomadic=yes") == "percent=0 nomadic=yes");

    // The ini: only the section's own keys change.
    eq::IniSettings s;
    s.enabled = true;
    s.includePlayer = false;
    s.rules = {"min=1 origin=x", "max=0 authority=y"};
    const std::string before = "[a]\r\nenabled=0\r\nrule1=keep\r\n\r\n[Empire_Quotas]\r\n; note\r\nenabled = 0\r\n"
                               "include_player=1\r\nRULE3=old\r\n;rule1=example\r\nrule10=old\r\nsetup_tab=1\r\n\r\n"
                               "[b]\r\nrule1=keep\r\n";
    const std::string after = "[a]\r\nenabled=0\r\nrule1=keep\r\n\r\n[Empire_Quotas]\r\n; note\r\nenabled=1\r\n"
                              "include_player=0\r\nrule1=min=1 origin=x\r\nrule2=max=0 authority=y\r\n;rule1=example\r\n"
                              "setup_tab=1\r\n\r\n[b]\r\nrule1=keep\r\n";
    CHECK(eq::RewriteIni(before, s) == after);
    CHECK(eq::RewriteIni(after, s) == after);
    // No old rules: after the section's last line, before the blank one.
    CHECK(eq::RewriteIni("[empire_quotas]\nenabled=0\n;rule1=example\n\n[b]\nx=1\n", s) ==
          "[empire_quotas]\nenabled=1\n;rule1=example\ninclude_player=0\nrule1=min=1 origin=x\nrule2=max=0 authority=y\n\n[b]\nx=1\n");
    // No section, no file, and a file without a last line end.
    CHECK(eq::RewriteIni("[b]\nx=1", s) == "[b]\nx=1\n\n[empire_quotas]\nenabled=1\ninclude_player=0\nrule1=min=1 origin=x\n"
                                           "rule2=max=0 authority=y\n");
    CHECK(eq::RewriteIni("", s).find("[empire_quotas]\r\nenabled=1\r\n") == 0);
    CHECK(eq::RewriteIni("\xEF\xBB\xBF[empire_quotas]\nenabled=0\n", s).find("\xEF\xBB\xBF[empire_quotas]\nenabled=1\n") == 0);
    ini::File file;
    file.Parse(eq::RewriteIni(before, s));
    CHECK(file.GetInt("empire_quotas", "enabled", 0) == 1);
    CHECK(file.GetString("empire_quotas", "rule2", "") == s.rules[1]);
    CHECK(file.GetString("empire_quotas", "rule3", "none") == "none");
    CHECK(file.GetString("a", "rule1", "") == "keep");

    // The tabs: vanilla has room for a third, UI Overhaul Dynamic does not.
    eq::TabPlaces tabs = eq::PlaceTabs(620, 810, 189, 620, 1260);
    CHECK(!tabs.moved && tabs.x[2] == 1000 && tabs.scale == 1);
    tabs = eq::PlaceTabs(720, 1048, 272, 620, 1420);
    CHECK(tabs.moved && tabs.x[0] >= 620 && tabs.scale > 0.9f && tabs.scale < 1);
    CHECK(tabs.x[1] - tabs.x[0] >= static_cast<int>(272 * tabs.scale) && tabs.x[2] + 272 * tabs.scale <= 1420);

    eq::Catalog names;
    names.parts[eq::kCivics] = {{"k3", "beta"}, {"k2", "Alpha"}, {"k1", "alpha"}, {"k4", "Gamma"}};
    eq::FinishCatalog(names);
    CHECK(names.Name(eq::kCivics, "k1") == "alpha (k1)" && names.Name(eq::kCivics, "k2") == "Alpha (k2)");
    CHECK(names.parts[eq::kCivics][2].name == "beta" && names.parts[eq::kCivics][3].key == "k4");

    eq::Catalog twins;
    twins.parts[eq::kCivics] = {{"civic_machine_warbots", "Warbots"}, {"civic_individual_machine_warbots", "Warbots"},
                                {"civic_replicator", "Replicator"}, {"civic_replicator_machine", "Replicator"}};
    eq::FinishCatalog(twins);
    CHECK(twins.Name(eq::kCivics, "civic_machine_warbots") == "Warbots (machine)");
    CHECK(twins.Name(eq::kCivics, "civic_individual_machine_warbots") == "Warbots (individual machine)");
    CHECK(twins.Name(eq::kCivics, "civic_replicator") == "Replicator (replicator)");
    CHECK(twins.Name(eq::kCivics, "civic_replicator_machine") == "Replicator (replicator machine)");

    // The list, a new quota, and its parts.
    const eq::Catalog catalog = TestCatalog();
    eq::Editor e;
    e.Load({});
    CheckLayout(e, catalog);
    e.Click(Do::Add, 0, catalog);
    CHECK(!e.Changed()); // asks for nothing yet
    CHECK(e.Settings().rules.empty());
    CheckLayout(e, catalog);
    e.Click(Do::Part, eq::kEthics, catalog);
    CheckLayout(e, catalog);
    e.Click(Do::Choose, 0, catalog); // all of
    CHECK(e.Changed() && !e.Changed());
    CHECK(e.Settings().enabled);
    CHECK(e.Settings().rules == std::vector<std::string>{"min=1 ethics=ethic_militarist"});
    e.Click(Do::Choose, 0, catalog); // one of
    CHECK(e.Settings().rules[0] == "min=1 ethics_any=ethic_militarist");
    e.Click(Do::Choose, 0, catalog); // never
    CHECK(e.Settings().rules[0] == "min=1 not_ethics=ethic_militarist");
    e.Click(Do::Choose, 0, catalog); // any
    CHECK(e.Settings().rules.empty());
    CHECK(e.Changed()); // the rule left the ini
    e.Click(Do::Choose, 1, catalog);
    e.Click(Do::Back, 0, catalog);
    e.Click(Do::Part, eq::kAuthority, catalog);
    e.Click(Do::Choose, 1, catalog); // a single part: one of, never, any
    CHECK(e.Settings().rules[0] == "min=1 ethics=ethic_xenophobe authority=auth_imperial");
    e.Click(Do::Choose, 1, catalog);
    CHECK(e.Settings().rules[0] == "min=1 ethics=ethic_xenophobe not_authority=auth_imperial");
    e.Click(Do::Back, 0, catalog);
    // Amounts.
    e.Click(Do::ShareUp, 0, catalog);
    e.Click(Do::ShareUp, 0, catalog);
    e.Click(Do::MinUp, 0, catalog);
    e.Click(Do::MaxUp, 0, catalog);
    CHECK(e.Settings().rules[0] == "min=2 max=2 percent=10 ethics=ethic_xenophobe not_authority=auth_imperial");
    e.Click(Do::MaxDown, 0, catalog); // min follows max down
    CHECK(e.Settings().rules[0].find("min=1 max=1 ") == 0);
    e.Click(Do::MaxDown, 0, catalog);
    CHECK(e.Settings().rules[0].find("max=0 ") == 0);
    e.Click(Do::MaxDown, 0, catalog);
    e.Click(Do::ShareDown, 0, catalog);
    e.Click(Do::ShareDown, 0, catalog);
    e.Click(Do::Nomads, 0, catalog);
    CHECK(e.Settings().rules[0] == "ethics=ethic_xenophobe not_authority=auth_imperial nomadic=yes");
    CheckLayout(e, catalog);
    e.Click(Do::Back, 0, catalog);
    auto cells = e.Render(640, 533, catalog);
    const eq::Cell* row = At(cells, Do::Open, 0);
    CHECK(row && row->text == "no amount set: Nomads, Xenophobe, not Imperial" && row->colour == eq::CellColour::Warn);
    // Deleting takes two clicks in a row.
    e.Click(Do::Open, 0, catalog);
    e.Changed();
    e.Click(Do::Delete, 0, catalog);
    e.Click(Do::MinUp, 0, catalog);
    e.Click(Do::Delete, 0, catalog);
    CHECK(e.Settings().rules.size() == 1);
    e.Click(Do::Delete, 0, catalog);
    CHECK(e.Settings().rules.empty() && e.Changed());

    // Odd shares step to the next multiple of 5.
    e.Load({true, true, {"percent=34 origin=o"}});
    e.Click(Do::Open, 0, catalog);
    e.Click(Do::ShareUp, 0, catalog);
    CHECK(e.Settings().rules[0] == "percent=35 origin=o");
    e.Load({true, true, {"percent=34 origin=o"}});
    e.Click(Do::Open, 0, catalog);
    e.Click(Do::ShareDown, 0, catalog);
    CHECK(e.Settings().rules[0] == "percent=30 origin=o");

    // Paging: every option once, the chosen ones first, the page clamped.
    e.Load({true, true, {"min=1 civics=civic_77 not_civics=gone_civic"}});
    e.Click(Do::Open, 0, catalog);
    e.Click(Do::Part, eq::kCivics, catalog);
    cells = e.Render(640, 533, catalog);
    CHECK(At(cells, Do::Choose, 0) && At(cells, Do::Choose, 0)->text == "All of: Civic 77");
    CHECK(At(cells, Do::Choose, 1) && At(cells, Do::Choose, 1)->text == "Never: gone_civic");
    size_t shown = 0;
    for (int page = 0; page < 20; ++page) {
        cells = e.Render(640, 533, catalog);
        size_t here = 0;
        for (const auto& c : cells)
            here += c.action == Do::Choose;
        if (!At(cells, Do::Choose, static_cast<int>(shown)))
            break;
        shown += here;
        e.Click(Do::NextPage, 0, catalog);
    }
    CHECK(shown == 91);
    CheckLayout(e, catalog);

    // A line that can't be read is kept until deleted.
    e.Load({true, true, {"min=1 origin=o", "bogus"}});
    CHECK(e.Settings().rules[1] == "bogus");
    cells = e.Render(640, 533, catalog);
    CHECK(At(cells, Do::Open, 1) && At(cells, Do::Open, 1)->colour == eq::CellColour::Bad);
    e.Click(Do::Open, 1, catalog);
    CheckLayout(e, catalog);
    e.Click(Do::ShareUp, 0, catalog);
    CHECK(!e.Changed());
    e.Click(Do::Delete, 0, catalog);
    e.Click(Do::Delete, 0, catalog);
    CHECK(e.Settings().rules.size() == 1);

    // In a lobby: the host's own quotas, and for the others the host's as sent, to read only.
    const eq::IniSettings sent = {true, false, {"min=1 origin=o", "max=0 civics=civic_1"}};
    eq::IniSettings got;
    CHECK(eq::ReadHostText(eq::MakeHostText(sent), got) && got.enabled && !got.includePlayer && got.rules == sent.rules);
    CHECK(eq::ReadHostText(eq::MakeHostText({}), got) && !got.enabled && got.includePlayer && got.rules.empty());
    for (const char* bad : {"", "sef-quotas-1 ", "sef-quotas-1 1 1", "sef-quotas-1 2 1\n", "sef-quotas-2 1 1\n",
                            "sef-quotas-1 1 1\nmin=1 origin=o"})
        CHECK(!eq::ReadHostText(bad, got));
    e.SetPlace(eq::Place::Guest);
    e.Load(sent);
    CheckLayout(e, catalog);
    cells = e.Render(612, 432, catalog);
    CHECK(cells.size() == 5);
    for (const auto& c : cells)
        CHECK(c.action == Do::Nothing);
    for (Do action : {Do::Toggle, Do::Player, Do::Add, Do::Open})
        e.Click(action, 0, catalog);
    CHECK(!e.Changed() && e.Settings().rules == sent.rules && e.Settings().enabled && e.Render(612, 432, catalog).size() == 5);
    e.SetPlace(eq::Place::Host);
    e.Load(sent);
    CHECK(At(e.Render(612, 432, catalog), Do::Player)->text == "Players' random: No");
    CHECK(eq::Overlap({1080, 35, 142, 34}, {1000, 50, 189, 37}) && !eq::Overlap({1080, 16, 142, 34}, {1000, 50, 189, 37}));

    // Many quotas: paged, no more than the ini has lines for.
    eq::IniSettings many;
    many.rules.assign(eq::kMaxRuleLines, "min=1 origin=a_rather_long_origin_key civics=civic_1,civic_2,civic_3,civic_4,civic_5");
    e.Load(many);
    CheckLayout(e, catalog);
    cells = e.Render(640, 533, catalog);
    CHECK(!At(cells, Do::Add));
    CHECK(At(cells, Do::Open, 0)->text.size() < 90);

    printf(failures ? "%d failures\n" : "empirequotas_editor_test: ok\n", failures);
    return failures ? 1 : 0;
}
