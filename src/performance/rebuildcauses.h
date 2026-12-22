// [diagnostics] modifier_rebuild_causes: the counting tables and report arithmetic, with no game
// access, so test/rebuildcauses_test.cpp runs them on their own. See re/modifier_rebuild_causes.md.
//
// A cascade root is one invalidation of the modifier graph started from outside the graph: the
// game marks a node dirty and walks its children (CModifierNodeBase::Invalidate /
// InvalidateChildren). Its key is the node type that started it and the game code that called in.
// Each thread counts its own roots in its own table (one writer, any reader), so the hooks on the
// worker threads never share a cache line; the report adds the tables up.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace rebuildcauses {

// Node types (EModifierNodeCategory) counted one by one; larger values share the last slot.
constexpr int kTypes = 64;

// EModifierNodeCategory, as the game's own EnumToString names it (4.5.2 GOG, 4.6.1 and 4.6.2 Steam,
// read from their decompiles). 4.6.0 added GalacticObjectIdeology at 6, after which every value
// moved up by one.
inline const char* TypeName(uint32_t type, bool from460) {
    static const char* const kNames[] = {"RelayNetwork", "Country", "GalacticObjectTimed", "GalacticObjectLeader",
        "GalacticObjectCosmicStorm", "GalacticObjectPsionicAura", "GalacticObjectIdeology", "GalacticObjectPopJob",
        "GalacticObjectBuilding", "LeaderSkill", "Federation", "GalacticCommunity", "EspionageOperation", "Sector",
        "SpyNetwork", "Orbital", "CosmicStorm", "Planet", "Colony", "AstralRift", "Leader", "MegaStructure",
        "MegaStructureSystem", "PopGroup", "Fleet", "StarbaseExternal", "StarbaseCountry", "StarbaseSystem",
        "StarbasePlanet", "StarbaseDefensePlatform", "Starbase", "Army", "Ship", "WaystationNetworkSystem",
        "WaystationNetworkCountry"};
    constexpr uint32_t kCount = sizeof kNames / sizeof kNames[0];
    if (!from460 && type >= 6)
        ++type; // 4.5.x has no GalacticObjectIdeology
    return type < kCount ? kNames[type] : "?";
}

// Root key: node type and the caller's RVA. Never 0, so 0 marks an empty cell.
inline uint64_t RootKey(uint32_t type, uint32_t rva) {
    return ((static_cast<uint64_t>(type & 0xFFFF) << 32) | rva) + 1;
}
inline uint32_t KeyType(uint64_t key) {
    return static_cast<uint32_t>((key - 1) >> 32);
}
inline uint32_t KeyRva(uint64_t key) {
    return static_cast<uint32_t>(key - 1);
}

struct Cell {
    std::atomic<uint64_t> key{0}, count{0}, nodes{0};
};

// Open addressing; only the owning thread writes, so the counts need no read-modify-write.
template <int N>
struct Table {
    static_assert((N & (N - 1)) == 0, "N must be a power of two");
    static constexpr int kProbes = 32;
    Cell cells[N];
    std::atomic<uint64_t> lostCount{0}, lostNodes{0}; // keys that found no free cell

    static void Bump(std::atomic<uint64_t>& a, uint64_t by) {
        a.store(a.load(std::memory_order_relaxed) + by, std::memory_order_relaxed);
    }

    void Add(uint64_t key, uint64_t count, uint64_t nodes) {
        uint32_t i = static_cast<uint32_t>((key * 0x9E3779B97F4A7C15ull) >> 40) & (N - 1);
        for (int probe = 0; probe < kProbes; ++probe, i = (i + 1) & (N - 1)) {
            const uint64_t k = cells[i].key.load(std::memory_order_relaxed);
            if (k == 0)
                cells[i].key.store(key, std::memory_order_release);
            else if (k != key)
                continue;
            Bump(cells[i].count, count);
            Bump(cells[i].nodes, nodes);
            return;
        }
        Bump(lostCount, count);
        Bump(lostNodes, nodes);
    }
};

struct Total {
    uint64_t count = 0, nodes = 0;
    double ms = 0;

    Total& operator+=(const Total& o) {
        count += o.count;
        nodes += o.nodes;
        ms += o.ms;
        return *this;
    }
};

inline Total Minus(const Total& now, const Total& before) {
    Total d;
    d.count = now.count >= before.count ? now.count - before.count : 0;
    d.nodes = now.nodes >= before.nodes ? now.nodes - before.nodes : 0;
    d.ms = now.ms >= before.ms ? now.ms - before.ms : 0;
    return d;
}

// Adds one table into a map of totals (a reader's snapshot; counts may be a moment old).
template <int N>
void Collect(const Table<N>& t, std::unordered_map<uint64_t, Total>& into) {
    for (const auto& c : t.cells) {
        const uint64_t k = c.key.load(std::memory_order_acquire);
        if (!k)
            continue;
        Total& x = into[k];
        x.count += c.count.load(std::memory_order_relaxed);
        x.nodes += c.nodes.load(std::memory_order_relaxed);
    }
}

// What changed since the last report: `now` minus `before`, then `before` becomes `now`. Keys
// with nothing new are left out.
template <class K>
std::vector<std::pair<K, Total>> Window(const std::unordered_map<K, Total>& now, std::unordered_map<K, Total>& before) {
    std::vector<std::pair<K, Total>> out;
    for (const auto& [k, t] : now) {
        auto it = before.find(k);
        const Total d = it == before.end() ? t : Minus(t, it->second);
        if (d.count || d.nodes || d.ms > 0)
            out.emplace_back(k, d);
    }
    before = now;
    return out;
}

enum class By { Nodes, Ms, Count };

// The `n` largest by the chosen measure; ties keep a stable order by key.
template <class K>
void Top(std::vector<std::pair<K, Total>>& rows, By by, size_t n) {
    auto measure = [by](const Total& t) {
        return by == By::Ms ? t.ms : by == By::Count ? static_cast<double>(t.count) : static_cast<double>(t.nodes);
    };
    std::stable_sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) {
        const double x = measure(a.second), y = measure(b.second);
        if (x != y)
            return x > y;
        return a.first < b.first;
    });
    if (rows.size() > n)
        rows.resize(n);
}

// 1234567 -> "1.23M", 12345 -> "12.3k", 999 -> "999".
inline std::string Short(uint64_t v) {
    char buf[32];
    if (v >= 10000000)
        snprintf(buf, sizeof buf, "%.1fM", v / 1e6);
    else if (v >= 1000000)
        snprintf(buf, sizeof buf, "%.2fM", v / 1e6);
    else if (v >= 10000)
        snprintf(buf, sizeof buf, "%.1fk", v / 1e3);
    else
        snprintf(buf, sizeof buf, "%llu", static_cast<unsigned long long>(v));
    return buf;
}

// "+2CA189<+7C1F20" from RVAs, innermost first.
inline std::string Chain(const uint32_t* rvas, int n) {
    std::string s;
    char buf[16];
    for (int i = 0; i < n; ++i) {
        snprintf(buf, sizeof buf, "%s+%X", i ? "<" : "", rvas[i]);
        s += buf;
    }
    return s;
}

// An event id as the log shows it: printable ASCII only, at most 63 characters.
inline bool CleanId(const char* text, size_t size, char* out, size_t cap) {
    if (!size || size >= cap)
        return false;
    for (size_t i = 0; i < size; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x21 || c > 0x7E)
            return false;
        out[i] = static_cast<char>(c);
    }
    out[size] = 0;
    return true;
}

} // namespace rebuildcauses
