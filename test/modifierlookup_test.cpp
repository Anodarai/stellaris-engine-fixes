// Tests for modifierlookup.h ([speed] fast_modifier_lookup): the token index against the game's front
// to back search, the loop stub entered as TryAddDynamicModifier enters it, and, given a stellaris.exe,
// the locator. Usage: modifierlookup_test.exe [<stellaris.exe>]
#include <windows.h>

#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <random>

#include "../src/performance/modifierlookup.h"

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        ++failures;
    }
}

// The index answers what the linear search answers while the table grows (with duplicates) and
// shrinks; asking with a smaller count than before also counts as shrinking.
void TestIndex() {
    std::mt19937 rng(12345);
    std::vector<int32_t> table;
    modlookup::TokenIndex index;
    auto at = [&table](int64_t i) { return table[static_cast<size_t>(i)]; };
    uint64_t lookups = 0;
    for (int round = 0; round < 4000; ++round) {
        const int op = static_cast<int>(rng() % 100);
        if (op < 40)
            table.push_back(static_cast<int32_t>(rng() % 3000)); // duplicates on purpose
        else if (op < 42 && !table.empty())
            table.resize(rng() % table.size()); // shorter, then grows with other tokens
        for (int k = 0; k < 8; ++k) {
            const int32_t token = static_cast<int32_t>(rng() % 3200);
            const int64_t count = static_cast<int64_t>(table.size());
            const int64_t want = modlookup::TokenIndex::Linear(token, count, at);
            const int64_t got = index.Find(token, count, at);
            ++lookups;
            if (got != want) {
                printf("FAIL token %d of %lld: index %lld, linear %lld\n", token, static_cast<long long>(count),
                       static_cast<long long>(got), static_cast<long long>(want));
                ++failures;
                return;
            }
        }
    }
    printf("index: %llu lookups, %llu entries indexed, %llu rebuilds\n", static_cast<unsigned long long>(lookups),
           static_cast<unsigned long long>(index.stats().indexed),
           static_cast<unsigned long long>(index.stats().rebuilds));

    // An entry changed in place under a hit: the stale hit starts the index over.
    std::vector<int32_t> shortTable = {5, 6, 7, 6};
    modlookup::TokenIndex fresh;
    auto at2 = [&shortTable](int64_t i) { return shortTable[static_cast<size_t>(i)]; };
    Check(fresh.Find(6, 4, at2) == 1, "first match");
    shortTable[1] = 9;
    Check(fresh.Find(6, 4, at2) == 3, "a changed first match is found again");
    Check(fresh.Find(9, 4, at2) == 1, "the changed entry's new token");
}

// Appends only (the game's case): every answer equals the linear search's, hits and misses.
void TestAppendOnly() {
    std::vector<int32_t> table;
    modlookup::TokenIndex index;
    auto at = [&table](int64_t i) { return table[static_cast<size_t>(i)]; };
    for (int32_t i = 0; i < 5000; ++i) {
        const int32_t token = (i * 7919) % 6007;
        const int64_t count = static_cast<int64_t>(table.size());
        Check(index.Find(token, count, at) == modlookup::TokenIndex::Linear(token, count, at), "append-only lookup");
        if (index.Find(token, count, at) < 0)
            table.push_back(token);
        Check(index.Find(table[i / 2], static_cast<int64_t>(table.size()), at) ==
                  modlookup::TokenIndex::Linear(table[i / 2], static_cast<int64_t>(table.size()), at),
              "append-only hit");
    }
    Check(index.stats().rebuilds == 0, "append-only never rebuilds");
}

// The stub, entered with ebx = token and rax = count and a 16-byte aligned stack, as the game enters
// it. The harness returns r8 from the found code and count | 1 << 62 from the not-found code.
struct Entry {
    uint8_t pad[0x90];
    int32_t token;
    int32_t type;
    uint8_t rest[0x18];
};
static_assert(sizeof(Entry) == 0xb0, "the game's definition size");

Entry* g_table = nullptr;
int64_t g_tableCount = 0;
modlookup::TokenIndex* g_index = nullptr;
uint64_t g_calls = 0;

int64_t __fastcall StubFind(int32_t token, int64_t count) {
    ++g_calls;
    auto at = [](int64_t i) { return g_table[i].token; };
    return g_index->Find(token, count, at);
}

