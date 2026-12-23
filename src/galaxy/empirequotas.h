// [empire_quotas]: rules for the random empires of a new galaxy, without game access.
//
// A rule is one line of `key=value` words (empirequotas_runtime.inl reads rule1, rule2, ... from the ini):
//
//   rule1 = name=gestalt percent=50 ethics=ethic_gestalt_consciousness
//   rule2 = percent=10 authority=auth_dictatorial not_species_class=MACHINE,ROBOT
//   rule3 = percent=20 species_class=LITHOID origin=origin_post_apocalyptic
//   rule4 = min=1 civics=civic_fanatic_purifiers
//
// What an empire must have, per part of its design:
//   ethics=a,b         every one of them          ethics_any=a,b   at least one       not_ethics=a,b   none
//   authority=a,b      one of them                                                     not_authority=a,b
//   civics=a,b         every one of them          civics_any=a,b   at least one       not_civics=a,b
//   origin=a,b         one of them                                                     not_origin=a,b
//   species_class=a,b  one of them                                                     not_species_class=a,b
//   nomadic=yes|no     only nomad empires, or none (the galaxy setup's num_nomad_empires)
// How many empires: min=N, max=N, percent=P (of the random empires; 0-100, decimals allowed). The
// target is percent of them rounded, raised to min and lowered to max; with neither percent nor min,
// a rule only limits (max). name=... labels the rule in the log.
//
// Plan(): each random empire gets at most one rule, minimums first, then the rest of each target, at
// random positions; rules with nomadic= before the others (each group in rule order), only on slots of
// their kind. The game then makes each empire: its required parts are
// filled in before the game's own government solver runs (one at random where a rule allows several),
// and its excluded parts are taken out of what the solver may choose (empirequotas_runtime.inl).
// An empire that got no rule, or another rule, must not take a rule past its max: for a rule with one
// required part (one ethic, or one list of authorities, origins, civics or species classes) the plan
// excludes it from other eligible empires once full. A max on a rule with several parts
// can't be enforced that way; Plan() says so in its notes and the log reports what came out.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace empirequotas {

enum Part { kEthics, kAuthority, kCivics, kOrigin, kSpeciesClass, kParts };

inline const char* PartName(int part) {
    static const char* const names[kParts] = {"ethics", "authority", "civics", "origin", "species_class"};
    return part >= 0 && part < kParts ? names[part] : "?";
}

// Parts an empire has several of: a rule can require all of a list there, not just one.
inline bool IsMulti(int part) { return part == kEthics || part == kCivics; }

using Keys = std::vector<std::string>;

struct Criterion {
    Keys all[kParts];  // must have every one (only ethics and civics)
    Keys any[kParts];  // must have at least one (for single parts: be one of them)
    Keys none[kParts]; // must have none
    int nomadic = -1;  // 1: a nomad empire, 0: not one, -1: either

    bool Empty() const {
        if (nomadic >= 0)
            return false;
        for (int p = 0; p < kParts; ++p)
            if (!all[p].empty() || !any[p].empty() || !none[p].empty())
                return false;
        return true;
    }
};

struct Rule {
    std::string name;
    Criterion want;
    int min = 0;
    int max = -1;       // -1: no limit
    double percent = -1; // -1: none
};

// What a generated empire has, by key.
struct Design {
    Keys parts[kParts]; // single parts hold one key (or none)
    int nomadic = -1;   // 1: nomad, 0: not, -1: not known
};

inline bool Has(const Keys& keys, std::string_view key) {
    return std::find(keys.begin(), keys.end(), key) != keys.end();
}

inline bool Matches(const Criterion& c, const Design& d) {
    if (c.nomadic >= 0 && d.nomadic >= 0 && c.nomadic != d.nomadic)
        return false;
    for (int p = 0; p < kParts; ++p) {
        for (const std::string& k : c.all[p])
            if (!Has(d.parts[p], k))
                return false;
        if (!c.any[p].empty()) {
            bool one = false;
            for (const std::string& k : c.any[p])
                one = one || Has(d.parts[p], k);
            if (!one)
                return false;
        }
        for (const std::string& k : c.none[p])
            if (Has(d.parts[p], k))
                return false;
    }
    return true;
}

// --- Parsing --------------------------------------------------------------------------------

namespace detail {

inline std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t'))
        s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
        s.remove_suffix(1);
    return s;
}

