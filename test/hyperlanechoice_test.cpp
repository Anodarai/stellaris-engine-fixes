// Unit tests for hyperlanechoice.h.
#include <cstdio>
#include <random>
#include <set>
#include <utility>

#include "../src/galaxy/hyperlanechoice.h"

using namespace hyperlanechoice;

static int g_failures = 0;

static void Expect(const char* name, bool ok) {
    if (!ok) {
        ++g_failures;
        printf("FAIL %s\n", name);
    }
}

static bool SameReport(const ChoiceReport& a, const ChoiceReport& b) {
    return a.gameIndex == b.gameIndex && a.gameClean == b.gameClean && a.crossedLanes == b.crossedLanes &&
           a.nearSystem == b.nearSystem;
}

static void ExpectChoice(const char* name, Point p, const std::vector<System>& candidates,
                         const std::vector<System>& systems, const std::vector<Lane>& lanes, Options options,
                         int expected, const ChoiceReport& expectedReport) {
    ChoiceReport report{99, true, 99, 99};
    const int chosen = ChooseTarget(p, candidates, systems, lanes, options, &report);
    Expect(name, chosen == expected && SameReport(report, expectedReport));
    Expect(name, ChooseTarget(p, candidates, systems, lanes, options) == expected);
}

static void Examples() {
    const Point p{0, 0};
    const System first{1, {10, 0}}, second{2, {0, 12}}, third{3, {-12, 0}}, zero{4, p};
    const System low{5, {5, -3}}, high{6, {5, 3}}, near{7, {5, 1}}, on{8, {5, 0}};
    const std::vector<System> candidates{zero, second, first, third};

    Expect("game skips zero and keeps first tie", GameChoice(p, {zero, second, third}) == 1);
    Expect("game takes a later closer candidate", GameChoice(p, candidates) == 2);
    ExpectChoice("empty candidates", p, {}, {}, {}, {}, -1, {});
    ExpectChoice("only zero-distance candidates", p, {zero}, {zero}, {}, {}, -1, {});
    ExpectChoice("clean game target including system at P", p, candidates, candidates, {}, {}, 2, {2, true, 0, {}});
    ExpectChoice("crossing and tied alternatives", p, candidates, {first, second, third, low, high}, {{5, 6}}, {}, 1,
                 {2, false, 1, {}});
    ExpectChoice("independent lane option", p, candidates, {first, second, third, low, high}, {{5, 6}},
                 {0, false, true}, 2, {2, true, 0, {}});
    ExpectChoice("clearance includes its boundary", p, candidates, {first, second, third, near}, {}, {1}, 1,
                 {2, false, 0, 7});
    ExpectChoice("zero clearance includes a system on the lane", p, candidates, {first, second, third, on}, {}, {}, 1,
                 {2, false, 0, 8});
    ExpectChoice("system just outside clearance", p, candidates, {first, near}, {}, {}, 2, {2, true, 0, {}});
    ExpectChoice("clearance extends past the candidate", p, candidates, {first, {9, {11, 1}}}, {}, {2}, 1,
                 {2, false, 0, 9});
    ExpectChoice("clearance extends behind P", p, {first, second}, {first, second, {9, {-1, 0}}}, {}, {1}, 0,
                 {0, false, 0, 9});
    ExpectChoice("independent system option", p, candidates, {first, on}, {}, {1, true, false}, 2, {2, true, 0, {}});

    ExpectChoice("lane ending at candidate", p, candidates, {first, high}, {{6, 1}}, {}, 2, {2, true, 0, {}});
    ExpectChoice("collinear contact only at candidate", p, candidates, {first, {9, {13, 0}}}, {{1, 9}}, {}, 2,
                 {2, true, 0, {}});
    ExpectChoice("contact only at candidate inside existing lane", p, candidates, {first, {9, {10, -3}}, {10, {10, 3}}},
                 {{9, 10}}, {}, 2, {2, true, 0, {}});
    ExpectChoice("touch at P counts", p, candidates, {first, zero, low}, {{4, 5}}, {}, 2, {2, false, 1, {}});
    ExpectChoice("touch at third system counts", p, candidates, {first, low, on}, {{5, 8}}, {0, true, false}, 1,
                 {2, false, 1, {}});
    ExpectChoice("collinear overlap at shared candidate", p, candidates, {first, on}, {{1, 8}}, {0, true, false}, 1,
                 {2, false, 1, {}});
    ExpectChoice("vertical collinear overlap", p, {second, third}, {second, third, {9, {0, 5}}}, {{2, 9}},
                 {0, true, false}, 1, {0, false, 1, {}});
    ExpectChoice("reversed lanes count once, report all baseline obstructions", p, candidates,
                 {first, low, high, near, on}, {{5, 6}, {6, 5}, {5, 6}, {7, 5}}, {1}, 1, {2, false, 2, 7});
    ExpectChoice("no clean candidate falls back to game's pick", p, {first}, {first, low, high}, {{5, 6}}, {}, 0,
                 {0, false, 1, {}});

    // The game's own pick is kept when clean, even where the raw distance would choose another.
    ChoiceReport report;
    Expect("given clean game pick kept", ChooseTargetFrom(3, p, candidates, candidates, {}, {}, &report) == 3 &&
                                             report.gameIndex == 3 && report.gameClean);
    Expect("given crossing game pick replaced by nearest clean",
           ChooseTargetFrom(2, p, candidates, {first, second, third, low, high}, {{5, 6}}, {}, &report) == 1 &&
               !report.gameClean && report.crossedLanes == 1);
    Expect("given pick out of range", ChooseTargetFrom(9, p, candidates, candidates, {}, {}, &report) == -1);
}