void TestStub() {
    auto* mem = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!mem) {
        printf("FAIL VirtualAlloc\n");
        ++failures;
        return;
    }
    // found: mov rax,r8 / pop rbx / ret
    const uint8_t found[] = {0x4C, 0x89, 0xC0, 0x5B, 0xC3};
    // notFound: bts rax,62 / pop rbx / ret
    const uint8_t notFound[] = {0x48, 0x0F, 0xBA, 0xE8, 0x3E, 0x5B, 0xC3};
    memcpy(mem, found, sizeof(found));
    memcpy(mem + 16, notFound, sizeof(notFound));
    std::vector<uint8_t> stub = modlookup::BuildLoopStub(reinterpret_cast<const void*>(&StubFind), &g_table, 0xb0, mem,
                                                         mem + 16);
    memcpy(mem + 64, stub.data(), stub.size());
    // entry(token, count): push rbx / mov ebx,ecx / mov rax,rdx / jmp stub (rel32)
    uint8_t* entry = mem + 512;
    const uint8_t head[] = {0x53, 0x89, 0xCB, 0x48, 0x89, 0xD0, 0xE9};
    memcpy(entry, head, sizeof(head));
    const int32_t rel = static_cast<int32_t>((mem + 64) - (entry + sizeof(head) + 4));
    memcpy(entry + sizeof(head), &rel, 4);
    FlushInstructionCache(GetCurrentProcess(), mem, 4096);
    using EntryFn = uint64_t (*)(int32_t, int64_t);
    auto run = reinterpret_cast<EntryFn>(entry);

    std::vector<Entry> table(600);
    for (size_t i = 0; i < table.size(); ++i) {
        table[i].token = static_cast<int32_t>((i * 37) % 500); // tokens repeat after 500
        table[i].type = static_cast<int32_t>(i);
    }
    g_table = table.data();
    modlookup::TokenIndex index;
    g_index = &index;
    int checked = 0;
    for (int64_t count = 0; count <= static_cast<int64_t>(table.size()); count += 50) {
        g_tableCount = count;
        for (int32_t token = -1; token < 520; token += 3) {
            const uint64_t got = run(token, count);
            int64_t want = -1;
            for (int64_t i = 0; i < count; ++i)
                if (table[static_cast<size_t>(i)].token == token) {
                    want = i;
                    break;
                }
            const uint64_t expect = want >= 0 ? reinterpret_cast<uint64_t>(&table[static_cast<size_t>(want)])
                                              : (static_cast<uint64_t>(count) | (1ull << 62));
            if (got != expect) {
                printf("FAIL stub: token %d of %lld gave 0x%llx, expected 0x%llx\n", token,
                       static_cast<long long>(count), static_cast<unsigned long long>(got),
                       static_cast<unsigned long long>(expect));
                ++failures;
                return;
            }
            ++checked;
        }
    }
    Check(g_calls == static_cast<uint64_t>(checked), "the stub asks once per lookup");
    printf("stub: %zu bytes, %d lookups\n", stub.size(), checked);
    VirtualFree(mem, 0, MEM_RELEASE);
}

int TestImage(const char* path) {
    HMODULE module = LoadLibraryExA(path, nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module) {
        printf("FAIL cannot map %s\n", path);
        return 1;
    }
    auto base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(module) & ~static_cast<uintptr_t>(3));
    locate::Image img = locate::Describe(base);
    modlookup::Locations loc;
    std::string error;
    if (!modlookup::Locate(img, loc, error)) {
        printf("FAIL %s\n", error.c_str());
        return 1;
    }
    auto rva = [base](const uint8_t* p) { return static_cast<unsigned long long>(p - base); };
    printf("TryAddDynamicModifier loop +%llX (found +%llX, after +%llX), GetTypeFromToken +%llX, "
           "table +%llX/+%llX, 0x%zx bytes, token +0x%zx, type +0x%zx\n",
           rva(loc.loop), rva(loc.found), rva(loc.notFound), rva(loc.getType), rva(loc.data), rva(loc.count),
           loc.stride, loc.token, loc.type);
    Check(loc.stride == 0xb0 && loc.token == 0x90 && loc.type == 0x94, "the definition layout of 4.5.2-4.6.1");
    Check(loc.found > loc.notFound && loc.found - loc.notFound < 0x200, "the found code is later in the function");
    Check(loc.found[0] == 0x41 && loc.found[1] == 0x8B && loc.found[2] == 0x80, "the found code reads [r8+type]");
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    TestIndex();
    TestAppendOnly();
    TestStub();
    if (argc > 1 && TestImage(argv[1]) != 0)
        ++failures;
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}
