// The hyperlane distance table between every two systems, kept up to date while the galaxy only
// grows: fast_hyperlane_distances (hyperlanedistances_runtime.inl; re/spawn_system.md). Knows
// nothing about the game, so test/hyperlanedistances_test.cpp checks it against a slow reference.
//
// The game's CGalacticDistanceCache::BuildHyperlaneDistances throws the table away and runs an A*
// search for every pair of systems with lanes (about a second at 1,000 systems, growing with the
// square of the galaxy). When the galaxy has only grown since the last rebuild (new systems, new
// lanes, nothing removed or moved) the new table follows from the old one: a new system without
// lanes adds unknown pairs only, and a new lane u-v of length w makes every pair (a, b)
//     min(d(a,b), d(a,u) + w + d(v,b), d(a,v) + w + d(u,b))
// with d(a,u), d(v,b), ... read before the lane (each lane is one pass over the pairs). Ties in
// distance keep the fewer jumps, as the game's A* prefers the shorter chain on equal cost.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace lanedist {

constexpr int64_t kUnknown = -100000; // the game's "no distance": CFixedPoint -1
constexpr uint16_t kNoJumps = 0xFFFF; // the game's "no jump count"
constexpr uint16_t kMaxJumps = 0xFFFE;
constexpr int64_t kInfinity = INT64_MAX / 4; // unknown, while computing

struct Lane {
    uint32_t to = 0;    // the other system's index
    int64_t length = 0; // raw fixed point
};

inline bool operator<(const Lane& a, const Lane& b) {
    return a.to != b.to ? a.to < b.to : a.length < b.length;
}
inline bool operator==(const Lane& a, const Lane& b) {
    return a.to == b.to && a.length == b.length;
}

// The galaxy as the rebuild sees it, by system index (id & 0xFFFFFF).
struct Graph {
    std::vector<uint32_t> ids;            // the system's id; 0 for none
    std::vector<std::vector<Lane>> lanes; // its lanes, sorted
    bool complete = true;                 // every lane leads to a system of the graph
    bool symmetric = true;                // every lane a->b has a lane b->a of the same length

    uint32_t Size() const { return static_cast<uint32_t>(ids.size()); }

    // Sorts the lanes and sets `symmetric`. Call once all systems are in.
    void Finish() {
        for (auto& l : lanes)
            std::sort(l.begin(), l.end());
        symmetric = true;
        for (uint32_t a = 0; a < Size() && symmetric; ++a) {
            for (const Lane& lane : lanes[a]) {
                if (lane.to >= Size()) {
                    symmetric = false;
                    break;
                }
                const auto& back = lanes[lane.to];
                const Lane reverse{a, lane.length};
                if (!std::binary_search(back.begin(), back.end(), reverse) ||
                    std::count(lanes[a].begin(), lanes[a].end(), lane) !=
                        std::count(back.begin(), back.end(), reverse)) {
                    symmetric = false;
                    break;
                }
            }
        }
    }
};

// Distances and jump counts of every pair a < b, by the larger index: pair (a, b) is at
// b * (b - 1) / 2 + a, so a table grows without moving what it holds.
struct Table {
    uint32_t n = 0;
    std::vector<int64_t> dist;   // kUnknown for none
    std::vector<uint16_t> jumps; // kNoJumps for none

    static uint64_t Pairs(uint32_t size) { return size < 2 ? 0 : uint64_t(size) * (size - 1) / 2; }
    static uint64_t Index(uint32_t a, uint32_t b) { // a != b
        if (a > b)
            std::swap(a, b);
        return uint64_t(b) * (b - 1) / 2 + a;
    }

    void Reset(uint32_t size) {
        n = size;
        dist.assign(Pairs(size), kUnknown);
        jumps.assign(Pairs(size), kNoJumps);
    }
    void Grow(uint32_t size) {
        if (size <= n)
            return;
        n = size;
        dist.resize(Pairs(size), kUnknown);
        jumps.resize(Pairs(size), kNoJumps);
    }
    int64_t Distance(uint32_t a, uint32_t b) const { return a == b ? 0 : dist[Index(a, b)]; }
    uint16_t Jumps(uint32_t a, uint32_t b) const { return a == b ? 0 : jumps[Index(a, b)]; }
};

