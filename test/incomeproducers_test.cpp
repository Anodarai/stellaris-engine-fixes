#include <cstdio>
#include <atomic>
#include <random>
#include <thread>
#include <vector>
#include "../src/numeric/economy/incomeproducers.h"
namespace {
int failures = 0;
void Check(bool b, const char* label) {
    if (!b && ++failures < 20)
        printf("FAIL %s\n", label);
}
using C = numericpatch::Context;
constexpr uint64_t C::* registers[] = {&C::rax, &C::rcx, &C::rdx, &C::rbx, nullptr, &C::rbp, &C::rsi, &C::rdi,
                                       &C::r8,  &C::r9,  &C::r10, &C::r11, &C::r12, &C::r13, &C::r14, &C::r15};
// fn(C*): saves the callee-saved registers and the context pointer, loads every register from the context.
numericpatch::Code Prologue() {
    numericpatch::Code code;
    code.Put({0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x51});
    C sample{};
    for (uint8_t reg = 0; reg < 16; ++reg)
        if (reg != 1 && reg != 4) {
            uint8_t off =
                uint8_t(reinterpret_cast<uint8_t*>(&(sample.*registers[reg])) - reinterpret_cast<uint8_t*>(&sample));
            code.Put({uint8_t(0x48 | (reg >= 8 ? 4 : 0)), 0x8b, uint8_t(0x41 | ((reg & 7) << 3)), off});
        }
    code.Put({0x48, 0x8b, 0x49, uint8_t(offsetof(C, rcx))});
    return code;
}
// Writes the five source registers back into the context and returns the flags.
void Epilogue(numericpatch::Code& code) {
    code.Put({0x9c, 0x4c, 0x8b, 0x5c, 0x24, 0x08}); // pushfq; mov r11,[rsp+8]
    code.Put({0x49, 0x89, 0x43, uint8_t(offsetof(C, rax)), 0x49, 0x89, 0x4b, uint8_t(offsetof(C, rcx)), 0x49, 0x89,
              0x5b, uint8_t(offsetof(C, rbx)), 0x49, 0x89, 0x7b, uint8_t(offsetof(C, rdi)), 0x4d, 0x89, 0x43,
              uint8_t(offsetof(C, r8))});
    code.Put({0x58, 0x59, 0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5f, 0x5e, 0x5d, 0x5b, 0xc3});
}
C Inputs(int op, int64_t* at, int64_t delta) {
    C c{};
    if (op == 0) {
        c.r8 = uint64_t(at);
        c.rcx = uint64_t(delta);
    } else if (op == 1) {
        c.rdx = uint64_t(at);
        c.rax = uint64_t(delta);
    } else {
        c.rax = uint64_t(at);
        c.rcx = 0;
        if (op == 2)
            c.r8 = uint64_t(delta);
        if (op == 3)
            c.rbx = uint64_t(delta);
        if (op == 4)
            c.rdi = uint64_t(delta);
    }
    return c;
}
uint64_t Source(int op, const C& c) {
    constexpr uint64_t C::* source[] = {&C::rcx, &C::rax, &C::r8, &C::rbx, &C::rdi};
    return c.*source[op];
}
using Fn = uint64_t(__fastcall*)(C*);
std::atomic<uint64_t> handlerCalls{0};
bool CountedAdd(C& c, const void* data) {
    handlerCalls.fetch_add(1, std::memory_order_relaxed);
    return incomeproducers::Add(c, data);
}
// A body with the site's instruction, its copy patched to jump to a stub (with or without the fast path).
struct Rig {
    uint8_t* memory = nullptr;
    Fn native = nullptr, generic = nullptr, fast = nullptr;
    numericpatch::Block genericBlock, fastBlock;
    bool Build(const numericpatch::Block& live, int op) {
        memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, 32768, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
        if (!memory)
            return false;
        auto body = Prologue();
        size_t start = body.b.size();
        body.b.insert(body.b.end(), live.at, live.at + live.span);
        Epilogue(body);
        bool ok = true;
        for (size_t page : {0, 1, 2}) {
            memcpy(memory + page * 8192, body.b.data(), body.b.size());
            if (page == 0)
                continue;
            auto& block = page == 1 ? genericBlock : fastBlock;
            block.at = memory + page * 8192 + start;
            block.stolen = block.span = live.stolen;
            block.handler = &CountedAdd;
            block.data = live.data;
            if (page == 2) {
                block.prefix = incomeproducers::FastAdd(op, block.at + block.span, block.prefixGenericRel);
                ok = ok && !block.prefix.empty();
            }
            std::vector<uint8_t> jump;
            ok = numericpatch::Prepare(block, memory + page * 8192 + 4096, 1024, jump) && ok;
            memcpy(block.at, jump.data(), jump.size());
        }
        native = reinterpret_cast<Fn>(memory);
        generic = reinterpret_cast<Fn>(memory + 8192);
        fast = reinterpret_cast<Fn>(memory + 16384);
        return ok;
    }
    ~Rig() {
        if (memory)
            VirtualFree(memory, 0, MEM_RELEASE);
    }
};
int64_t Pick(std::mt19937_64& rng) {
    switch (rng() % 6) {
    case 0:
        return INT64_MAX - int64_t(rng() % 1000);
    case 1:
        return INT64_MIN + int64_t(rng() % 1000);
    case 2:
        return int64_t(rng());
    default:
        return int64_t(rng() % 1000000000000ULL) - 500000000000LL;
    }
}
}
int main(int argc, char** argv) {
    if (argc != 2)
        return 2;
    auto module = LoadLibraryExA(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module)
        return 2;
    auto image = locate::Describe(reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(module) & ~uintptr_t(3)));
    incomeaccumulator::Pass pass;
    incomeproducers::Locations l;
    incomeatomic::Locations tables;
    std::string error;
    if (!incomeatomic::Locate(image, tables, error) ||
        !incomeproducers::Locate(image, l, pass, tables, error)) {
        puts(error.c_str());
        return 1;
    }
    for (size_t i = 0; i < l.count; ++i)
        Check(!l.blocks[i].prefix.empty() && l.blocks[i].prefixGenericRel + 4 == l.blocks[i].prefix.size(),
              "every add site has a fast path ending in the generic jump");
    bool done[5]{};
    std::mt19937_64 rng(1911);
    size_t fixtures = 0, threaded = 0;
    for (size_t i = 0; i < l.count; ++i) {
        int op = l.operands[i].operation;
        if (done[op])
            continue;
        done[op] = true;
        Rig rig;
        Check(rig.Build(l.blocks[i], op), "prepare atomic producer stubs");
        for (int n = 0; n < 40000; ++n, ++fixtures) {
            const bool limits = n % 2;
            int64_t old = limits ? Pick(rng) : int64_t(rng() % 1000000000000ULL) - 500000000000LL;
            int64_t delta = limits ? Pick(rng) : int64_t(rng() % 1000000000000ULL) - 500000000000LL;
            numeric::Sum exact;
            exact.Add(old);
            exact.Add(delta);
            int64_t a = old;
            auto ca = Inputs(op, &a, delta);
            const uint64_t flags = rig.native(&ca) & 0x8d5;
            for (Fn fn : {rig.generic, rig.fast}) {
                const uint64_t before = handlerCalls.load();
                // Outside a pass (or for an unregistered address) every stub is the native instruction.
                int64_t b = old;
                auto cb = Inputs(op, &b, delta);
                uint64_t actual = fn(&cb) & 0x8d5;
                Check(b == a && actual == flags && Source(op, cb) == Source(op, ca), "unregistered native parity");
                // Inside a pass: exact beyond int64 (clamped in memory), otherwise native.
                b = old;
                cb = Inputs(op, &b, delta);
                pass.Begin({{&b, 1}});
                actual = fn(&cb) & 0x8d5;
                numeric::Sum value;
                Check(pass.Read(&b, value) && value.low == exact.low && value.high == exact.high,
                      "registered value is exact");
                Check(pass.End() == exact.Fits(), "residual representable exactly when the sum fits");
                Check(actual == flags && Source(op, cb) == Source(op, ca), "registered flags and old value");
                Check(b == (exact.Fits() ? a : exact.Clamp()), "registered memory is the clamp");
                // An ordinary addition never leaves the fast path; the generic stub always calls the handler.
                const uint64_t calls = handlerCalls.load() - before;
                if (fn == rig.generic)
                    Check(calls == 2, "generic stub calls the handler");
                else if (exact.Fits() && old != INT64_MAX && old != INT64_MIN)
                    Check(calls == 0, "fast path handles an ordinary addition");
                else
                    Check(calls == 2, "fast path hands a saturated word or an overflow to the handler");
            }
        }
        for (Fn fn : {rig.generic, rig.fast}) {
            int64_t value = 0;
            pass.Begin({{&value, 1}});
            for (int64_t delta : {INT64_MAX, INT64_MAX, -INT64_MAX, -INT64_MAX, int64_t(39)}) {
                auto c = Inputs(op, &value, delta);
                fn(&c);
            }
            Check(value == 39 && pass.End(), "atomic producers preserve cancellation across overflow");
        }
        // Eight threads on one entry: small adds, each between a large add and its reversal, so the
        // value keeps crossing the int64 limits while most additions take the fast path.
        for (Fn fn : {rig.generic, rig.fast}) {
            int64_t shared = INT64_MAX - 5000000;
            numeric::Sum expected;
            expected.Add(shared);
            constexpr int kThreads = 8, kRounds = 20000;
            constexpr int64_t big = INT64_MAX / 4 * 3;
            std::vector<numeric::Sum> sums(kThreads);
            pass.Begin({{&shared, 1}});
            std::vector<std::thread> workers;
            for (int t = 0; t < kThreads; ++t)
                workers.emplace_back([&, t] {
                    std::mt19937_64 local(77 + t + op * 100);
                    for (int round = 0; round < kRounds; ++round) {
                        const int64_t sign = (round + t) % 2 ? 1 : -1;
                        for (int k = 0; k < 6; ++k) {
                            int64_t delta = k == 0 ? sign * big
                                            : k == 5 ? -sign * big
                                                     : int64_t(local() % 2000001) - 1000000;
                            sums[t].Add(delta);
                            auto c = Inputs(op, &shared, delta);
                            fn(&c);
                        }
                    }
                });
            for (auto& w : workers)
                w.join();
            for (auto& s : sums)
                expected.Merge(s);
            numeric::Sum value;
            Check(pass.Read(&shared, value) && value.low == expected.low && value.high == expected.high,
                  "threaded value is exact");
            Check(shared == expected.Clamp(), "threaded memory is the clamp");
            Check(pass.End() == expected.Fits(), "threaded residual");
            threaded += size_t(kThreads) * kRounds * 6;
        }
    }
    printf("income producers: %zu unique sites with fast paths, %zu native/generic/fast fixtures near and away from "
           "the int64 limits, %zu threaded additions across them; %d failures\n",
           l.count, fixtures, threaded, failures);
    FreeLibrary(module);
    return failures ? 1 : 0;
}