inline Keys SplitList(std::string_view s) {
    Keys out;
    while (!s.empty()) {
        size_t comma = s.find(',');
        std::string_view item = Trim(s.substr(0, comma));
        if (!item.empty() && !Has(out, item))
            out.emplace_back(item);
        if (comma == std::string_view::npos)
            break;
        s.remove_prefix(comma + 1);
    }
    return out;
}

inline bool ParseCount(std::string_view s, int& out) {
    if (s.empty() || s.size() > 6)
        return false;
    int v = 0;
    for (char c : s) {
        if (c < '0' || c > '9')
            return false;
        v = v * 10 + (c - '0');
    }
    out = v;
    return true;
}

inline bool ParsePercent(std::string_view s, double& out) {
    if (!s.empty() && s.back() == '%')
        s.remove_suffix(1);
    if (s.empty() || s.size() > 12)
        return false;
    std::string text(s);
    char* end = nullptr;
    double v = strtod(text.c_str(), &end);
    if (end != text.c_str() + text.size() || !(v >= 0 && v <= 100))
        return false;
    out = v;
    return true;
}

} // namespace detail

// One rule from its line; false with `error` set when a word is not understood.
inline bool ParseRule(std::string_view line, Rule& rule, std::string& error) {
    rule = Rule{};
    line = detail::Trim(line);
    while (!line.empty()) {
        size_t space = line.find_first_of(" \t");
        std::string_view word = line.substr(0, space);
        line = space == std::string_view::npos ? std::string_view{} : detail::Trim(line.substr(space));
        size_t eq = word.find('=');
        if (eq == std::string_view::npos || eq == 0) {
            error = "expected key=value, got '" + std::string(word) + "'";
            return false;
        }
        std::string_view key = word.substr(0, eq), value = word.substr(eq + 1);
        if (key == "name") {
            rule.name = std::string(value);
            continue;
        }
        if (key == "min" || key == "max") {
            int n = 0;
            if (!detail::ParseCount(value, n)) {
                error = std::string(key) + " needs a whole number, got '" + std::string(value) + "'";
                return false;
            }
            (key == "min" ? rule.min : rule.max) = n;
            continue;
        }
        if (key == "nomadic") {
            if (value != "yes" && value != "no") {
                error = "nomadic needs yes or no, got '" + std::string(value) + "'";
                return false;
            }
            rule.want.nomadic = value == "yes";
            continue;
        }
        if (key == "percent") {
            if (!detail::ParsePercent(value, rule.percent)) {
                error = "percent needs 0-100, got '" + std::string(value) + "'";
                return false;
            }
            continue;
        }
        bool negate = key.substr(0, 4) == "not_";
        std::string_view base = negate ? key.substr(4) : key;
        bool any = false;
        if (base.size() > 4 && base.substr(base.size() - 4) == "_any") {
            any = true;
            base.remove_suffix(4);
        }
        int part = -1;
        for (int p = 0; p < kParts; ++p)
            if (base == PartName(p))
                part = p;
        if (part < 0 || (any && (negate || !IsMulti(part)))) {
            error = "unknown key '" + std::string(key) + "'";
            return false;
        }
        Keys keys = detail::SplitList(value);
        if (keys.empty()) {
            error = std::string(key) + " needs at least one key";
            return false;
        }
        Keys& into = negate ? rule.want.none[part] : (any || !IsMulti(part)) ? rule.want.any[part] : rule.want.all[part];
        for (std::string& k : keys)
            if (!Has(into, k))
                into.push_back(std::move(k));
    }
    if (rule.want.Empty()) {
        error = "the rule asks for nothing";
        return false;
    }
    if (rule.max >= 0 && rule.min > rule.max) {
        error = "min is above max";
        return false;
    }
    for (int p = 0; p < kParts; ++p) {
        for (const std::string& k : rule.want.none[p]) {
            if (Has(rule.want.all[p], k) || (Has(rule.want.any[p], k) && rule.want.any[p].size() == 1)) {
                error = std::string(PartName(p)) + " both requires and excludes " + k;
                return false;
            }
        }
    }
    return true;
}

// --- Randomness -----------------------------------------------------------------------------

