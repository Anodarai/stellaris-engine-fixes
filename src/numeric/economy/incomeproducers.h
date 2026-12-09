#pragma once
#include <array>
#include <set>
#include "incomeatomic.h"
#include "atomicproducers_patterns.h"
namespace incomeproducers {
constexpr size_t kCount = (std::max)(std::size(atomicpatterns::sites), std::size(atomicpatterns::sites460));
struct Operand {
    incomeaccumulator::Pass* pass = nullptr;
    int operation = 0;
};
struct Locations {
    std::array<numericpatch::Block, kCount> blocks;
    std::array<Operand, kCount> operands;
    size_t count = 0;
};
using locate::FunctionStart;
inline uint64_t AddFlags(uint64_t prior, uint64_t a, uint64_t b) {
    uint64_t result = a + b;
    unsigned byte = unsigned(result & 255);
    byte ^= byte >> 4;
    byte ^= byte >> 2;
    byte ^= byte >> 1;
    return (prior & ~uint64_t(0x8d5)) | (result < a ? 1 : 0) | ((byte & 1) ? 0 : 4) | ((a ^ b ^ result) & 16) |
           (result == 0 ? 64 : 0) | ((result >> 56) & 128) | (((~(a ^ b) & (a ^ result)) >> 52) & 0x800);
}
inline bool Add(numericpatch::Context& c, const void* opaque) {
    auto& data = *static_cast<const Operand*>(opaque);
    int64_t* address = nullptr;
    uint64_t* source = nullptr;
    switch (data.operation) {
    case 0:
        address = reinterpret_cast<int64_t*>(c.r8);
        source = &c.rcx;
        break;
    case 1:
        address = reinterpret_cast<int64_t*>(c.rdx);
        source = &c.rax;
        break;
    case 2:
        address = reinterpret_cast<int64_t*>(c.rax + c.rcx * 8);
        source = &c.r8;
        break;
    case 3:
        address = reinterpret_cast<int64_t*>(c.rax + c.rcx * 8);
        source = &c.rbx;
        break;
    case 4:
        address = reinterpret_cast<int64_t*>(c.rax + c.rcx * 8);
        source = &c.rdi;
        break;
    default:
        return false;
    }
    uint64_t delta = *source;
    int64_t old = 0;
    if (!data.pass->Add(address, int64_t(delta), old))
        return false;
    c.flags = AddFlags(c.flags, uint64_t(old), delta);
    *source = uint64_t(old);
    return true;
}
// The add sites' fast path: machine code at the start of each site's stub, ahead of the generic
// one. It does the site's `lock xadd` as a compare-exchange loop whenever the word it reads is not
// saturated (INT64_MAX or INT64_MIN) and the sum fits in int64, which is exactly what the native
// instruction does then: the same memory, the old value in the source register and the flags of
// old + delta (from the same ADD). Anything else (a saturated word, which may hold a wide value,
// or a sum beyond int64) restores the four registers it used and goes to the generic stub, whose
// handler keeps the exact value inside a pass and otherwise runs the native instruction. Status
// flags it changed before that jump don't matter: the native instruction sets all six and the
// handler replaces exactly those. Being native-equivalent, the fast path needs no pass or table
// check, and a site whose block faulted (`failed`) keeps it.
// `operation` is the site's form (see Add); `genericRel` receives the offset of the rel32 that
// Prepare points at the generic stub.
inline std::vector<uint8_t> FastAdd(int operation, const uint8_t* resume, size_t& genericRel) {
    std::vector<uint8_t> c;
    auto put = [&c](std::initializer_list<uint8_t> x) { c.insert(c.end(), x.begin(), x.end()); };
    put({0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53}); // push rax; push r9; push r10; push r11
    switch (operation) { // r10 = address, r11 = delta
    case 0:
        put({0x4d, 0x8d, 0x10, 0x49, 0x89, 0xcb}); // lea r10,[r8]; mov r11,rcx
        break;
    case 1:
        put({0x4c, 0x8d, 0x12, 0x49, 0x89, 0xc3}); // lea r10,[rdx]; mov r11,rax
        break;
    case 2:
        put({0x4c, 0x8d, 0x14, 0xc8, 0x4d, 0x89, 0xc3}); // lea r10,[rax+rcx*8]; mov r11,r8
        break;
    case 3:
        put({0x4c, 0x8d, 0x14, 0xc8, 0x49, 0x89, 0xdb}); // lea r10,[rax+rcx*8]; mov r11,rbx
        break;
    case 4:
        put({0x4c, 0x8d, 0x14, 0xc8, 0x49, 0x89, 0xfb}); // lea r10,[rax+rcx*8]; mov r11,rdi
        break;
    default:
        return {};
    }
    put({0x49, 0x8b, 0x02}); // mov rax,[r10]
    const size_t retry = c.size();
    size_t slow[3];
    put({0x49, 0x89, 0xc1, 0x49, 0xff, 0xc1, 0x0f, 0x80, 0, 0, 0, 0}); // mov r9,rax; inc r9; jo slow
    slow[0] = c.size() - 4;
    put({0x49, 0x89, 0xc1, 0x49, 0xff, 0xc9, 0x0f, 0x80, 0, 0, 0, 0}); // mov r9,rax; dec r9; jo slow
    slow[1] = c.size() - 4;
    put({0x49, 0x89, 0xc1, 0x4d, 0x01, 0xd9, 0x0f, 0x80, 0, 0, 0, 0}); // mov r9,rax; add r9,r11; jo slow
    slow[2] = c.size() - 4;
    put({0xf0, 0x4d, 0x0f, 0xb1, 0x0a});                             // lock cmpxchg [r10],r9
    put({0x75, static_cast<uint8_t>(int8_t(intptr_t(retry) - intptr_t(c.size() + 2)))}); // jnz retry
    put({0x49, 0x89, 0xc1, 0x4d, 0x01, 0xd9}); // mov r9,rax; add r9,r11: the flags xadd sets
    switch (operation) {                       // the old value into the source register
    case 0:
        put({0x48, 0x89, 0xc1}); // mov rcx,rax
        break;
    case 2:
        put({0x49, 0x89, 0xc0}); // mov r8,rax
        break;
    case 3:
        put({0x48, 0x89, 0xc3}); // mov rbx,rax
        break;
    case 4:
        put({0x48, 0x89, 0xc7}); // mov rdi,rax
        break;
    }
    put({0x41, 0x5b, 0x41, 0x5a, 0x41, 0x59}); // pop r11; pop r10; pop r9
    if (operation == 1)
        put({0x48, 0x8d, 0x64, 0x24, 0x08}); // lea rsp,[rsp+8]: rax is the source, keep the old value
    else
        put({0x58}); // pop rax
    put({0xff, 0x25, 0, 0, 0, 0});
    auto target = reinterpret_cast<uint64_t>(resume);
    auto bytes = reinterpret_cast<const uint8_t*>(&target);
    c.insert(c.end(), bytes, bytes + 8);
    for (size_t at : slow) {
        int32_t rel = int32_t(c.size() - (at + 4));
        memcpy(c.data() + at, &rel, 4);
    }
    put({0x41, 0x5b, 0x41, 0x5a, 0x41, 0x59, 0x58, 0xe9, 0, 0, 0, 0}); // pop r11, r10, r9, rax; jmp generic
    genericRel = c.size() - 4;
    return c;
}
inline bool Locate(const locate::Image& image, Locations& l, incomeaccumulator::Pass& pass,
                   const incomeatomic::Locations& tables, std::string& error) {
    const bool borealis = tables.borealis;
    auto rootSpecs = borealis ? atomicpatterns::roots460 : atomicpatterns::roots;
    auto siteSpecs = borealis ? atomicpatterns::sites460 : atomicpatterns::sites;
    size_t rootCount = borealis ? std::size(atomicpatterns::roots460) : std::size(atomicpatterns::roots);
    size_t count = borealis ? std::size(atomicpatterns::sites460) : std::size(atomicpatterns::sites);
    std::vector<uint8_t*> roots;
    roots.reserve(rootCount);
    for (size_t i = 0; i < rootCount; ++i) {
        const auto& root = rootSpecs[i];
        auto hits = root.parent < 0
                        ? locate::FindInCode(image, root.pattern, 4096)
                        : locate::FindAll(roots[size_t(root.parent)], roots[size_t(root.parent)] + root.extent,
                                          locate::Parse(root.pattern), 4096);
        if (root.callee >= 0) {
            auto expected = roots[size_t(root.callee)];
            hits.erase(
                std::remove_if(hits.begin(), hits.end(),
                               [&](uint8_t* hit) { return incomeatomic::Relative(hit, root.operand) != expected; }),
                hits.end());
        }
        if (hits.size() != 1) {
            error = "economic producer anchor " + std::to_string(i) + " was not unique (" +
                    std::to_string(hits.size()) + " matches)";
            return false;
        }
        auto target = root.pdata ? FunctionStart(image, hits[0]) : incomeatomic::Relative(hits[0], root.operand);
        if (root.slot >= 0) {
            uintptr_t absolute = *reinterpret_cast<uintptr_t*>(target + root.slot);
            target = image.base + (absolute - image.pointerBase);
        }
        if (!target || !FunctionStart(image, target)) {
            error = "economic producer anchor did not resolve code";
            return false;
        }
        roots.push_back(target);
    }
    std::set<uint8_t*> distinct;
    for (size_t i = 0; i < count; ++i) {
        const auto& site = siteSpecs[i];
        const auto find = [&](const char* pattern) {
            return site.root < 0 ? locate::FindInCode(image, pattern, 2)
                                 : locate::FindAll(roots[size_t(site.root)], roots[size_t(site.root)] + site.extent,
                                                   locate::Parse(pattern), 2);
        };
        // 4.6.1 changed some operands next to its country reset; 4.6.2 keeps the reset but compiles
        // them as 4.6.0 did again, so a reset build falls back to the original form.
        bool changedOperand = tables.countryReset && site.resetPattern;
        auto hits = find(changedOperand ? site.resetPattern : site.pattern);
        if (changedOperand && hits.empty()) {
            changedOperand = false;
            hits = find(site.pattern);
        }
        const int operation = changedOperand ? site.resetOperation : site.operation;
        if (hits.size() != 1) {
            error = "economic atomic site was not unique";
            return false;
        }
        auto at = hits[0] + site.offset;
        if (!distinct.insert(at).second) {
            error = "duplicate economic atomic site";
            return false;
        }
        const char* instructions[] = {"F0 49 0F C1 08", "F0 48 0F C1 02", "F0 4C 0F C1 04 C8", "F0 48 0F C1 1C C8",
                                      "F0 48 0F C1 3C C8"};
        if (!locate::MatchAt(at, locate::Parse(instructions[operation]))) {
            error = "economic atomic operand mismatch";
            return false;
        }
        l.operands[i] = {&pass, operation};
        auto& b = l.blocks[i];
        b.at = at;
        b.stolen = b.span = site.bytes;
        b.handler = &Add;
        b.data = &l.operands[i];
        b.prefix = FastAdd(operation, at + site.bytes, b.prefixGenericRel);
        if (b.prefix.empty()) {
            error = "economic atomic fast path";
            return false;
        }
    }
    l.count = count;
    return true;
}
} // namespace incomeproducers
