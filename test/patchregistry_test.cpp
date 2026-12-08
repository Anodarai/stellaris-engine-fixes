// Unit tests for locate.h's record of the mod's own patches: FindInCode and FindPointer must find
// code and vtable slots as the game shipped them after another feature has overwritten them.
#include <cstdio>
#include <cstring>
#include <vector>

#include "../src/core/locate.h"

static int g_failures = 0;

#define EXPECT(cond)                                                                                                   \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            ++g_failures;                                                                                              \
            printf("FAIL line %d: %s\n", __LINE__, #cond);                                                             \
        }                                                                                                              \
    } while (0)

// Writes as the mod does: record first, then change the bytes.
static void Patch(uint8_t* at, const std::vector<uint8_t>& bytes) {
    locate::RecordPatch(at, bytes.data(), bytes.size());
    memcpy(at, bytes.data(), bytes.size());
}

static std::vector<uint8_t> Jump() {
    return {0xFF, 0x25, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8};
}

int main() {
    // A fake image: one code section, one data section.
    std::vector<uint8_t> code(4096, 0xCC), data(256, 0);
    const uint8_t fn[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x6C, 0x24, 0x20, 0x56, 0x57, 0x41, 0x56,
                          0x48, 0x83, 0xEC, 0x20, 0xE8, 0x11, 0x22, 0x33, 0x44, 0x45, 0x33, 0xF6};
    const char* pattern = "48 89 5C 24 18 48 89 6C 24 20 56 57 41 56 48 83 EC 20 E8 ?? ?? ?? ?? 45 33 F6";
    uint8_t* at = code.data() + 1000;
    memcpy(at, fn, sizeof(fn));
    // The same function at the very start of the section, to cover a patch there.
    memcpy(code.data(), fn, sizeof(fn));
    code[sizeof(fn) - 1] = 0x00; // ...but different in its last byte, so it doesn't match

    locate::Image img;
    img.base = code.data();
    img.pointerBase = reinterpret_cast<uintptr_t>(code.data());
    img.code.push_back({code.data(), code.data() + code.size()});
    img.data.push_back({data.data(), data.data() + data.size()});

    auto hits = locate::FindInCode(img, pattern);
    EXPECT(hits.size() == 1 && hits[0] == at);

    // Hooked: the first 14 bytes replaced by a jump. Still found, at the same place.
    Patch(at, Jump());
    EXPECT(memcmp(at, fn, 14) != 0);
    hits = locate::FindInCode(img, pattern);
    EXPECT(hits.size() == 1 && hits[0] == at);
    EXPECT(locate::PatchedBy(at, 1) == at);
    EXPECT(locate::PatchedBy(at + 13, 4) == at);
    EXPECT(locate::PatchedBy(at + 14, 4) == nullptr);
    EXPECT(locate::PatchedBy(at - 4, 4) == nullptr);
    uint8_t original[sizeof(fn)];
    locate::OriginalBytes(at, sizeof(fn), original);
    EXPECT(memcmp(original, fn, sizeof(fn)) == 0);

    // A second write inside the pattern, past the jump (an inline patch): still found.
    Patch(at + 23, {0x90, 0x90, 0x90});
    hits = locate::FindInCode(img, pattern);
    EXPECT(hits.size() == 1 && hits[0] == at);

    // A pattern that only matches the patched bytes is not found.
    hits = locate::FindInCode(img, "FF 25 00 00 00 00 01 02 03 04 05 06 07 08 48 83 EC 20");
    EXPECT(hits.empty());

    // A copy of the function elsewhere makes it ambiguous again.
    memcpy(code.data() + 3000, fn, sizeof(fn));
    hits = locate::FindInCode(img, pattern);
    EXPECT(hits.size() == 2);
    std::string error;
    EXPECT(locate::FindOne(img, "fn", pattern, error) == nullptr);
    memset(code.data() + 3000, 0xCC, sizeof(fn));

    // A patch at the start of the section (the overlay copy is clipped there).
    code[sizeof(fn) - 1] = fn[sizeof(fn) - 1];
    Patch(code.data(), Jump());
    hits = locate::FindInCode(img, pattern);
    EXPECT(hits.size() == 2 && hits[0] == code.data() && hits[1] == at);
    // Taking a patch back (writing the original bytes) forgets it.
    Patch(code.data(), std::vector<uint8_t>(fn, fn + 14));
    EXPECT(locate::PatchedBy(code.data(), 14) == nullptr);
    code[sizeof(fn) - 1] = 0x00;
    hits = locate::FindInCode(img, pattern);
    EXPECT(hits.size() == 1 && hits[0] == at);

    // A vtable slot the mod swapped is still found by the function it held.
    auto* slots = reinterpret_cast<uintptr_t*>(data.data());
    slots[5] = reinterpret_cast<uintptr_t>(at);
    size_t count = 0;
    EXPECT(locate::FindPointer(img, at, &count) == &slots[5] && count == 1);
    const uintptr_t hook = 0x123456789ABCull;
    locate::RecordPatch(reinterpret_cast<uint8_t*>(&slots[5]), &hook, sizeof(hook));
    slots[5] = hook;
    EXPECT(locate::FindPointer(img, at, &count) == &slots[5] && count == 1);
    // ...and a slot the mod pointed at the function doesn't count.
    const uintptr_t toFn = reinterpret_cast<uintptr_t>(at);
    locate::RecordPatch(reinterpret_cast<uint8_t*>(&slots[9]), &toFn, sizeof(toFn));
    slots[9] = toFn;
    EXPECT(locate::FindPointer(img, at, &count) == &slots[5] && count == 1);

    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("patchregistry_test: all passed\n");
    return 0;
}