enum class Change {
    Same,  // the same systems and lanes
    Grew,  // systems or lanes were added, nothing else changed: see `added`
    Other, // a full rebuild is needed: see `why`
};

struct Edge {
    uint32_t a = 0, b = 0; // a < b
    int64_t length = 0;
};

// What changed from `before` (the galaxy at the last rebuild) to `now`.
inline Change Compare(const Graph& before, const Graph& now, std::vector<Edge>* added, const char** why) {
    added->clear();
    auto other = [&](const char* reason) {
        *why = reason;
        return Change::Other;
    };
    if (!now.complete)
        return other("a lane leads to a system the rebuild does not list");
    if (!before.symmetric || !now.symmetric)
        return other("a lane is one-way");
    if (now.Size() < before.Size())
        return other("systems were removed");
    bool grew = now.Size() > before.Size();
    std::vector<Lane> extra;
    for (uint32_t a = 0; a < now.Size(); ++a) {
        const bool existed = a < before.Size() && before.ids[a] != 0;
        if (existed && now.ids[a] != before.ids[a])
            return other("a system was removed or replaced");
        if (!existed && now.ids[a] != 0)
            grew = true;
        static const std::vector<Lane> kNone;
        const auto& old = a < before.Size() ? before.lanes[a] : kNone;
        const auto& cur = now.lanes[a];
        if (old.size() > cur.size())
            return other("a lane was removed");
        if (old.size() == cur.size()) {
            if (old != cur)
                return other("a lane was removed or changed");
            continue;
        }
        extra.clear();
        // Both sorted: the old lanes must all still be there, the rest are new.
        size_t i = 0;
        for (const Lane& lane : cur) {
            if (i < old.size() && old[i] == lane)
                ++i;
            else
                extra.push_back(lane);
        }
        if (i != old.size())
            return other("a lane was removed or changed");
        for (const Lane& lane : extra) {
            if (a < lane.to)
                added->push_back({a, lane.to, lane.length});
            else if (a == lane.to)
                return other("a lane leads to its own system");
            // lane.to < a: the same lane, added at lane.to, which `now.symmetric` pairs with this one
        }
    }
    if (!added->empty())
        grew = true;
    return grew ? Change::Grew : Change::Same;
}

// Adds lane u-v of length w to a table that holds the shortest distances without it.
inline void AddLane(Table& t, uint32_t u, uint32_t v, int64_t w) {
    const uint32_t n = t.n;
    if (u >= n || v >= n || u == v || w < 0)
        return;
    std::vector<int64_t> du(n), dv(n);
    std::vector<uint32_t> ju(n), jv(n);
    for (uint32_t x = 0; x < n; ++x) {
        const int64_t a = t.Distance(u, x), b = t.Distance(v, x);
        du[x] = a == kUnknown ? kInfinity : a;
        dv[x] = b == kUnknown ? kInfinity : b;
        ju[x] = t.Jumps(u, x);
        jv[x] = t.Jumps(v, x);
    }
    int64_t* dist = t.dist.data();
    uint16_t* jumps = t.jumps.data();
    for (uint32_t b = 1; b < n; ++b) {
        const int64_t dub = du[b], dvb = dv[b];
        if (dub >= kInfinity && dvb >= kInfinity)
            continue; // b is reached from neither end of the lane
        const uint32_t jub = ju[b], jvb = jv[b];
        const uint64_t row = uint64_t(b) * (b - 1) / 2;
        for (uint32_t a = 0; a < b; ++a) {
            // a -> u, the lane, v -> b; or a -> v, the lane, u -> b.
            int64_t best = kInfinity;
            uint32_t bestJumps = kNoJumps;
            if (du[a] < kInfinity && dvb < kInfinity) {
                best = du[a] + w + dvb;
                bestJumps = ju[a] + 1 + jvb;
            }
            if (dv[a] < kInfinity && dub < kInfinity) {
                const int64_t c = dv[a] + w + dub;
                const uint32_t cj = jv[a] + 1 + jub;
                if (c < best || (c == best && cj < bestJumps)) {
                    best = c;
                    bestJumps = cj;
                }
            }
            if (best >= kInfinity)
                continue;
            const int64_t cur = dist[row + a];
            if (cur == kUnknown || best < cur || (best == cur && bestJumps < jumps[row + a])) {
                dist[row + a] = best;
                jumps[row + a] = static_cast<uint16_t>((std::min)(bestJumps, uint32_t(kMaxJumps)));
            }
        }
    }
}