struct WidePoint {
    long double x, y;
};

static WidePoint Delta(Point a, Point b) {
    return {static_cast<long double>(a.x) - b.x, static_cast<long double>(a.y) - b.y};
}

static long double Inner(WidePoint a, WidePoint b) {
    return a.x * b.x + a.y * b.y;
}

static long double Cross(WidePoint a, WidePoint b) {
    return a.x * b.y - a.y * b.x;
}

static bool ReferenceCrossing(Point p, Point c, Point a, Point b) {
    const WidePoint ray = Delta(c, p), lane = Delta(b, a), offset = Delta(a, p);
    const long double denom = Cross(ray, lane);
    if (denom != 0) {
        const long double t = Cross(offset, lane) / denom, u = Cross(offset, ray) / denom;
        return 0 <= t && t < 1 && 0 <= u && u <= 1;
    }
    if (Cross(offset, ray) != 0)
        return false;
    const long double lengthSquared = Inner(ray, ray);
    const long double t0 = Inner(offset, ray), t1 = Inner(Delta(b, p), ray);
    return (std::max)(t0, t1) >= 0 && (std::min)(t0, t1) < lengthSquared;
}

static bool ReferenceNear(Point p, Point c, Point q, long double clearance) {
    if (p.x == q.x && p.y == q.y)
        return false;
    const WidePoint ray = Delta(c, p), offset = Delta(q, p);
    const long double lengthSquared = Inner(ray, ray), projection = Inner(offset, ray);
    if (projection < 0)
        return Inner(offset, offset) <= clearance * clearance;
    if (projection > lengthSquared) {
        const WidePoint end = Delta(q, c);
        return Inner(end, end) <= clearance * clearance;
    }
    // Scaled squared distance after subtracting the projection.
    return (Inner(offset, offset) - clearance * clearance) * lengthSquared <= projection * projection;
}

static int ReferenceChoice(Point p, const std::vector<System>& candidates, const std::vector<System>& systems,
                           const std::vector<Lane>& lanes, Options options, ChoiceReport& report) {
    int nearest = -1, clean = -1;
    long double bestDistance = 0, cleanDistance = 0;
    for (size_t i = 0; i < candidates.size(); ++i) {
        const System& c = candidates[i];
        const WidePoint ray = Delta(c.position, p);
        const long double distance = Inner(ray, ray);
        if (distance == 0)
            continue;
        ChoiceReport current{static_cast<int>(i), true, 0, {}};
        if (options.checkLanes) {
            const auto find = [&](uint32_t id) {
                return std::find_if(systems.begin(), systems.end(), [=](const System& s) { return s.id == id; });
            };
            std::set<std::pair<uint32_t, uint32_t>> seen;
            for (Lane lane : lanes) {
                if (!seen.insert((std::minmax)(lane.a, lane.b)).second)
                    continue;
                const auto a = find(lane.a), b = find(lane.b);
                if (a != systems.end() && b != systems.end() &&
                    ReferenceCrossing(p, c.position, a->position, b->position))
                    ++current.crossedLanes;
            }
        }
        if (options.checkSystems) {
            const auto clearance = static_cast<long double>((std::max)(int64_t{0}, options.clearance));
            for (const System& system : systems) {
                if (system.id != c.id && ReferenceNear(p, c.position, system.position, clearance)) {
                    current.nearSystem = system.id;
                    break;
                }
            }
        }
        current.gameClean = current.crossedLanes == 0 && !current.nearSystem;
        if (nearest < 0 || distance < bestDistance) {
            nearest = static_cast<int>(i);
            bestDistance = distance;
            report = current;
        }
        if (current.gameClean && (clean < 0 || distance < cleanDistance)) {
            clean = static_cast<int>(i);
            cleanDistance = distance;
        }
    }
    return clean < 0 ? nearest : clean;
}

