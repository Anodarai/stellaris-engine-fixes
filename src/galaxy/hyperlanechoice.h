// Choose a hyperlane for a new system using raw fixed-point coordinates.
#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

#include "../numeric/numericmath.h"

namespace hyperlanechoice {

// Each coordinate must be in [-1000000000, 1000000000].
struct Point {
    int64_t x, y;
};
struct System {
    uint32_t id;
    Point position;
};
struct Lane {
    uint32_t a, b;
};

struct Options {
    int64_t clearance = 0; // Inclusive. Zero still detects systems on the segment.
    bool checkLanes = true;
    bool checkSystems = true;
};

struct ChoiceReport {
    int gameIndex = -1;
    bool gameClean = false;
    size_t crossedLanes = 0;
    std::optional<uint32_t> nearSystem; // First in system input order.
};

namespace detail {

inline Point Offset(Point a, Point b) {
    return {a.x - b.x, a.y - b.y};
}

// Each product is at most 4e18 in magnitude, and the dot product at most 8e18.
inline int64_t Dot(Point a, Point b) {
    return a.x * b.x + a.y * b.y;
}

inline int64_t DistanceSquared(Point a, Point b) {
    const Point offset = Offset(a, b);
    return Dot(offset, offset);
}

inline numeric::Sum Determinant(Point a, Point b) {
    numeric::Sum cross;
    cross.Add(a.x * b.y);
    cross.Subtract(a.y * b.x);
    return cross;
}

inline int Orientation(Point a, Point b, Point c) {
    const auto cross = Determinant(Offset(b, a), Offset(c, a));
    if (cross.high < 0)
        return -1;
    return (cross.high != 0 || cross.low != 0) ? 1 : 0;
}

struct Box {
    int64_t minX, maxX, minY, maxY;
};

inline Box Bounds(Point a, Point b) {
    return {(std::min)(a.x, b.x), (std::max)(a.x, b.x), (std::min)(a.y, b.y), (std::max)(a.y, b.y)};
}

struct ExistingLane {
    uint64_t key;
    Point a, b;
    Box box;
};

// A zero entry is empty. The caller keeps the table at most half full.
template <class Matches> inline size_t FindSlot(const std::vector<size_t>& slots, uint64_t key, Matches matches) {
    key = (key ^ (key >> 30)) * 0xbf58476d1ce4e5b9ULL;
    key = (key ^ (key >> 27)) * 0x94d049bb133111ebULL;
    size_t slot = static_cast<size_t>((key ^ (key >> 31)) % slots.size());
    while (slots[slot] && !matches(slots[slot] - 1)) {
        if (++slot == slots.size())
            slot = 0;
    }
    return slot;
}

inline std::vector<ExistingLane> ResolveLanes(const std::vector<System>& systems, const std::vector<Lane>& lanes) {
    if (systems.empty() || lanes.empty())
        return {};

    std::vector<size_t> systemSlots(systems.size() * 2);
    const auto systemSlot = [&](uint32_t id) {
        return FindSlot(systemSlots, id, [&](size_t i) { return systems[i].id == id; });
    };
    for (size_t i = 0; i < systems.size(); ++i)
        systemSlots[systemSlot(systems[i].id)] = i + 1;

    std::vector<size_t> laneSlots(lanes.size() * 2);
    std::vector<ExistingLane> resolved;
    resolved.reserve(lanes.size());
    for (const Lane& lane : lanes) {
        const uint64_t key = (uint64_t((std::min)(lane.a, lane.b)) << 32) | (std::max)(lane.a, lane.b);
        const size_t slot = FindSlot(laneSlots, key, [&](size_t i) { return resolved[i].key == key; });
        if (laneSlots[slot])
            continue;
        const size_t a = systemSlots[systemSlot(lane.a)], b = systemSlots[systemSlot(lane.b)];
        if (!a || !b)
            continue;
        const Point from = systems[a - 1].position, to = systems[b - 1].position;
        resolved.push_back({key, from, to, Bounds(from, to)});
        laneSlots[slot] = resolved.size();
    }
    return resolved;
}

inline bool Crosses(Point p, Point c, Box box, const ExistingLane& lane) {
    if (box.maxX < lane.box.minX || lane.box.maxX < box.minX || box.maxY < lane.box.minY || lane.box.maxY < box.minY)
        return false;

    const int aSide = Orientation(p, c, lane.a), bSide = Orientation(p, c, lane.b);
    if (aSide * bSide > 0)
        return false;
    if (aSide == 0 && bSide == 0) {
        // The boxes already overlap. Use an axis on which the segment has length.
        if (p.x != c.x)
            return (std::max)(box.minX, lane.box.minX) != c.x || (std::min)(box.maxX, lane.box.maxX) != c.x;
        return (std::max)(box.minY, lane.box.minY) != c.y || (std::min)(box.maxY, lane.box.maxY) != c.y;
    }
    const int cSide = Orientation(lane.a, lane.b, c);
    return cSide != 0 && Orientation(lane.a, lane.b, p) * cSide <= 0;
}

inline numeric::Unsigned128 Product(uint64_t a, uint64_t b) {
    numeric::Unsigned128 result;
    result.low = _umul128(a, b, &result.high);
    return result;
}

inline bool PassesNear(Point p, Point c, Point q, int64_t lengthSquared, int64_t clearanceSquared,
                       numeric::Unsigned128 crossLimit) {
    const Point offset = Offset(q, p);
    if (offset.x == 0 && offset.y == 0)
        return false;
    const Point direction = Offset(c, p);
    const int64_t projection = Dot(offset, direction);
    if (projection <= 0)
        return Dot(offset, offset) <= clearanceSquared;
    if (projection >= lengthSquared)
        return DistanceSquared(q, c) <= clearanceSquared;

    // The determinant magnitude fits 64 bits. Compare cross^2 <= clearance^2 * length^2.
    const uint64_t cross = numeric::Abs(Determinant(direction, offset)).low;
    return numeric::AtLeast(crossLimit, Product(cross, cross));
}

inline bool IsClean(Point p, const System& candidate, int64_t lengthSquared, const std::vector<System>& systems,
                    const std::vector<ExistingLane>& lanes, const Options& options, ChoiceReport* report) {
    const Point c = candidate.position;
    const Box box = Bounds(p, c);
    bool clean = true;
    for (const ExistingLane& lane : lanes) {
        if (Crosses(p, c, box, lane)) {
            if (!report)
                return false;
            ++report->crossedLanes;
            clean = false;
        }
    }
    if (options.checkSystems) {
        // 3e9 exceeds the galaxy's diagonal and its square fits in int64_t.
        const int64_t clearance = std::clamp<int64_t>(options.clearance, 0, 3000000000LL);
        const int64_t clearanceSquared = clearance * clearance;
        const auto crossLimit = Product(clearanceSquared, lengthSquared);
        const Box expanded{box.minX - clearance, box.maxX + clearance, box.minY - clearance, box.maxY + clearance};
        for (const System& system : systems) {
            const Point q = system.position;
            if (q.x < expanded.minX || q.x > expanded.maxX || q.y < expanded.minY || q.y > expanded.maxY)
                continue;
            if (system.id != candidate.id && PassesNear(p, c, q, lengthSquared, clearanceSquared, crossLimit)) {
                if (report)
                    report->nearSystem = system.id;
                return false;
            }
        }
    }
    return clean;
}

} // namespace detail

inline int GameChoice(Point p, const std::vector<System>& candidates) {
    int best = -1;
    int64_t bestDistance = INT64_MAX;
    for (size_t i = 0; i < candidates.size(); ++i) {
        const int64_t distance = detail::DistanceSquared(p, candidates[i].position);
        if (distance != 0 && distance < bestDistance) {
            best = static_cast<int>(i);
            bestDistance = distance;
        }
    }
    return best;
}

// The same, with the game's own pick given: the game measures distance in rounded fixed point, so
// near ties can differ from GameChoice, and a clean pick of the game's must stay what it is.
inline int ChooseTargetFrom(int game, Point p, const std::vector<System>& candidates,
                            const std::vector<System>& systems, const std::vector<Lane>& lanes, Options options = {},
                            ChoiceReport* report = nullptr) {
    if (game >= static_cast<int>(candidates.size()))
        game = -1;
    if (report) {
        *report = {};
        report->gameIndex = game;
    }
    if (game < 0)
        return -1;

    const auto resolved =
        options.checkLanes ? detail::ResolveLanes(systems, lanes) : std::vector<detail::ExistingLane>{};
    const System& gameTarget = candidates[game];
    const bool gameClean = detail::IsClean(p, gameTarget, detail::DistanceSquared(p, gameTarget.position), systems,
                                           resolved, options, report);
    if (report)
        report->gameClean = gameClean;
    if (gameClean)
        return game;

    int best = game;
    int64_t bestDistance = INT64_MAX;
    for (size_t i = 0; i < candidates.size(); ++i) {
        if (i == static_cast<size_t>(game))
            continue;
        const int64_t distance = detail::DistanceSquared(p, candidates[i].position);
        if (distance != 0 && distance < bestDistance &&
            detail::IsClean(p, candidates[i], distance, systems, resolved, options, nullptr)) {
            best = static_cast<int>(i);
            bestDistance = distance;
        }
    }
    return best;
}

inline int ChooseTarget(Point p, const std::vector<System>& candidates, const std::vector<System>& systems,
                        const std::vector<Lane>& lanes, Options options = {}, ChoiceReport* report = nullptr) {
    return ChooseTargetFrom(GameChoice(p, candidates), p, candidates, systems, lanes, options, report);
}

} // namespace hyperlanechoice