// The table for `now` from the table for the galaxy before, when Compare said Grew or Same.
inline void Update(Table& t, const Graph& now, const std::vector<Edge>& added) {
    t.Grow(now.Size());
    for (const Edge& e : added)
        AddLane(t, e.a, e.b, e.length);
}

// The reference: Dijkstra from every system, shortest distance first, then fewest jumps. Only for
// systems with lanes, as the game leaves pairs with a system without lanes unknown. Slow; for tests.
inline Table Reference(const Graph& g) {
    Table t;
    t.Reset(g.Size());
    const uint32_t n = g.Size();
    std::vector<int64_t> d(n);
    std::vector<uint32_t> j(n);
    std::vector<char> done(n);
    for (uint32_t s = 0; s < n; ++s) {
        if (g.lanes[s].empty())
            continue;
        std::fill(d.begin(), d.end(), kInfinity);
        std::fill(j.begin(), j.end(), kNoJumps);
        std::fill(done.begin(), done.end(), char(0));
        d[s] = 0;
        j[s] = 0;
        for (;;) {
            uint32_t x = n;
            for (uint32_t y = 0; y < n; ++y) {
                if (!done[y] && d[y] < kInfinity && (x == n || d[y] < d[x] || (d[y] == d[x] && j[y] < j[x])))
                    x = y;
            }
            if (x == n)
                break;
            done[x] = 1;
            for (const Lane& lane : g.lanes[x]) {
                const int64_t c = d[x] + lane.length;
                const uint32_t cj = j[x] + 1;
                if (c < d[lane.to] || (c == d[lane.to] && cj < j[lane.to])) {
                    d[lane.to] = c;
                    j[lane.to] = cj;
                }
            }
        }
        for (uint32_t x = 0; x < s; ++x) {
            if (d[x] < kInfinity && !g.lanes[x].empty()) {
                t.dist[Table::Index(s, x)] = d[x];
                t.jumps[Table::Index(s, x)] = static_cast<uint16_t>(j[x]);
            }
        }
    }
    return t;
}

// How two tables of the same size differ.
struct Difference {
    uint64_t pairs = 0, distances = 0, jumps = 0; // jumps: same distance, other jump count
    int64_t largest = 0;                          // the largest distance difference, both known
    uint64_t unknownOnOneSide = 0;
    uint32_t firstA = 0, firstB = 0; // the first pair that differs
    bool any = false;
};

inline Difference Diff(const Table& mine, const Table& game) {
    Difference r;
    const uint32_t n = (std::min)(mine.n, game.n);
    r.pairs = Table::Pairs(n);
    for (uint32_t b = 1; b < n; ++b) {
        for (uint32_t a = 0; a < b; ++a) {
            const uint64_t i = Table::Index(a, b);
            const int64_t x = mine.dist[i], y = game.dist[i];
            bool differs = false;
            if (x != y) {
                ++r.distances;
                differs = true;
                if (x == kUnknown || y == kUnknown)
                    ++r.unknownOnOneSide;
                else
                    r.largest = (std::max)(r.largest, x > y ? x - y : y - x);
            } else if (x != kUnknown && mine.jumps[i] != game.jumps[i]) {
                ++r.jumps;
                differs = true;
            }
            if (differs && !r.any) {
                r.any = true;
                r.firstA = a;
                r.firstB = b;
            }
        }
    }
    return r;
}

} // namespace lanedist
