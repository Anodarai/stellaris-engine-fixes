// Unit tests for totalwar.h: which occupied planets are handed over in a total war, and to whom.
#include <cstdio>

#include "../src/gameplay/totalwar.h"

using namespace totalwar;

static int failures = 0;
#define CHECK(c) \
    do { \
        if (!(c)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures; \
        } \
    } while (0)

// Countries: 1 and 2 (its subject) wage a total war on 3 and 4; 5 is neutral; 6 fights 3 in an ordinary war.
static int Side(uint32_t c) { return c == 1 || c == 2 ? 1 : c == 3 || c == 4 ? 2 : 0; }
static bool War(uint32_t a, uint32_t b) { return Side(a) && Side(b) && Side(a) != Side(b); }
static bool Together(uint32_t a, uint32_t b) { return Side(a) && Side(a) == Side(b); }

static std::vector<Transfer> Run(const std::vector<Planet>& p, uint32_t starbase) {
    return Transfers(p, starbase, War, Together);
}
static bool Is(const std::vector<Transfer>& t, uint32_t enemy, uint32_t conqueror) {
    return t.size() == 1 && t[0].enemy == enemy && t[0].conqueror == conqueror;
}

int main() {
    // The reported case after the starbase changed hands: the subject holds the planet.
    CHECK(Is(Run({{3, 2}}, 1), 3, 1));
    CHECK(Is(Run({{1, 1}, {3, 2}, {3, 1}}, 1), 3, 1));
    // The enemy's starbase still stands or is only occupied: the game's to settle.
    CHECK(Run({{3, 2}}, 3).empty());
    // Not all of the enemy's planets are held.
    CHECK(Run({{3, 2}, {3, 3}}, 1).empty());
    CHECK(Run({{3, 3}, {3, 2}}, 1).empty());
    // Another enemy's planet there doesn't matter to this one.
    CHECK(Is(Run({{3, 2}, {4, 4}}, 1), 3, 1));
    CHECK(Run({{3, 2}, {4, 1}}, 1).size() == 2);
    // No starbase, or a neutral's: the occupier takes it.
    CHECK(Is(Run({{3, 2}}, kNone), 3, 2));
    CHECK(Is(Run({{3, 2}, {3, 1}}, 5), 3, 2));
    // An ordinary war, or an outsider holding a part.
    CHECK(Run({{3, 6}}, 6).empty());
    CHECK(Run({{3, 6}}, kNone).empty());
    CHECK(Run({{3, 2}, {3, 6}}, 1).empty());
    // The defenders' side works the same.
    CHECK(Is(Run({{1, 4}}, 3), 1, 3));
    // Nothing occupied, nothing owned.
    CHECK(Run({{1, 1}, {3, 3}, {}}, 1).empty());
    CHECK(Run({}, 1).empty());
    if (failures) {
        printf("totalwar_test: %d failures\n", failures);
        return 1;
    }
    printf("totalwar_test: all passed\n");
    return 0;
}