static bool MatchesReference(Point p, const std::vector<System>& candidates, const std::vector<System>& systems,
                             const std::vector<Lane>& lanes, Options options) {
    ChoiceReport actual, expected;
    const int want = ReferenceChoice(p, candidates, systems, lanes, options, expected);
    const int got = ChooseTarget(p, candidates, systems, lanes, options, &actual);
    return got == want && SameReport(actual, expected) && GameChoice(p, candidates) == expected.gameIndex;
}

static void LargeCoordinates() {
    constexpr int64_t limit = 1000000000;
    const Point corner{-limit, -limit}, left{-limit, 0};
    const System diagonal{0, {limit, limit}}, upper{UINT32_MAX, {-limit, limit}}, lower{1, {limit, -limit}};
    Expect("large distances and crossing",
           MatchesReference(corner, {diagonal}, {diagonal, upper, lower}, {{upper.id, lower.id}}, {0, true, false}));
    Expect("large clearance and clean alternative",
           MatchesReference(corner, {diagonal, upper}, {diagonal, upper, {3, {-limit, 0}}}, {}, {500000000}));
    Expect("large distance ranking", MatchesReference(corner, {diagonal, upper, lower}, {}, {}, {}));
    const System right{2, {limit, 0}}, above{3, {-limit + 1, limit}};
    Expect("large clearance within one raw unit", MatchesReference(left, {right}, {right, above}, {}, {limit - 1}));
    Expect("large clearance at exact equality", MatchesReference(left, {right}, {right, above}, {}, {limit}));
    Expect("maximum clearance", MatchesReference(corner, {diagonal}, {lower}, {}, {INT64_MAX}));
    ExpectChoice("sub-unit precision near a long diagonal", {-limit, -limit}, {{1, {limit, limit - 1}}},
                 {{2, {limit - 1, limit - 2}}}, {}, {0}, 0, {0, true, 0, {}});
}

static void RandomCases() {
    std::mt19937 rng(0x51e11a);
    for (int trial = 0; trial < 5000; ++trial) {
        const int radius = trial % 2 ? 5 : 40;
        const auto coord = [&] { return static_cast<int>(rng() % (2 * radius + 1)) - radius; };
        const Point p{coord(), coord()};
        std::vector<System> systems, candidates;
        std::vector<Lane> lanes;
        const uint32_t systemCount = 2 + rng() % 19;
        for (uint32_t i = 0; i < systemCount; ++i) {
            const uint32_t id = i * 16777213u;
            systems.push_back({id, {coord(), coord()}});
            if (rng() % 2)
                candidates.push_back(systems.back());
        }
        std::shuffle(candidates.begin(), candidates.end(), rng);
        const uint32_t laneCount = rng() % 30;
        for (uint32_t i = 0; i < laneCount; ++i) {
            const uint32_t a = systems[rng() % systemCount].id, b = systems[rng() % systemCount].id;
            if (a != b) {
                lanes.push_back({a, b});
                if (rng() % 2)
                    lanes.push_back({b, a});
            }
        }
        const Options options{static_cast<int64_t>(rng() % 7), rng() % 4 != 0, rng() % 4 != 0};
        if (!MatchesReference(p, candidates, systems, lanes, options)) {
            ++g_failures;
            printf("FAIL random trial %d\n", trial);
            return;
        }
    }
}

int main() {
    Examples();
    LargeCoordinates();
    RandomCases();
    if (g_failures)
        printf("%d FAILURES\n", g_failures);
    else
        printf("all hyperlanechoice tests passed (5000 randomized cases)\n");
    return g_failures ? 1 : 0;
}
