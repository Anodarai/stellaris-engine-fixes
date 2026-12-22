// Tests for districtguard.h ([numeric_fixes] remove_all_districts_guard): runs the stub on fake colonies
// for both colony registers and, given a stellaris.exe, checks that the effect is found once with the
// bytes the stub replaces and an epilogue where the empty path goes.
// Usage: districtguard_test.exe [<stellaris.exe>]
#include <windows.h>

#include <cinttypes>
#include <cstdio>
#include <cstring>

#include "../src/numeric/districtguard.h"

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        ++failures;
    }
}

void Put(uint8_t*& p, std::initializer_list<uint8_t> bytes) {
    for (uint8_t b : bytes)
        *p++ = b;
}
void Put64(uint8_t*& p, uint64_t v) {
    memcpy(p, &v, sizeof(v));
    p += sizeof(v);
}

// Code around the stub, in place of the game's:
//   entry(colony):  push rdi; push rsi; colony in rdi or rsi; jmp stub
//   resume:         return (r8 << 32) | rax           (what the replaced bytes leave: id and id & 0xFFFFFF)
//   skipTo:         seen = rcx; return -1
using EntryFn = int64_t (*)(void* colony);

int RunStubs() {
    auto* mem = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!mem) {
        printf("FAIL VirtualAlloc\n");
        return 1;
    }
    static void* seen = nullptr;
    uint8_t* resume = mem;
    uint8_t* p = resume;
    Put(p, {0x49, 0xC1, 0xE0, 0x20}); // shl r8,32
    Put(p, {0x4C, 0x09, 0xC0});       // or rax,r8
    Put(p, {0x5E, 0x5F, 0xC3});       // pop rsi; pop rdi; ret
    uint8_t* skipTo = mem + 32;
    p = skipTo;
    Put(p, {0x48, 0xB8}); // mov rax,&seen
    Put64(p, reinterpret_cast<uint64_t>(&seen));
    Put(p, {0x48, 0x89, 0x08});                         // mov [rax],rcx
    Put(p, {0x48, 0xC7, 0xC0, 0xFF, 0xFF, 0xFF, 0xFF}); // mov rax,-1
    Put(p, {0x5E, 0x5F, 0xC3});

    struct Layout {
        uint8_t reg;
        uint32_t data, size;
    };
    const Layout layouts[] = {{7, 0x88, 0x94}, {6, 0x88, 0x94}, {7, 0x120, 0x134}};
    int runs = 0;
    for (const Layout& layout : layouts) {
        volatile int64_t empties = 0;
        districtguard::Location loc;
        loc.resume = resume;
        loc.skipTo = skipTo;
        loc.colonyReg = layout.reg;
        loc.dataOffset = layout.data;
        loc.sizeOffset = layout.size;
        std::vector<uint8_t> code = districtguard::BuildStub(loc, &empties);
        uint8_t* stub = mem + 1024;
        memcpy(stub, code.data(), code.size());
        uint8_t* entry = mem + 512;
        p = entry;
        Put(p, {0x57, 0x56}); // push rdi; push rsi
        // The colony in its register; the other one points nowhere, so reading it faults.
        if (layout.reg == 7)
            Put(p, {0x48, 0x8B, 0xF9, 0xBE, 0x10, 0, 0, 0}); // mov rdi,rcx; mov esi,10h
        else
            Put(p, {0x48, 0x8B, 0xF1, 0xBF, 0x10, 0, 0, 0}); // mov rsi,rcx; mov edi,10h
        Put(p, {0x48, 0xB8}); // mov rax,stub
        Put64(p, reinterpret_cast<uint64_t>(stub));
        Put(p, {0xFF, 0xE0}); // jmp rax
        FlushInstructionCache(GetCurrentProcess(), mem, 4096);
        auto run = reinterpret_cast<EntryFn>(entry);

        uint32_t districts[4] = {0x05000007, 0x01000002, 0x02000003, 0};
        uint32_t stale[1] = {0x7F123456};
        struct Case {
            uint32_t* data;
            int32_t size;
            bool empty;
        };
        const Case cases[] = {{districts, 3, false}, {districts, 1, false}, {nullptr, 0, true},
                              {stale, 0, true},      {nullptr, -1, true},   {stale, 1, false}};
        int64_t expectEmpty = 0;
        for (const Case& c : cases) {
            alignas(16) uint8_t colony[0x200] = {};
            memcpy(colony + layout.data, &c.data, sizeof(c.data));
            memcpy(colony + layout.size, &c.size, sizeof(c.size));
            seen = nullptr;
            const int64_t got = run(colony);
            ++runs;
            if (c.empty) {
                ++expectEmpty;
                Check(got == -1 && seen == colony, "an empty colony goes to the epilogue with rcx = colony");
            } else {
                const uint32_t id = c.data[0];
                const int64_t want = static_cast<int64_t>((uint64_t(id) << 32) | (id & 0xFFFFFF));
                if (got != want || seen) {
                    printf("FAIL size %d: got 0x%" PRIX64 ", expected 0x%" PRIX64 "\n", c.size,
                           static_cast<uint64_t>(got), static_cast<uint64_t>(want));
                    ++failures;
                }
            }
        }
        Check(empties == expectEmpty, "the stub counts every empty colony");
        printf("stub (colony in %s, _pData +0x%X): %zu bytes\n", layout.reg == 7 ? "rdi" : "rsi", layout.data,
               code.size());
    }
    printf("%d runs\n", runs);
    VirtualFree(mem, 0, MEM_RELEASE);
    return 0;
}

