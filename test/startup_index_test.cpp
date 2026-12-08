// Unit tests for startup_index.h (TokenIndex, NameIndex, ReplaceAllOnePass).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/performance/startup_index.h"

namespace {

int g_fail = 0;
void Check(bool ok, const char* what) {
    if (!ok) {
        printf("FAIL: %s\n", what);
        ++g_fail;
    }
}

struct FakeDef {
    int32_t pad[3];
    int32_t token;
};

struct FakeObj {
    std::string key;
};

} // namespace

int main() {
    // 1. TokenIndex: grow, hit, miss, duplicate keeps first, shrink/reallocate rebuilds.
    {
        startup_opt::TokenIndex idx;
        std::vector<FakeDef> defs = {{{0}, 10}, {{0}, 20}, {{0}, 10}, {{0}, 30}};
        auto find = [&](int32_t tok) {
            return idx.Find(reinterpret_cast<const uint8_t*>(defs.data()), static_cast<int>(defs.size()), tok,
                            sizeof(FakeDef), offsetof(FakeDef, token));
        };
        Check(find(10) == 0, "token first duplicate wins");
        Check(find(20) == 1, "token hit 20");
        Check(find(30) == 3, "token hit 30");
        Check(find(99) == -1, "token miss 99");
        // Grow at end
        defs.push_back({{0}, 99});
        Check(find(99) == 4, "token hit after grow");
        // Mutate in place
        defs[1].token = 77;
        Check(find(20) == -1, "token stale hit triggers rebuild");
        Check(find(77) == 1, "token new value found after rebuild");
    }

    // 2. NameIndex: multi-slot, grow, miss, in-place swap detection.
    {
        std::vector<FakeObj> storage = {{"alpha"}, {"beta"}, {"gamma"}, {"delta"}, {"alpha"}};
        std::vector<const void*> slot0 = {&storage[0], &storage[1]};
        std::vector<const void*> slot1 = {&storage[2], &storage[3], &storage[4]};
        startup_opt::NameIndex idx([](const void* p) -> std::string_view {
            return static_cast<const FakeObj*>(p)->key;
        });
        int owner = 1;
        startup_opt::ArrayView views[2] = {
            {slot0.data(), static_cast<int>(slot0.size())},
            {slot1.data(), static_cast<int>(slot1.size())},
        };
        const void* out = nullptr;
        Check(idx.Find(&owner, views, 2, "alpha", &out) && out == &storage[0], "name first slot wins");
        Check(idx.Find(&owner, views, 2, "gamma", &out) && out == &storage[2], "name slot1 hit");
        Check(idx.Find(&owner, views, 2, "missing", &out) && out == nullptr, "name miss");

        // Swap an object in place in slot1
        FakeObj epsilon{"epsilon"};
        slot1[1] = &epsilon;
        Check(idx.Find(&owner, views, 2, "epsilon", &out) && out == &epsilon, "name swap detected on miss");
        Check(idx.Find(&owner, views, 2, "delta", &out) && out == nullptr, "name old swapped key gone");
    }

    // 3. ReplaceAllOnePass
    {
        std::string out;
        Check(startup_opt::ReplaceAllOnePass("hello world", "xyz", "abc", out) == 0, "replaceAll no match");
        Check(startup_opt::ReplaceAllOnePass("a$X$b$X$c", "$X$", "1234", out) == 2 && out == "a1234b1234c",
              "replaceAll expand");
        Check(startup_opt::ReplaceAllOnePass("aaaa", "aa", "b", out) == 2 && out == "bb",
              "replaceAll non-overlapping");
    }

    printf(g_fail ? "%d FAILURES\n" : "all startup_index tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
