// Unit tests for joblimits.h: the game's rule for a limit, and that a load's drop and return of a
// job's maximum leaves the saved limits alone, also when the job was removed and made anew.
#include <cstdio>

#include "../src/gameplay/joblimits.h"

using namespace joblimits;

static int failures = 0;
#define CHECK(c) \
    do { \
        if (!(c)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures; \
        } \
    } while (0)

constexpr int64_t kOne = 100000;

// What CreateAndDestroyJobs does to one job.
static void Refresh(Values& v, int64_t maximum) {
    v.manual = NextLimit(v.manual, v.maximum, maximum);
    v.automated = NextLimit(v.automated, v.maximum, maximum);
    v.maximum = maximum;
}

int main() {
    CHECK(NextLimit(0, 800, 400) == 0);
    CHECK(NextLimit(0, 400, 800) == 400); // the bug's second half
    CHECK(NextLimit(500, 800, 400) == 400);
    CHECK(NextLimit(300, 400, 400) == 300);
    CHECK(NextLimit(500, 400, 400) == 400);
    CHECK(NextLimit(-kOne, -kOne, -kOne) == -kOne);

    int soldierType = 0, minerType = 0, newType = 0;
    const void *soldier = &soldierType, *miner = &minerType, *fresh = &newType;

    for (int64_t limit : {int64_t(0), 200 * kOne, 400 * kOne, 600 * kOne, 800 * kOne}) {
        Record r;
        Values job{800 * kOne, limit, limit};
        const Values saved = job;
        CHECK(!r.Knows(7));
        r.Remember(7, {{nullptr, soldier, job}});
        CHECK(r.Knows(7) && !r.Knows(8) && r.Jobs() == 1 && r.Colonies() == 1);
        for (int64_t maximum : {400 * kOne, 800 * kOne}) {
            Refresh(job, maximum);
            Values v;
            CHECK(r.Restore(7, {nullptr, soldier, job}, v));
            job = v;
            CHECK(job.manual <= job.maximum && job.manual >= 0);
        }
        CHECK(job == saved);
    }
    { // The governor is the job's only source: gone after the first refresh, new after the second.
        Record r;
        r.Remember(7, {{nullptr, soldier, {400 * kOne, 0, 400 * kOne}}, {nullptr, miner, {200 * kOne, 100 * kOne, 200 * kOne}}});
        Values made{};
        Refresh(made, 400 * kOne);
        CHECK(made.manual == 400 * kOne);
        Values v;
        CHECK(r.Restore(7, {nullptr, soldier, made}, v));
        CHECK(v.manual == 0 && v.automated == 400 * kOne && v.maximum == 400 * kOne);
        CHECK(!r.Restore(7, {nullptr, fresh, made}, v)); // not in the save: the game's
        CHECK(!r.Restore(8, {nullptr, soldier, made}, v));
        r.Clear();
        CHECK(!r.Knows(7) && r.Jobs() == 0);
    }
    { // A maximum that really changed: the same as the game's single step.
        for (int64_t to : {0 * kOne, 100 * kOne, 300 * kOne, 900 * kOne}) {
            Values game{300 * kOne, 200 * kOne, 300 * kOne};
            const Values saved = game;
            Refresh(game, to);
            CHECK(FromSave(saved, game) == game);
        }
    }
    { // An old save's missing automation limit stays what the game filled in.
        const Values v = FromSave({300 * kOne, 0, -kOne}, {300 * kOne, 50 * kOne, 300 * kOne});
        CHECK(v.manual == 0 && v.automated == 300 * kOne);
    }
    if (failures) {
        printf("joblimits_test: %d failures\n", failures);
        return 1;
    }
    printf("joblimits_test: all passed\n");
    return 0;
}