// splitmix64: the plan is the same for the same seed (the game's galaxy seed).
struct Random {
    uint64_t state;
    explicit Random(uint64_t seed) : state(seed) {}
    uint64_t Next() {
        uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    // In [0, n); n > 0.
    size_t Below(size_t n) { return static_cast<size_t>(Next() % n); }
};

// --- Planning -------------------------------------------------------------------------------

// What one empire is given: a rule (or none), the parts to fill in and the parts to exclude.
struct SlotPlan {
    int rule = -1;
    Keys fill[kParts]; // single parts: at most one key
    Keys none[kParts];
};

struct Plan {
    std::vector<SlotPlan> slots;
    std::vector<int> target;   // per rule: how many empires were given it
    std::vector<int> wanted;   // per rule: its target before slots ran out
    std::vector<std::string> notes;
};

namespace detail {

// The one part a rule requires, if it requires exactly one (for excluding it elsewhere): part and keys
// that every match has at least one of.
inline bool SinglePart(const Criterion& c, int& part, Keys& keys) {
    int found = -1;
    for (int p = 0; p < kParts; ++p) {
        size_t n = c.all[p].size() + (c.any[p].empty() ? 0 : 1);
        if (n == 0)
            continue;
        if (n > 1 || found >= 0)
            return false;
        found = p;
    }
    if (found < 0)
        return false;
    part = found;
    keys = c.all[found].empty() ? c.any[found] : c.all[found];
    return true;
}

inline void AddUnique(Keys& into, const Keys& keys) {
    for (const std::string& k : keys)
        if (!Has(into, k))
            into.push_back(k);
}

} // namespace detail

// `slots` random empires, `rules` in order. `nomad` (per slot: 1 nomad, 0 not, -1 or missing: not known)
// keeps rules with nomadic= to the slots of their kind. `seed` makes it repeatable.
inline Plan MakePlan(int slots, const std::vector<Rule>& rules, uint64_t seed, const std::vector<int>& nomad = {}) {
    Plan plan;
    plan.slots.resize(slots > 0 ? slots : 0);
    plan.target.assign(rules.size(), 0);
    plan.wanted.assign(rules.size(), 0);
    if (slots <= 0)
        return plan;
    Random rng(seed);
    auto eligible = [&](size_t r, int slot) {
        int want = rules[r].want.nomadic;
        int kind = static_cast<size_t>(slot) < nomad.size() ? nomad[slot] : -1;
        return want < 0 || kind < 0 || want == kind;
    };

    // Targets: percent of the empires the rule may go to, rounded, at least min, at most max.
    for (size_t r = 0; r < rules.size(); ++r) {
        const Rule& rule = rules[r];
        int pool = 0;
        for (int i = 0; i < slots; ++i)
            pool += eligible(r, i);
        int t = rule.percent >= 0 ? static_cast<int>(std::floor(rule.percent * pool / 100.0 + 0.5)) : 0;
        t = (std::max)(t, rule.min);
        if (rule.max >= 0)
            t = (std::min)(t, rule.max);
        plan.wanted[r] = t;
    }

    // Random positions: a shuffled slot order, from which each rule takes the first free slots it may
    // have. Minimums first, then the rest of each target; within each, rules with nomadic= before the
    // others (so a rule for either kind does not take the slots they need), each group in rule order.
    std::vector<int> order(slots);
    for (int i = 0; i < slots; ++i)
        order[i] = i;
    for (int i = slots - 1; i > 0; --i)
        std::swap(order[i], order[rng.Below(static_cast<size_t>(i) + 1)]);
    std::vector<size_t> byOrder;
    for (int restricted = 1; restricted >= 0; --restricted)
        for (size_t r = 0; r < rules.size(); ++r)
            if ((rules[r].want.nomadic >= 0) == (restricted == 1))
                byOrder.push_back(r);
    auto give = [&](size_t r, int count) {
        for (int i = 0; i < slots && count > 0; ++i) {
            SlotPlan& s = plan.slots[order[i]];
            if (s.rule >= 0 || !eligible(r, order[i]))
                continue;
            s.rule = static_cast<int>(r);
            ++plan.target[r];
            --count;
        }
    };
    for (size_t r : byOrder)
        give(r, (std::min)(rules[r].min, plan.wanted[r]));
    for (size_t r : byOrder)
        give(r, plan.wanted[r] - plan.target[r]);
    for (size_t r = 0; r < rules.size(); ++r) {
        if (plan.target[r] < plan.wanted[r])
            plan.notes.push_back("rule " + std::to_string(r + 1) + " wants " + std::to_string(plan.wanted[r]) +
                                 " empires; only " + std::to_string(plan.target[r]) + " were left for it");
    }

    // What each slot fills in and excludes.
    for (SlotPlan& s : plan.slots) {
        if (s.rule < 0)
            continue;
        const Criterion& c = rules[s.rule].want;
        for (int p = 0; p < kParts; ++p) {
            detail::AddUnique(s.fill[p], c.all[p]);
            if (!c.any[p].empty()) {
                bool covered = false;
                for (const std::string& k : c.any[p])
                    covered = covered || Has(s.fill[p], k);
                if (!covered)
                    s.fill[p].push_back(c.any[p][rng.Below(c.any[p].size())]);
            }
            detail::AddUnique(s.none[p], c.none[p]);
        }
    }

    // Full rules exclude their part from other eligible empires where that does not contradict
    // what the empire's own rule fills in.
    for (size_t r = 0; r < rules.size(); ++r) {
        if (rules[r].max < 0 || plan.target[r] < rules[r].max)
            continue;
        int part = 0;
        Keys keys;
        if (!detail::SinglePart(rules[r].want, part, keys)) {
            plan.notes.push_back("rule " + std::to_string(r + 1) +
                                 ": max is only enforced for its own empires (it asks for more than one part)");
            continue;
        }
        for (int i = 0; i < slots; ++i) {
            SlotPlan& s = plan.slots[i];
            if (!eligible(r, i) || s.rule == static_cast<int>(r))
                continue;
            bool clash = false;
            for (const std::string& k : keys)
                clash = clash || Has(s.fill[part], k);
            if (clash) {
                plan.notes.push_back("rule " + std::to_string(r + 1) + ": an empire of rule " +
                                     std::to_string(s.rule + 1) + " must have what it excludes");
                continue;
            }
            detail::AddUnique(s.none[part], keys);
        }
    }
    return plan;
}

// Keeps a slot's species class to what its other parts allow, unless its rule names a class. The game's
// MACHINE class can't be a hive mind, and without The Machine Age it is always a machine intelligence;
// a machine intelligence needs it.
inline void FitClass(SlotPlan& s, bool machineAge) {
    static const std::string machine = "MACHINE", intelligence = "auth_machine_intelligence", hive = "auth_hive_mind",
                             gestalt = "ethic_gestalt_consciousness";
    if (!s.fill[kSpeciesClass].empty())
        return;
    auto starts = [](const std::string& key, const char* with) { return key.rfind(with, 0) == 0; };
    bool needs = Has(s.fill[kAuthority], intelligence), forbids = Has(s.fill[kAuthority], hive);
    bool ordinary = Has(s.none[kAuthority], intelligence) || Has(s.none[kEthics], gestalt) ||
                    (!s.fill[kAuthority].empty() && !needs);
    for (const std::string& k : s.fill[kEthics])
        ordinary |= k != gestalt;
    for (const std::string& k : s.fill[kCivics]) {
        const bool own = starts(k, "civic_machine_") || starts(k, "civic_individual_machine_");
        needs |= own;
        forbids |= starts(k, "civic_hive_");
        ordinary |= !own;
    }
    forbids |= ordinary && !machineAge && !needs;
    if (Has(s.none[kSpeciesClass], machine))
        return;
    if (forbids)
        s.none[kSpeciesClass].push_back(machine);
    else if (needs)
        s.fill[kSpeciesClass].push_back(machine);
}

// Picks the species class for a slot: its own (the game's choice) when the plan allows it, else one of
// the plan's (already chosen into fill), else one of `candidates` (the classes the game gave other empires)
// that the plan allows. Empty when none is allowed.
inline std::string ChooseClass(const SlotPlan& s, const std::string& current, const Keys& candidates,
                               Random& rng) {
    const Keys& fill = s.fill[kSpeciesClass];
    const Keys& none = s.none[kSpeciesClass];
    if (!fill.empty())
        return fill.front();
    if (!Has(none, current))
        return current;
    Keys ok;
    for (const std::string& k : candidates)
        if (!Has(none, k) && !Has(ok, k))
            ok.push_back(k);
    return ok.empty() ? std::string() : ok[rng.Below(ok.size())];
}

// A one-line description of a design, for the log.
inline std::string Describe(const Design& d) {
    std::string out = d.nomadic == 1 ? "nomadic " : "";
    for (int p = 0; p < kParts; ++p) {
        if (!out.empty())
            out += ' ';
        out += PartName(p);
        out += '=';
        for (size_t i = 0; i < d.parts[p].size(); ++i) {
            if (i)
                out += ',';
            out += d.parts[p][i];
        }
    }
    return out;
}

} // namespace empirequotas
