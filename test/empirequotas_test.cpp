// Unit tests for empirequotas.h: rule parsing, quota targets, slot assignment, exclusions for full
// rules, species class choice and matching.
#include <cstdio>

#include "../src/galaxy/empirequotas.h"

namespace eq = empirequotas;

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++failures;                                                 \
        }                                                               \
    } while (0)

static eq::Rule R(const char* line) {
    eq::Rule r;
    std::string error;
    if (!eq::ParseRule(line, r, error))
        printf("FAIL parse '%s': %s\n", line, error.c_str()), ++failures;
    return r;
}

static bool Bad(const char* line) {
    eq::Rule r;
    std::string error;
    return !eq::ParseRule(line, r, error) && !error.empty();
}

static int Count(const eq::Plan& p, int rule) {
    int n = 0;
    for (const eq::SlotPlan& s : p.slots)
        n += s.rule == rule;
    return n;
}

int main() {
    // Parsing: lists, any/all/not, counts, percent.
    {
        eq::Rule r = R("name=purge min=1 max=2 percent=12.5% civics=civic_fanatic_purifiers,civic_x "
                       "ethics_any=ethic_xenophobe,ethic_fanatic_xenophobe not_species_class=MACHINE,ROBOT "
                       "authority=auth_dictatorial,auth_imperial");
        CHECK(r.name == "purge" && r.min == 1 && r.max == 2 && r.percent == 12.5);
        CHECK(r.want.all[eq::kCivics].size() == 2 && r.want.any[eq::kCivics].empty());
        CHECK(r.want.any[eq::kEthics].size() == 2 && r.want.all[eq::kEthics].empty());
        CHECK(r.want.none[eq::kSpeciesClass].size() == 2);
        CHECK(r.want.any[eq::kAuthority].size() == 2); // single part: one of them
        CHECK(R("  ethics=a,a,b  ").want.all[eq::kEthics].size() == 2);
    }
    CHECK(Bad("percent=50"));                   // asks for nothing
    CHECK(Bad("percent=150 ethics=a"));
    CHECK(Bad("min=3 max=2 ethics=a"));
    CHECK(Bad("min=-1 ethics=a"));
    CHECK(Bad("colour=red"));
    CHECK(Bad("authority_any=a"));              // _any only for ethics and civics
    CHECK(Bad("not_ethics_any=a"));
    CHECK(Bad("ethics="));
    CHECK(Bad("ethics=a not_ethics=a"));
    CHECK(Bad("origin=o not_origin=o"));
    CHECK(Bad("justaword"));

    // Matching.
    {
        eq::Rule r = R("ethics=ethic_gestalt_consciousness not_species_class=MACHINE");
        eq::Design hive;
        hive.parts[eq::kEthics] = {"ethic_gestalt_consciousness"};
        hive.parts[eq::kSpeciesClass] = {"MAM"};
        eq::Design machine = hive;
        machine.parts[eq::kSpeciesClass] = {"MACHINE"};
        CHECK(eq::Matches(r.want, hive));
        CHECK(!eq::Matches(r.want, machine));
        eq::Design none;
        CHECK(!eq::Matches(r.want, none));
        CHECK(eq::Matches(R("civics_any=a,b").want, [] {
            eq::Design d;
            d.parts[eq::kCivics] = {"x", "b"};
            return d;
        }()));
    }

    // Targets: 50% of 10 = 5, 10% = 1, 20% = 2, min 1 = 1; the rest stays free.
    {
        std::vector<eq::Rule> rules = {R("percent=50 ethics=g"), R("percent=10 authority=d"),
                                       R("percent=20 species_class=LITHOID origin=o"), R("min=1 civics=p")};
        eq::Plan p = eq::MakePlan(10, rules, 1);
        CHECK(p.slots.size() == 10);
        CHECK(Count(p, 0) == 5 && Count(p, 1) == 1 && Count(p, 2) == 2 && Count(p, 3) == 1 && Count(p, -1) == 1);
        CHECK(p.notes.empty());
        for (const eq::SlotPlan& s : p.slots) {
            if (s.rule == 2)
                CHECK(s.fill[eq::kSpeciesClass].size() == 1 && s.fill[eq::kOrigin].size() == 1);
            if (s.rule == 0)
                CHECK(s.fill[eq::kEthics].size() == 1 && s.fill[eq::kEthics][0] == "g");
        }
        // The same seed gives the same plan; another seed moves the rules around.
        eq::Plan q = eq::MakePlan(10, rules, 1);
        bool same = true;
        for (int i = 0; i < 10; ++i)
            same = same && p.slots[i].rule == q.slots[i].rule;
        CHECK(same);
        bool moved = false;
        for (uint64_t seed = 2; seed < 20 && !moved; ++seed) {
            eq::Plan o = eq::MakePlan(10, rules, seed);
            for (int i = 0; i < 10; ++i)
                moved = moved || o.slots[i].rule != p.slots[i].rule;
        }
        CHECK(moved);
    }

    // Too few slots: minimums first in rule order, then targets; a note for each rule cut short.
    {
        std::vector<eq::Rule> rules = {R("percent=100 ethics=a"), R("min=2 ethics=b")};
        eq::Plan p = eq::MakePlan(3, rules, 7);
        CHECK(Count(p, 1) == 2 && Count(p, 0) == 1);
        CHECK(p.notes.size() == 1);
        eq::Plan none = eq::MakePlan(0, rules, 7);
        CHECK(none.slots.empty());
    }

    // Rounding and max: 3 of 7 at 40% (2.8), capped at max 2.
    {
        eq::Plan p = eq::MakePlan(7, {R("percent=40 ethics=a")}, 3);
        CHECK(Count(p, 0) == 3);
        p = eq::MakePlan(7, {R("percent=40 max=2 ethics=a")}, 3);
        CHECK(Count(p, 0) == 2);
    }

    // A full rule with one part excludes it from every other empire; max=0 forbids it everywhere.
    {
        eq::Plan p = eq::MakePlan(5, {R("max=0 ethics=ethic_gestalt_consciousness")}, 4);
        CHECK(Count(p, -1) == 5);
        for (const eq::SlotPlan& s : p.slots)
            CHECK(s.none[eq::kEthics].size() == 1 && s.none[eq::kEthics][0] == "ethic_gestalt_consciousness");
        p = eq::MakePlan(4, {R("max=1 percent=100 origin=o1,o2"), R("percent=50 civics=c")}, 4);
        CHECK(Count(p, 0) == 1 && Count(p, 1) == 2);
        for (const eq::SlotPlan& s : p.slots) {
            if (s.rule == 0)
                CHECK(s.none[eq::kOrigin].empty() && s.fill[eq::kOrigin].size() == 1);
            else
                CHECK(s.none[eq::kOrigin].size() == 2);
        }
        p = eq::MakePlan(3, {R("nomadic=yes max=0 authority=auth_corporate"),
                             R("nomadic=no min=1 max=1 ethics=a")}, 4, {1, 0, 0});
        CHECK(p.slots[0].none[eq::kAuthority].size() == 1 && p.slots[0].none[eq::kEthics].empty());
        for (int i : {1, 2}) {
            CHECK(p.slots[i].none[eq::kAuthority].empty());
            CHECK(p.slots[i].none[eq::kEthics].empty() == (p.slots[i].rule == 1));
        }
        // Several parts: not enforceable outside, noted.
        p = eq::MakePlan(3, {R("max=0 ethics=a authority=b")}, 4);
        CHECK(p.notes.size() == 1);
        for (const eq::SlotPlan& s : p.slots)
            CHECK(s.none[eq::kEthics].empty());
        // A clash: rule 2 must have what full rule 1 excludes; rule 2 keeps it, with a note.
        p = eq::MakePlan(2, {R("max=0 ethics=a"), R("percent=100 ethics=a,b")}, 4);
        CHECK(Count(p, 1) == 2 && !p.notes.empty());
        for (const eq::SlotPlan& s : p.slots)
            CHECK(s.none[eq::kEthics].empty());
    }

    // Species class: keep the game's when allowed, else a rule's, else another allowed class.
    {
        eq::Random rng(5);
        eq::SlotPlan s;
        CHECK(eq::ChooseClass(s, "MAM", {"MAM", "REP"}, rng) == "MAM");
        s.none[eq::kSpeciesClass] = {"MACHINE"};
        CHECK(eq::ChooseClass(s, "MAM", {}, rng) == "MAM");
        CHECK(eq::ChooseClass(s, "MACHINE", {"MACHINE", "REP"}, rng) == "REP");
        CHECK(eq::ChooseClass(s, "MACHINE", {"MACHINE"}, rng).empty());
        s.fill[eq::kSpeciesClass] = {"LITHOID"};
        CHECK(eq::ChooseClass(s, "MAM", {}, rng) == "LITHOID");
    }

    // The class a slot's other parts need or rule out.
    {
        auto fit = [](int part, const char* key, bool machineAge, bool exclude = false) {
            eq::SlotPlan s;
            (exclude ? s.none : s.fill)[part] = {key};
            eq::FitClass(s, machineAge);
            return s;
        };
        auto needs = [](const eq::SlotPlan& s) { return s.fill[eq::kSpeciesClass] == eq::Keys{"MACHINE"}; };
        auto forbids = [](const eq::SlotPlan& s) { return s.none[eq::kSpeciesClass] == eq::Keys{"MACHINE"}; };
        for (bool age : {false, true}) {
            CHECK(needs(fit(eq::kAuthority, "auth_machine_intelligence", age)));
            CHECK(needs(fit(eq::kCivics, "civic_machine_servitor", age)));
            CHECK(forbids(fit(eq::kAuthority, "auth_hive_mind", age)));
            CHECK(forbids(fit(eq::kCivics, "civic_hive_ascetic", age)));
            CHECK(forbids(fit(eq::kAuthority, "auth_democratic", age)) == !age);
            CHECK(forbids(fit(eq::kEthics, "ethic_pacifist", age)) == !age);
            CHECK(forbids(fit(eq::kEthics, "ethic_gestalt_consciousness", age, true)) == !age);
            const eq::SlotPlan either = fit(eq::kEthics, "ethic_gestalt_consciousness", age);
            CHECK(!needs(either) && !forbids(either));
        }
        eq::SlotPlan named;
        named.fill[eq::kAuthority] = {"auth_hive_mind"};
        named.fill[eq::kSpeciesClass] = {"MACHINE"}; // as the rule says, even if the game can't
        eq::FitClass(named, true);
        CHECK(needs(named) && named.none[eq::kSpeciesClass].empty());
    }

    // nomadic=: parsed, matched, and kept to slots of its kind, before rules for either kind.
    {
        CHECK(R("nomadic=yes").want.nomadic == 1 && R("nomadic=no ethics=a").want.nomadic == 0);
        CHECK(R("ethics=a").want.nomadic == -1);
        CHECK(Bad("nomadic=maybe"));
        eq::Design d;
        d.nomadic = 1;
        CHECK(!eq::Matches(R("nomadic=no").want, d) && eq::Matches(R("nomadic=yes").want, d));
        d.nomadic = -1;
        CHECK(eq::Matches(R("nomadic=no").want, d));
        // 10 slots, 2 nomads: a rule for either kind first in order must not take the 8 others' places.
        std::vector<int> nomad = {0, 1, 0, 0, 0, 0, 1, 0, 0, 0};
        std::vector<eq::Rule> rules = {R("min=2 ethics=x")};
        for (int i = 0; i < 7; ++i)
            rules.push_back(R("min=1 nomadic=no ethics=y"));
        rules.push_back(R("min=1 nomadic=yes ethics=z"));
        for (uint64_t seed = 1; seed < 40; ++seed) {
            eq::Plan p = eq::MakePlan(10, rules, seed, nomad);
            CHECK(p.notes.empty());
            for (int i = 0; i < 10; ++i) {
                int r = p.slots[i].rule;
                CHECK(r >= 0);
                if (r >= 1 && r <= 7)
                    CHECK(nomad[i] == 0);
                if (r == 8)
                    CHECK(nomad[i] == 1);
            }
        }
        // Percent counts only the slots of the rule's kind: 50% of the 2 nomads is 1.
        eq::Plan p = eq::MakePlan(10, {R("percent=50 nomadic=yes ethics=a")}, 3, nomad);
        CHECK(Count(p, 0) == 1);
    }

    if (failures == 0)
        printf("empirequotas_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
