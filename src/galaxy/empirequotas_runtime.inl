// [empire_quotas]: how many of a new galaxy's random empires have which ethics, authority, civics,
// origin or species class (empirequotas.h for the rules, empirequotas_patterns.h for the game's side,
// re/empire_quotas.md).
//
// When the game makes a new galaxy, RandomizeEmpireGovernments gives each random empire a government
// through the game's own solver. Its call is hooked: before it runs, the plan gives each random empire
// a rule (or none) and changes the species class where a rule asks for another one. Then, for each
// empire, the solver call is hooked: the rule's ethics, authority, civics and origin go into the
// solver's configuration first, as the empire designer's locked choices do, and the solver fills in
// the rest; after its DoStart the excluded ethics, authorities and origins are taken out of its
// candidate lists, and an excluded civic it draws is drawn again. The copies of the solver its Deduce
// states run are held to the same rule, and a required civic one of them dropped is put back when
// the civics are filled. What came out is logged per empire.
//
// Galaxy generation only; saves and running games are untouched. The setup screens' tab
// (empirequotas_tab.inl) can change the rules while the game runs. Every machine of a multiplayer game
// makes its own galaxy, so there they all use the rules the host sent (empirequotas_mp.inl).

namespace eqrt {

namespace eq = empirequotas;

using RandomizeFn = void(__fastcall*)(int empires, int advanced, int nomads, void* random, uint8_t* meta);
using SolveFn = bool(__fastcall*)(uint8_t* solver, int from, int to);
using DoStartFn = bool(__fastcall*)(uint8_t* solver);
using DrawCivicFn = uint8_t*(__fastcall*)(uint8_t* solver, int points);
using InsertAtFn = void(__fastcall*)(void* array, int index, const void* source, int count);
using CountHumansFn = int(__fastcall*)();
using IsValidFn = bool(__fastcall*)(const uint8_t* object);
using ShuffleFn = void(__fastcall*)(void* flags, void* random);
using CopySolverFn = void*(__fastcall*)(void* dst, const void* src);
using AssignConfigFn = void*(__fastcall*)(void* dst, const void* src);
using DestroySolverFn = void(__fastcall*)(void* solver);

constexpr int kCivicRedraws = 64;
constexpr int kMaxList = 256; // more than any list the solver keeps

eq::Locations g_loc;
struct RuleSet {
    std::vector<eq::Rule> rules;
    bool includePlayer = true;
};
RuleSet g_liveRules; // the ini's until the tab changes them: single player, and what a host sends
RuleSet g_hostRules; // multiplayer: the host's, as its commands brought them to this machine
std::vector<eq::Rule> g_rules; // the galaxy being made
bool g_includePlayer = true;
locate::MultiplayerLocations g_session;
RandomizeFn g_nextRandomize = nullptr;
SolveFn g_nextSolve = nullptr;
DoStartFn g_nextDoStart = nullptr;
DrawCivicFn g_nextDrawCivic = nullptr;
DoStartFn g_nextFillCivics = nullptr; // DoFillCivics has DoStart's shape: bool(solver)
ShuffleFn g_nextShuffle = nullptr;

// Pointers to the game's objects for a slot's keys.
struct SlotObjects {
    std::vector<const uint8_t*> fill[eq::kParts];
    std::vector<const uint8_t*> none[eq::kParts];
};

// The galaxy being made (RandomizeEmpireGovernments runs once per galaxy, on one thread).
struct Generation {
    bool active = false;
    bool deferred = false;          // nomads: planned after their flags are shuffled
    eq::Plan plan;
    std::vector<int> slots;         // per plan slot: its design
    std::vector<int> nomad;         // per plan slot: 1 nomad, 0 not
    int humans = 0;
    uint64_t seed = 0;
    std::vector<int> randomized;    // the designs the solver runs for, in order
    std::vector<int> planSlot;      // per design: its plan slot, or -1
    std::vector<SlotObjects> objects; // per plan slot
    size_t nextSolve = 0;
    uint8_t* meta = nullptr;
    const uint8_t* nullCivic = nullptr;
    // The empire being solved
    const SlotObjects* current = nullptr;
    std::vector<int> matched; // per rule
    int failed = 0;
} g_gen;

// --- Reading game memory --------------------------------------------------------------------

// A database object's key (TGameDatabaseObject<T>::_Key, a CString at +0x10), into `buf`.
size_t ReadKeyRaw(const uint8_t* object, char* buf, size_t cap) {
    __try {
        if (!object)
            return 0;
        auto s = reinterpret_cast<const game::String*>(object + 0x10);
        size_t n = s->size < cap ? s->size : cap;
        memcpy(buf, s->data(), n);
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

std::string Key(const uint8_t* object) {
    char buf[128];
    return std::string(buf, ReadKeyRaw(object, buf, sizeof(buf)));
}

// A CPdxArray<T*> (vtable, data, capacity, size): its items, at most `cap`.
int ReadArrayRaw(const uint8_t* array, const uint8_t** out, int cap) {
    __try {
        auto data = *reinterpret_cast<const uint8_t* const* const*>(array + 8);
        int n = *reinterpret_cast<const int*>(array + 0x14);
        if (n < 0 || n > cap || (n && !data))
            return -1;
        for (int i = 0; i < n; ++i)
            out[i] = data[i];
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

const uint8_t* ReadPointerRaw(const uint8_t* at) {
    __try {
        return *reinterpret_cast<const uint8_t* const*>(at);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool IsValid(const uint8_t* object) {
    __try {
        auto vtable = *reinterpret_cast<const IsValidFn* const*>(object);
        return vtable[1](object);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// A game database's objects (TGameDatabase<T>::_pInstance, then its array), at most `cap`; -1 on a fault.
int ReadDatabaseRaw(const eq::Database& db, const uint8_t** out, int cap) {
    __try {
        const uint8_t* instance = *db.instance;
        if (!instance)
            return -1;
        auto data = *reinterpret_cast<const uint8_t* const* const*>(instance + db.objects);
        int n = *reinterpret_cast<const int*>(instance + db.count);
        if (n < 0 || n > cap || (n && !data))
            return -1;
        for (int i = 0; i < n; ++i)
            out[i] = data[i];
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// The object with this key in a game database, or null.
const uint8_t* Find(const eq::Database& db, const std::string& key) {
    std::vector<const uint8_t*> objects(20000);
    int n = ReadDatabaseRaw(db, objects.data(), static_cast<int>(objects.size()));
    for (int i = 0; i < n; ++i) {
        if (objects[i] && Key(objects[i]) == key)
            return objects[i];
    }
    return nullptr;
}

// Whether the generator's metadata looks readable: the designs and species classes are there.
bool MetaReadyRaw(uint8_t* meta, int empires) {
    __try {
        return *reinterpret_cast<uint8_t**>(meta + g_loc.designs) && *reinterpret_cast<uint8_t***>(meta + g_loc.classes) &&
               empires > 0 && empires < 10000;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

const eq::Database& DatabaseOf(int part) {
    switch (part) {
    case eq::kEthics:
        return g_loc.ethicsDb;
    case eq::kAuthority:
        return g_loc.authoritiesDb;
    case eq::kSpeciesClass:
        return g_loc.speciesClassesDb;
    default:
        return g_loc.civicsDb; // civics and origins are both CGovernmentCivicType
    }
}

// The keys a slot's lists name, as objects; unknown keys are logged once per generation and dropped.
SlotObjects Resolve(const eq::SlotPlan& s) {
    SlotObjects o;
    for (int p = 0; p < eq::kParts; ++p) {
        for (int which = 0; which < 2; ++which) {
            const eq::Keys& keys = which ? s.none[p] : s.fill[p];
            for (const std::string& k : keys) {
                const uint8_t* object = Find(DatabaseOf(p), k);
                if (!object) {
                    Log(LogLevel::Error, "empire_quotas", "no %s '%s' in the game; left out", eq::PartName(p), k.c_str());
                    continue;
                }
                (which ? o.none[p] : o.fill[p]).push_back(object);
            }
        }
    }
    return o;
}

bool Excluded(const SlotObjects& o, int part, const uint8_t* object) {
    const auto& none = o.none[part];
    return std::find(none.begin(), none.end(), object) != none.end();
}

// Removes the excluded items from a solver list in place; how many went.
int FilterList(uint8_t* array, const SlotObjects& o, int part) {
    if (o.none[part].empty())
        return 0;
    __try {
        auto data = *reinterpret_cast<const uint8_t***>(array + 8);
        int& n = *reinterpret_cast<int*>(array + 0x14);
        int kept = 0;
        for (int i = 0; i < n; ++i) {
            const uint8_t* item = data[i];
            bool out = false;
            for (const uint8_t* x : o.none[part])
                out = out || x == item;
            if (!out)
                data[kept++] = item;
        }
        int removed = n - kept;
        n = kept;
        return removed;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// What the solver came up with, by key.
eq::Design ReadResult(const uint8_t* solver) {
    eq::Design d;
    const uint8_t* items[kMaxList];
    int n = ReadArrayRaw(solver + g_loc.ethics, items, kMaxList);
    for (int i = 0; i < n; ++i)
        d.parts[eq::kEthics].push_back(Key(items[i]));
    n = ReadArrayRaw(solver + g_loc.civics, items, kMaxList);
    for (int i = 0; i < n; ++i)
        d.parts[eq::kCivics].push_back(Key(items[i]));
    auto single = [&](int part, uint32_t at) {
        const uint8_t* object = ReadPointerRaw(solver + at);
        if (object && IsValid(object))
            d.parts[part].push_back(Key(object));
    };
    single(eq::kAuthority, g_loc.authority);
    single(eq::kOrigin, g_loc.origin);
    single(eq::kSpeciesClass, g_loc.ethics + 0x40); // SEthicGovernmentConfiguration::_pSpeciesClass
    return d;
}

uint8_t** ClassesOf(uint8_t* meta) { return *reinterpret_cast<uint8_t***>(meta + g_loc.classes); }

// --- Hooks ----------------------------------------------------------------------------------

bool SetArraySizeRaw(uint8_t* array, int size) {
    __try {
        *reinterpret_cast<int*>(array + 0x14) = size;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// When a required civic is missing from the solver's civics, they become the required ones alone.
void ReseatCivics(uint8_t* solver, const SlotObjects& o) {
    const auto& fill = o.fill[eq::kCivics];
    uint8_t* array = solver + g_loc.civics;
    const uint8_t* items[kMaxList];
    int n = ReadArrayRaw(array, items, kMaxList);
    if (n < 0)
        return;
    bool all = true;
    for (const uint8_t* want : fill)
        all = all && std::find(items, items + n, want) != items + n;
    if (all || !SetArraySizeRaw(array, 0))
        return;
    reinterpret_cast<InsertAtFn>(g_loc.insertAt)(array, 0, fill.data(), static_cast<int>(fill.size()));
}

// The DoStart call in the solver's HandleState: after the candidate lists are made, the excluded
// ethics, authorities and origins leave them. Any solver that runs inside ours is one of the copies its
// Deduce states make, so it is held to the same rule.
bool __fastcall DoStartHook(uint8_t* solver) {
    bool ok = g_nextDoStart(solver);
    if (g_gen.current) {
        const SlotObjects& o = *g_gen.current;
        FilterList(solver + g_loc.preferredEthics, o, eq::kEthics);
        FilterList(solver + g_loc.potentialEthics, o, eq::kEthics);
        FilterList(solver + g_loc.potentialAuthorities, o, eq::kAuthority);
        FilterList(solver + g_loc.potentialOrigins, o, eq::kOrigin);
    }
    return ok;
}

// DoFillCivics' draw: an excluded civic is drawn again; after that many tries, no civic.
uint8_t* __fastcall DrawCivicHook(uint8_t* solver, int points) {
    uint8_t* civic = g_nextDrawCivic(solver, points);
    if (!g_gen.current || g_gen.current->none[eq::kCivics].empty())
        return civic;
    for (int tries = 1; tries < kCivicRedraws && IsValid(civic) && Excluded(*g_gen.current, eq::kCivics, civic); ++tries)
        civic = g_nextDrawCivic(solver, points);
    if (IsValid(civic) && Excluded(*g_gen.current, eq::kCivics, civic) && g_gen.nullCivic)
        return const_cast<uint8_t*>(g_gen.nullCivic);
    return civic;
}

// HandleState's DoFillCivics call: when a required civic is missing (a Deduce state's copy dropped it
// before its ethics were in), the civics become the required ones again and DoFillCivics fills the rest.
bool __fastcall FillCivicsHook(uint8_t* solver) {
    if (g_gen.current && !g_gen.current->fill[eq::kCivics].empty())
        ReseatCivics(solver, *g_gen.current);
    return g_nextFillCivics(solver);
}

// Fills a solver's configuration with a slot's parts before the game's solver runs.
bool Prefill(uint8_t* solver, const SlotObjects& o) {
    auto insertAt = reinterpret_cast<InsertAtFn>(g_loc.insertAt);
    for (int part : {eq::kEthics, eq::kCivics}) {
        const auto& fill = o.fill[part];
        if (fill.empty())
            continue;
        uint8_t* array = solver + (part == eq::kEthics ? g_loc.ethics : g_loc.civics);
        int size = *reinterpret_cast<int*>(array + 0x14);
        insertAt(array, size, fill.data(), static_cast<int>(fill.size()));
    }
    if (!o.fill[eq::kAuthority].empty())
        *reinterpret_cast<const uint8_t**>(solver + g_loc.authority) = o.fill[eq::kAuthority][0];
    if (!o.fill[eq::kOrigin].empty())
        *reinterpret_cast<const uint8_t**>(solver + g_loc.origin) = o.fill[eq::kOrigin][0];
    return true;
}

// A copy of a solver before a rule's parts go in: run when the rule's solve fails, so the empire gets
// the game's own government (an empire left without one crashes the game later: "No valid authority to
// randomize a new ruler!"). Larger than the solver (0x448 bytes on 4.6.2); one at a time, main thread.
alignas(16) uint8_t g_backup[0x1000];

bool CopySolverRaw(uint8_t* solver) {
    __try {
        memset(g_backup, 0, sizeof(g_backup));
        reinterpret_cast<CopySolverFn>(g_loc.solverCopy)(g_backup, solver);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool TakeBackupRaw(uint8_t* solver) {
    __try {
        reinterpret_cast<AssignConfigFn>(g_loc.configAssign)(solver + 0x10, g_backup + 0x10);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void DestroyBackupRaw() {
    __try {
        reinterpret_cast<DestroySolverFn>(g_loc.solverDestroy)(g_backup);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// RandomizeEmpireGovernments' solver call, once per randomized design, in design order.
bool __fastcall SolveHook(uint8_t* solver, int from, int to) {
    if (!g_gen.active || g_gen.nextSolve >= g_gen.randomized.size())
        return g_nextSolve(solver, from, to);
    int design = g_gen.randomized[g_gen.nextSolve++];
    int slot = g_gen.planSlot[design];
    if (!g_gen.nullCivic)
        g_gen.nullCivic = ReadPointerRaw(solver + g_loc.origin); // unset: the null civic
    // The solver must hold this design's species class, or the designs are not what was planned.
    const uint8_t* cls = ReadPointerRaw(solver + g_loc.ethics + 0x40);
    if (cls != ClassesOf(g_gen.meta)[design]) {
        Log(LogLevel::Error, "empire_quotas", "empire %d: the solver holds another species class; rules off for this galaxy",
            design);
        g_gen.active = false;
        return g_nextSolve(solver, from, to);
    }
    if (slot < 0)
        return g_nextSolve(solver, from, to);
    const eq::SlotPlan& sp = g_gen.plan.slots[slot];
    const SlotObjects& o = g_gen.objects[slot];
    bool backup = CopySolverRaw(solver);
    Prefill(solver, o);
    g_gen.current = &o;
    bool ok = g_nextSolve(solver, from, to);
    g_gen.current = nullptr;
    bool fellBack = false;
    if (!ok && backup) {
        // The rule could not be met: the game's own solve, from before its parts went in.
        fellBack = g_nextSolve(g_backup, from, to) && TakeBackupRaw(solver);
        ok = fellBack;
    }
    if (backup)
        DestroyBackupRaw();
    eq::Design d = ReadResult(solver);
    d.nomadic = static_cast<size_t>(slot) < g_gen.nomad.size() ? g_gen.nomad[slot] : -1;
    bool match = true;
    if (sp.rule >= 0)
        match = eq::Matches(g_rules[sp.rule].want, d);
    for (int p = 0; p < eq::kParts && match; ++p)
        for (const std::string& k : sp.none[p])
            match = match && !eq::Has(d.parts[p], k);
    for (size_t r = 0; r < g_rules.size(); ++r)
        g_gen.matched[r] += eq::Matches(g_rules[r].want, d);
    g_gen.failed += !(ok && match);
    std::string rule = "no rule";
    if (sp.rule >= 0) {
        rule = "rule " + std::to_string(sp.rule + 1);
        if (!g_rules[sp.rule].name.empty())
            rule += " (" + g_rules[sp.rule].name + ")";
    }
    Log(ok && match ? LogLevel::Info : LogLevel::Warn, "empire_quotas", "empire %d, %s: %s%s", design, rule.c_str(),
        eq::Describe(d).c_str(),
        !ok ? " - the solver failed, and so did the game's own solve without the rule"
        : fellBack ? " - the rule could not be met (a species class its authority or ethics don't allow? name "
                     "species_class= or not_species_class= in the rule); the game's own government instead"
        : match ? "" : " - does not match its rule");
    return ok;
}

// The plan, species classes and objects, once it is known which slots are nomads.
void PlanGeneration() {
    uint8_t** classes = ClassesOf(g_gen.meta);
    const std::vector<int>& slots = g_gen.slots;
    g_gen.plan = eq::MakePlan(static_cast<int>(slots.size()), g_rules, g_gen.seed, g_gen.nomad);
    for (const std::string& note : g_gen.plan.notes)
        Log(LogLevel::Warn, "empire_quotas", "%s", note.c_str());

    // Species classes, where a rule asks for or against one.
    eq::Keys candidates;
    for (int i : g_gen.randomized) {
        std::string k = Key(classes[i]);
        if (!k.empty() && !eq::Has(candidates, k))
            candidates.push_back(k);
    }
    eq::Random rng(g_gen.seed ^ 0xC1A55ull);
    for (size_t s = 0; s < slots.size(); ++s) {
        int design = slots[s];
        std::string now = Key(classes[design]);
        eq::FitClass(g_gen.plan.slots[s], *g_loc.dlcMask >> eq::kMachineAgeDlcBit & 1);
        std::string want = eq::ChooseClass(g_gen.plan.slots[s], now, candidates, rng);
        if (want.empty()) {
            Log(LogLevel::Warn, "empire_quotas", "empire %d: no allowed species class among those the game chose; kept %s",
                design, now.c_str());
        } else if (want != now) {
            const uint8_t* cls = Find(g_loc.speciesClassesDb, want);
            if (cls)
                classes[design] = const_cast<uint8_t*>(cls);
            else
                Log(LogLevel::Error, "empire_quotas", "no species class '%s' in the game; empire %d kept %s", want.c_str(),
                    design, now.c_str());
        }
        g_gen.objects.push_back(Resolve(g_gen.plan.slots[s]));
    }
    g_gen.matched.assign(g_rules.size(), 0);
    g_gen.active = true;
    int nomads = 0;
    for (int n : g_gen.nomad)
        nomads += n == 1;
    Log(LogLevel::Info, "empire_quotas", "%d random empires (%d with rules, %d of them nomads); %zu rules",
        (int)g_gen.randomized.size(), (int)slots.size(), nomads, g_rules.size());
}

bool ReadFlagsRaw(const void* flags, uint8_t* out, int cap, int& n) {
    __try {
        auto data = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(flags) + 8);
        n = *reinterpret_cast<const int*>(static_cast<const uint8_t*>(flags) + 0x14);
        if (n < 0 || n > cap || (n && !data))
            return false;
        memcpy(out, data, static_cast<size_t>(n));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The nomad flags' shuffle: flag k is the k-th random design after the humans'.
void __fastcall ShuffleHook(void* flags, void* random) {
    g_nextShuffle(flags, random);
    if (!g_gen.deferred)
        return;
    g_gen.deferred = false;
    uint8_t got[kMaxList];
    int n = 0;
    if (!ReadFlagsRaw(flags, got, kMaxList, n)) {
        Log(LogLevel::Error, "empire_quotas", "could not read the nomad flags; no rules for this galaxy");
        return;
    }
    int k = 0;
    for (size_t s = 0; s < g_gen.slots.size(); ++s) {
        int design = g_gen.slots[s];
        if (design < g_gen.humans)
            continue;
        // the slot's place among the random designs after the humans'
        k = 0;
        for (int i : g_gen.randomized)
            if (i >= g_gen.humans && i < design)
                ++k;
        g_gen.nomad[s] = k < n ? (got[k] != 0) : 0;
    }
    PlanGeneration();
}

// Multiplayer unless the game says otherwise.
bool Multiplayer() {
    __try {
        const uint8_t* session = *g_session.session;
        return session && session[g_session.flag] != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

// Before the governments: which designs are random, and the plan (after the nomad shuffle when the
// galaxy has nomads); after: the summary.
void __fastcall RandomizeHook(int empires, int advanced, int nomads, void* random, uint8_t* meta) {
    g_gen = Generation{};
    const RuleSet& now = Multiplayer() ? g_hostRules : g_liveRules;
    g_rules = now.rules;
    g_includePlayer = now.includePlayer;
    if (!MetaReadyRaw(meta, empires) || g_rules.empty()) {
        g_nextRandomize(empires, advanced, nomads, random, meta);
        return;
    }
    uint8_t* designs = *reinterpret_cast<uint8_t**>(meta + g_loc.designs);
    g_gen.humans = reinterpret_cast<CountHumansFn>(g_loc.countHumans)();
    g_gen.planSlot.assign(empires, -1);
    for (int i = 0; i < empires; ++i) {
        if (!designs[static_cast<size_t>(i) * g_loc.designSize + g_loc.randomizedFlag])
            continue;
        g_gen.randomized.push_back(i);
        if (g_includePlayer || i >= g_gen.humans) {
            g_gen.planSlot[i] = static_cast<int>(g_gen.slots.size());
            g_gen.slots.push_back(i);
        }
    }
    g_gen.nomad.assign(g_gen.slots.size(), 0);
    // The seed: the galaxy generator's random state, so the same game seed gives the same plan.
    g_gen.seed = 0x5EF0E0A7A5ull;
    const uint8_t* state = static_cast<const uint8_t*>(random);
    for (int i = 0; i < 16; ++i)
        g_gen.seed = (g_gen.seed ^ state[i]) * 0x100000001B3ull;
    g_gen.meta = meta;
    const bool others = !g_gen.randomized.empty() && g_gen.randomized.back() >= g_gen.humans;
    if (nomads > 0 && others && (*g_loc.dlcMask >> eq::kNomadDlcBit & 1)) // else the game shuffles no flags
        g_gen.deferred = true;
    else
        PlanGeneration();

    g_nextRandomize(empires, advanced, nomads, random, meta);

    if (g_gen.deferred)
        Log(LogLevel::Warn, "empire_quotas",
            "%d nomads asked for, but the game flagged none; no rules for this galaxy",
            nomads);
    if (g_gen.active) {
        for (size_t r = 0; r < g_rules.size(); ++r) {
            const eq::Rule& rule = g_rules[r];
            Log(LogLevel::Info, "empire_quotas", "rule %zu%s%s%s: %d empires match (planned %d, wanted %d%s)", r + 1,
                rule.name.empty() ? "" : " (", rule.name.c_str(), rule.name.empty() ? "" : ")", g_gen.matched[r],
                g_gen.plan.target[r], g_gen.plan.wanted[r],
                rule.max >= 0 && g_gen.matched[r] > rule.max ? "; above its max" : "");
        }
        if (g_gen.failed)
            Log(LogLevel::Warn, "empire_quotas", "%d empires did not come out as their rule asked", g_gen.failed);
    }
    g_gen = Generation{};
}

} // namespace eqrt

bool g_eqOn = false; // hooked, with rules from the ini

bool g_eqTab = false; // the setup screen's tab can be added (InstallEmpireQuotasTab)
empirequotas::IniSettings g_eqSettings; // the ini's lines, for the tab
empirequotas::TabLocations g_eqTabLoc;

// Parses rule lines; false when one can't be read (the rules are then off).
bool ParseEmpireQuotas(const std::vector<std::string>& lines, std::vector<empirequotas::Rule>& rules) {
    rules.clear();
    for (const std::string& line : lines) {
        empirequotas::Rule rule;
        std::string error;
        if (!empirequotas::ParseRule(line, rule, error)) {
            Log(LogLevel::Error, "empire_quotas", "'%s': %s; the rules are off", line.c_str(), error.c_str());
            rules.clear();
            return false;
        }
        rules.push_back(std::move(rule));
    }
    return true;
}

void InstallEmpireQuotas(HMODULE self, const locate::Image& img) {
    const bool on = IniOnLogged(self, "empire_quotas", "enabled", false, "empire_quotas");
    const bool tab = IniOn(self, "empire_quotas", "setup_tab", true);
    if (!on && !tab)
        return;
    g_eqSettings = {};
    g_eqSettings.enabled = on;
    for (int i = 1; i <= empirequotas::kMaxRuleLines; ++i) {
        std::string key = "rule" + std::to_string(i);
        std::string line = IniText(self, "empire_quotas", key.c_str(), "");
        if (line.empty())
            continue;
        g_eqSettings.rules.push_back(std::move(line));
    }
    std::vector<empirequotas::Rule> rules;
    const bool valid = !on || ParseEmpireQuotas(g_eqSettings.rules, rules);
    if (on && valid && rules.empty())
        Log(LogLevel::Warn, "empire_quotas", "enabled, but no rule1=... lines");
    if (rules.empty() && !tab)
        return;
    g_eqSettings.includePlayer = IniOn(self, "empire_quotas", "include_player", true);
    std::string error;
    if (!empirequotas::Locate(img, eqrt::g_loc, error) ||
        !locate::LocateMultiplayer(img, eqrt::g_session, error)) {
        // With the tab only (the default) an older build is no error.
        Log(rules.empty() ? LogLevel::Info : LogLevel::Error, "empire_quotas", "%s; off (4.6.2 only)", error.c_str());
        return;
    }
    const uint32_t group = g_hooks.BeginGroup("empire_quotas");
    bool ok = true;
    for (uint8_t* call : eqrt::g_loc.randomizeCalls) {
        // Both callers share one next pointer: they call the same function.
        ok = ok && RegisterCallHook("empire_quotas", call, reinterpret_cast<void*>(&eqrt::RandomizeHook),
                                    reinterpret_cast<void**>(&eqrt::g_nextRandomize), hooks::Role::Around,
                                    hooks::kFlagNone, 0, group);
    }
    ok = ok &&
         RegisterCallHook("empire_quotas", eqrt::g_loc.solveCall, reinterpret_cast<void*>(&eqrt::SolveHook),
                          reinterpret_cast<void**>(&eqrt::g_nextSolve), hooks::Role::Around, hooks::kFlagNone, 0, group) &&
         RegisterCallHook("empire_quotas", eqrt::g_loc.doStartCall, reinterpret_cast<void*>(&eqrt::DoStartHook),
                          reinterpret_cast<void**>(&eqrt::g_nextDoStart), hooks::Role::Around, hooks::kFlagNone, 0,
                          group) &&
         RegisterCallHook("empire_quotas", eqrt::g_loc.civicDrawCall, reinterpret_cast<void*>(&eqrt::DrawCivicHook),
                          reinterpret_cast<void**>(&eqrt::g_nextDrawCivic), hooks::Role::Around, hooks::kFlagNone, 0,
                          group) &&
         RegisterCallHook("empire_quotas", eqrt::g_loc.nomadShuffleCall, reinterpret_cast<void*>(&eqrt::ShuffleHook),
                          reinterpret_cast<void**>(&eqrt::g_nextShuffle), hooks::Role::Around, hooks::kFlagNone, 0,
                          group) &&
         RegisterCallHook("empire_quotas", eqrt::g_loc.fillCivicsCall, reinterpret_cast<void*>(&eqrt::FillCivicsHook),
                          reinterpret_cast<void**>(&eqrt::g_nextFillCivics), hooks::Role::Around, hooks::kFlagNone, 0,
                          group);
    if (!ok) {
        g_hooks.AbortGroup(group);
        Log(LogLevel::Error, "empire_quotas", "could not hook galaxy generation; off");
        return;
    }
    if (tab) {
        g_eqTab = empirequotas::LocateTab(img, eqrt::g_loc, g_eqTabLoc, error);
        if (!g_eqTab)
            Log(LogLevel::Warn, "empire_quotas", "no setup screen tab: %s", error.c_str());
    }
    if (rules.empty())
        return; // the hooks do nothing until the tab adds rules
    eqrt::g_liveRules = {std::move(rules), g_eqSettings.includePlayer};
    g_eqOn = true;
    Log(LogLevel::Info, "empire_quotas", "on: %zu rules for new galaxies' random empires%s (generator +%llX)",
        eqrt::g_liveRules.rules.size(), g_eqSettings.includePlayer ? ", the player's random empire included" : "",
        Rva(eqrt::g_loc.randomize));
}