int CheckImage(const char* path) {
    HMODULE mod = LoadLibraryExA(path, nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!mod) {
        printf("FAIL cannot map %s\n", path);
        return 1;
    }
    auto* base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(mod) & ~uintptr_t(3));
    locate::Image img = locate::Describe(base);
    std::string error;
    districtguard::Location loc;
    if (!districtguard::Locate(img, loc, error)) {
        printf("FAIL %s\n", error.c_str());
        ++failures;
    } else {
        printf("located remove_all_districts at 0x%llX (read at 0x%llX, colony in %s, _pData +0x%X, _nSize +0x%X)\n",
               static_cast<unsigned long long>(loc.function - base), static_cast<unsigned long long>(loc.at - base),
               loc.colonyReg == 7 ? "rdi" : "rsi", loc.dataOffset, loc.sizeOffset);
        uint8_t original[districtguard::kStolen];
        districtguard::Original(loc.colonyReg, loc.dataOffset, original);
        Check(memcmp(loc.at, original, sizeof(original)) == 0, "the replaced bytes are the element-0 read");
        Check(memcmp(loc.resume, "\x3B\x42\x20", 3) == 0, "the id lookup follows the replaced bytes");
        const uint8_t movRcx[] = {0x48, 0x8B, static_cast<uint8_t>(0xC8 | loc.colonyReg), 0xC7, 0x80};
        Check(memcmp(loc.skipTo - 13, movRcx, sizeof(movRcx)) == 0, "the write to the district comes before skipTo");
        const uint8_t restore[] = {0x48, 0x8B, static_cast<uint8_t>(loc.colonyReg == 7 ? 0x7C : 0x74), 0x24,
                                   static_cast<uint8_t>(loc.colonyReg == 7 ? 0x20 : 0x40), 0x48, 0x83, 0xC4, 0x28, 0xE9};
        Check(memcmp(loc.skipTo, restore, sizeof(restore)) == 0, "skipTo restores the colony register and tail-calls");
        Check(loc.sizeOffset == loc.dataOffset + 0xC, "_nSize follows _pData in the array");
    }
    FreeLibrary(mod);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (RunStubs())
        return 1;
    if (argc > 1 && CheckImage(argv[1]))
        return 1;
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}
