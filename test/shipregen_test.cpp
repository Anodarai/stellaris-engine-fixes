// Tests for shipregen.h ([numeric_fixes] ship_regen_overflow): runs each site's own bytes and its stub
// on the same registers and compares them with each other and with the exact clamped sum.
// Without arguments it uses the three shapes from Steam 4.6.1; given stellaris.exe files it locates
// and runs every site in each.
// Usage: shipregen_test.exe [<stellaris.exe>...]
#include <windows.h>

#include <cinttypes>
#include <cstdio>
#include <cstring>

#include "../src/numeric/fleets/shipregen.h"

namespace {

int failures = 0;
uint8_t* mem = nullptr;  // executable scratch
int64_t* regsSlot = nullptr; // where the thunks keep the Regs pointer

struct Regs {
    int64_t r[16];
};

using EntryFn = void (*)(Regs*, const void*);

void Emit(std::vector<uint8_t>& c, std::initializer_list<uint8_t> b) { c.insert(c.end(), b); }
void Emit64(std::vector<uint8_t>& c, uint64_t v) {
    for (int i = 0; i < 8; ++i)
        c.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
void Push(std::vector<uint8_t>& c, int r) {
    if (r >= 8)
        c.push_back(0x41);
    c.push_back(static_cast<uint8_t>(0x50 + (r & 7)));
}
void Pop(std::vector<uint8_t>& c, int r) {
    if (r >= 8)
        c.push_back(0x41);
    c.push_back(static_cast<uint8_t>(0x58 + (r & 7)));
}
const int kSaved[] = {3, 5, 6, 7, 12, 13, 14, 15};

// Entry(regs, target): saves the callee-saved registers, loads all but rsp from regs, jumps to target.
std::vector<uint8_t> EntryThunk() {
    std::vector<uint8_t> c;
    for (int r : kSaved)
        Push(c, r);
    Emit(c, {0x48, 0xB8});
    Emit64(c, reinterpret_cast<uint64_t>(regsSlot));
    Emit(c, {0x48, 0x89, 0x08}); // mov [rax],rcx
    Emit(c, {0x52});             // push rdx (target, for the ret)
    for (int r = 0; r < 16; ++r) {
        if (r == 1 || r == 4)
            continue;
        Emit(c, {static_cast<uint8_t>(0x48 | ((r >> 3) << 2)), 0x8B, static_cast<uint8_t>(0x41 | ((r & 7) << 3)),
                 static_cast<uint8_t>(8 * r)}); // mov r,[rcx+8r]
    }
    Emit(c, {0x48, 0x8B, 0x49, 8}); // mov rcx,[rcx+8]
    Emit(c, {0xC3});
    return c;
}

// Placed where the site ends: stores all but rsp into regs, restores and returns from Entry.
std::vector<uint8_t> ExitThunk() {
    std::vector<uint8_t> c;
    Emit(c, {0x50}); // push rax
    Emit(c, {0x48, 0xB8});
    Emit64(c, reinterpret_cast<uint64_t>(regsSlot));
    Emit(c, {0x48, 0x8B, 0x00}); // mov rax,[rax]
    for (int r = 1; r < 16; ++r) {
        if (r == 4)
            continue;
        Emit(c, {static_cast<uint8_t>(0x48 | ((r >> 3) << 2)), 0x89, static_cast<uint8_t>(0x40 | ((r & 7) << 3)),
                 static_cast<uint8_t>(8 * r)}); // mov [rax+8r],r
    }
    Emit(c, {0x59});                   // pop rcx (rax)
    Emit(c, {0x48, 0x89, 0x48, 0x00}); // mov [rax],rcx
    for (int i = 7; i >= 0; --i)
        Pop(c, kSaved[i]);
    Emit(c, {0xC3});
    return c;
}

const int64_t kOne = 100000;

struct Layout {
    EntryFn entry;
    uint8_t* copy; // the site's bytes through the Lkeep lea, then the exit thunk
    uint8_t* stub;
};

Layout Lay(const shipregen::Site& site, volatile int64_t* overflows) {
    memset(mem, 0xCC, 65536);
    size_t at = 64;
    auto entry = EntryThunk();
    memcpy(mem + at, entry.data(), entry.size());
    Layout l{reinterpret_cast<EntryFn>(mem + at), nullptr, nullptr};
    at = 1024;
    l.copy = mem + at;
    const size_t siteLen = site.keep + 4;
    memcpy(l.copy, site.bytes, siteLen);
    auto exit = ExitThunk();
    memcpy(l.copy + siteLen, exit.data(), exit.size());
    l.stub = mem + 4096;
    auto stub = shipregen::BuildStub(site, l.copy + site.sub, l.copy + site.keep, overflows);
    memcpy(l.stub, stub.data(), stub.size());
    FlushInstructionCache(GetCurrentProcess(), mem, 65536);
    return l;
}

const char* kNames[16] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                          "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};

void RunSite(const shipregen::Site& site, const char* label) {
    volatile int64_t overflows = 0;
    Layout l = Lay(site, &overflows);
    const int c = site.c, a = site.addend, m = site.m, d = site.d;
    const int one = site.one;
    if (c == a || c == m || (one >= 0 && (c == one || a == one || m == one || d == one))) {
        printf("FAIL %s: registers collide\n", label);
        ++failures;
        return;
    }
    const int64_t curs[] = {0, 1, kOne, 5 * kOne, 10000000000LL, 4600000000000000000LL, INT64_MAX - 1, INT64_MAX, -5};
    const int64_t deltas[] = {0, 1, kOne, -kOne, 1000000000000000000LL, 4700000000000000000LL, INT64_MAX, -INT64_MAX,
                              INT64_MIN, -10000000000LL};
    const int64_t maxes[] = {kOne, 1000000000000LL, 5000000000000000000LL, INT64_MAX};
    int runs = 0, wrapped = 0;
    for (int64_t cur : curs) {
        for (int64_t max : maxes) {
            for (int64_t delta0 : deltas) {
                const int64_t delta = a == m ? max : delta0; // the full repair adds max itself
                if (a == m && delta0 != deltas[0])
                    continue;
                Regs in;
                for (int r = 0; r < 16; ++r)
                    in.r[r] = 0x1111111111111111LL * (r + 1);
                if (one >= 0)
                    in.r[one] = kOne;
                in.r[c] = cur;
                in.r[a] = delta;
                in.r[m] = max;
                if (d != a && d != c && d != m)
                    in.r[d] = max; // the full repair's delta register holds max on the way in
                Regs orig = in, mine = in;
                l.entry(&orig, l.copy);
                const int64_t before = overflows;
                l.entry(&mine, l.stub);
                ++runs;
                const bool overflow = (delta > 0 && cur > INT64_MAX - delta) || (delta < 0 && cur < INT64_MIN - delta);
                const int64_t want = shipregen::Expected(cur, delta, max, kOne);
                if (overflow) {
                    ++wrapped;
                    if (overflows != before + 1) {
                        printf("FAIL %s: overflow not counted\n", label);
                        ++failures;
                    }
                } else {
                    if (overflows != before) {
                        printf("FAIL %s: counted without overflow\n", label);
                        ++failures;
                    }
                    for (int r = 0; r < 16; ++r) {
                        if (r != 4 && orig.r[r] != mine.r[r]) {
                            printf("FAIL %s: %s differs from the game's (cur %" PRId64 " delta %" PRId64 " max %" PRId64
                                   ")\n",
                                   label, kNames[r], cur, delta, max);
                            ++failures;
                            break;
                        }
                    }
                }
                if (mine.r[site.s2] != want ||
                    mine.r[d] != static_cast<int64_t>(static_cast<uint64_t>(want) - static_cast<uint64_t>(cur))) {
                    printf("FAIL %s: cur %" PRId64 " + %" PRId64 " (max %" PRId64 ") gave %" PRId64 ", expected %" PRId64
                           "\n",
                           label, cur, delta, max, mine.r[site.s2], want);
                    ++failures;
                }
            }
        }
    }
    printf("%s: %d runs, %d past int64, field +0x%X\n", label, runs, wrapped, site.field);
}

// The three shapes as Steam 4.6.1 has them (CShip::DailyUpdateRepair 140db3efe, 140db4197; FUN_140e2fb70 140e2ff74).
const uint8_t kSamples[][shipregen::kMaxSite] = {
    {0x4c, 0x8d, 0x04, 0x07, 0x41, 0xbf, 0xa0, 0x86, 0x01, 0x00, 0x4d, 0x85, 0xc0, 0x7f, 0x05, 0x41,
     0x8b, 0xff, 0xeb, 0x08, 0x4c, 0x3b, 0xc1, 0x7e, 0x06, 0x48, 0x8b, 0xf9, 0x48, 0x2b, 0xf8, 0x4c,
     0x8d, 0x04, 0x07, 0x4d, 0x89, 0x86, 0x00, 0x0b, 0x00, 0x00},
    {0x48, 0x8d, 0x04, 0x1f, 0x48, 0x85, 0xc0, 0x7f, 0x05, 0x49, 0x8b, 0xdf, 0xeb, 0x08, 0x48, 0x3b,
     0xc1, 0x7e, 0x06, 0x48, 0x8b, 0xd9, 0x48, 0x2b, 0xdf, 0x48, 0x8d, 0x14, 0x1f, 0x49, 0x89, 0x96,
     0x10, 0x0b, 0x00, 0x00},
    {0x4c, 0x8d, 0x04, 0x0a, 0x4d, 0x85, 0xc0, 0x7f, 0x07, 0xb8, 0xa0, 0x86, 0x01, 0x00, 0xeb, 0x05,
     0x4c, 0x3b, 0xc1, 0x7e, 0x03, 0x48, 0x2b, 0xc2, 0x4c, 0x8d, 0x04, 0x02, 0x4c, 0x89, 0x83, 0x00,
     0x0b, 0x00, 0x00},
};

void RunSamples() {
    for (size_t i = 0; i < sizeof(kSamples) / sizeof(kSamples[0]); ++i) {
        shipregen::Site site;
        std::string why;
        if (!shipregen::Decode(nullptr, kSamples[i], site, why)) {
            printf("FAIL sample %zu: %s\n", i, why.c_str());
            ++failures;
            continue;
        }
        char label[32];
        snprintf(label, sizeof(label), "sample %zu", i);
        RunSite(site, label);
    }
}

void RunImage(const char* path) {
    HMODULE mod = LoadLibraryExA(path, nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!mod) {
        printf("FAIL cannot map %s\n", path);
        ++failures;
        return;
    }
    auto* base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(mod) & ~uintptr_t(3));
    locate::Image img = locate::Describe(base);
    std::vector<shipregen::Site> sites;
    std::string error;
    if (!shipregen::Locate(img, sites, error)) {
        printf("FAIL %s: %s\n", path, error.c_str());
        ++failures;
    } else {
        printf("%s: %zu sites\n", path, sites.size());
        for (const auto& site : sites) {
            char label[64];
            snprintf(label, sizeof(label), "  +%llX", static_cast<unsigned long long>(site.at - base));
            RunSite(site, label);
        }
    }
    FreeLibrary(mod);
}

} // namespace

int main(int argc, char** argv) {
    mem = static_cast<uint8_t*>(VirtualAlloc(nullptr, 65536 + 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!mem) {
        printf("FAIL VirtualAlloc\n");
        return 1;
    }
    regsSlot = reinterpret_cast<int64_t*>(mem + 65536);
    RunSamples();
    for (int i = 1; i < argc; ++i)
        RunImage(argv[i]);
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}
