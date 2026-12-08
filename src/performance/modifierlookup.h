// [speed] fast_modifier_lookup: the modifier definition table's lookups by token (re/load_time.md).
//
// CPdxModifier<...>::_Definitions is an array of 0xb0-byte definitions; each has its token at +0x90
// and its modifier type at +0x94 (4.6.1 Steam). Two functions search it front to back for a token:
//   CModifier::TryAddDynamicModifier (4.6.1 Steam 140403370), for every dynamic modifier the
//     databases generate while the game loads (jobs, economic categories, ship sizes...), and
//   CModifier::GetTypeFromToken (140402f30), from script values and triggers that name a modifier.
// Each new modifier is a miss, which reads the whole table, so the load is quadratic in the number
// of modifiers: 0.57 s of the main thread in a vanilla 4.6.1 start, 2.2 s with Gigastructures and
// Guilli's Planet Modifiers.
//
// TokenIndex keeps the first index of each token. Definitions are only appended (AddDefinition), so
// it indexes the new ones on each call; a hit whose entry no longer holds the token, or a table that
// got shorter, makes it start over. Nothing here touches the game, so test/modifierlookup_test.cpp
// runs it.
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "../core/locate.h"

namespace modlookup {

// TryAddDynamicModifier, after AddDynamicToken returns the token in eax:
//   +0  mov ebx,eax                     +2  movsxd rax,[count]       +9  test eax,eax / +11 jle +51
//   +13 xor r9d,r9d                     +16 mov r8,[data]
//   +23 cmp [r8+token],ebx              +30 je found
//   +36 inc r9 / +39 add r8,stride / +46 cmp r9,rax / +49 jl +23
//   +51 mov [rsi],eax                   (not found: the new type is the count)
// The jump goes at +13 and covers +13..+26: the loop's back edge (+49 to +23) is only reached from
// inside the loop, which no longer runs. The found code reads only r8.
constexpr char kDefinitionLoop[] =
    "8B D8 48 63 05 ?? ?? ?? ?? 85 C0 7E ?? 45 33 C9 4C 8B 05 ?? ?? ?? ?? 41 39 98 ?? ?? ?? ?? "
    "0F 84 ?? ?? ?? ?? 49 FF C1 49 81 C0 ?? ?? ?? ?? 4C 3B C8 7C ?? 89 06";
constexpr size_t kLoopPatch = 13;
constexpr size_t kLoopStolen = 14;
constexpr size_t kLoopNotFound = 51;

// GetTypeFromToken, whole: data, count, end = data + count * stride, the same loop, then
// 0x7fffffff or the definition's type.
constexpr char kGetTypeFromToken[] =
    "48 8B 05 ?? ?? ?? ?? 48 63 15 ?? ?? ?? ?? 4C 69 C2 ?? ?? ?? ?? 4C 03 C0 49 3B C0 74 ?? 0F 1F 00 "
    "39 88 ?? ?? ?? ?? 74 ?? 48 05 ?? ?? ?? ?? 49 3B C0 75 ?? B8 FF FF FF 7F C3 8B 80 ?? ?? ?? ?? C3";
constexpr size_t kGetTypeStolen = 14; // two RIP-relative loads: replaced, never run elsewhere
constexpr int32_t kNoType = 0x7fffffff;

struct Locations {
    uint8_t* loop = nullptr;     // TryAddDynamicModifier's loop, at the jump (+13)
    uint8_t* found = nullptr;    // its found code (r8 = the definition)
    uint8_t* notFound = nullptr; // its code after the loop (rax = the count)
    uint8_t* getType = nullptr;  // GetTypeFromToken
    uint8_t* data = nullptr;     // the global: definitions
    uint8_t* count = nullptr;    // the global: int32 count
    size_t stride = 0, token = 0, type = 0;
};

inline bool Locate(const locate::Image& img, Locations& out, std::string& error) {
    uint8_t* p = locate::FindOne(img, "CModifier::TryAddDynamicModifier's loop", kDefinitionLoop, error);
    if (!p)
        return false;
    uint8_t* q = locate::FindOne(img, "CModifier::GetTypeFromToken", kGetTypeFromToken, error);
    if (!q)
        return false;
    out.loop = p + kLoopPatch;
    out.found = locate::RelTarget(p + 32, p + 36);
    out.notFound = p + kLoopNotFound;
    out.getType = q;
    out.count = locate::RelTarget(p + 5, p + 9);
    out.data = locate::RelTarget(p + 19, p + 23);
    out.token = static_cast<size_t>(locate::Disp32(p + 26));
    out.stride = static_cast<size_t>(locate::Disp32(p + 42));
    out.type = static_cast<size_t>(locate::Disp32(q + 59));
    // Both functions read the same table the same way.
    if (locate::RelTarget(q + 3, q + 7) != out.data || locate::RelTarget(q + 10, q + 14) != out.count ||
        static_cast<size_t>(locate::Disp32(q + 17)) != out.stride ||
        static_cast<size_t>(locate::Disp32(q + 42)) != out.stride ||
        static_cast<size_t>(locate::Disp32(q + 34)) != out.token || out.stride < out.token + 4 ||
        out.stride < out.type + 4 || out.stride > 0x1000) {
        error = "the modifier definition lookups don't agree on the table";
        return false;
    }
    return true;
}

// The first index of each token in a table that only grows.
class TokenIndex {
public:
    struct Stats {
        uint64_t rebuilds = 0, indexed = 0;
    };

    // The first i < count with token(i) == wanted, or -1, as the game's loop finds it.
    template <class TokenAt>
    int64_t Find(int32_t wanted, int64_t count, TokenAt&& tokenAt) {
        if (count < indexed_)
            Reset();
        for (int attempt = 0; attempt < 2; ++attempt) {
            for (; indexed_ < count; ++indexed_) {
                first_.emplace(tokenAt(indexed_), indexed_);
                ++stats_.indexed;
            }
            auto it = first_.find(wanted);
            if (it == first_.end())
                return -1;
            if (tokenAt(it->second) == wanted)
                return it->second;
            Reset(); // an entry changed in place: index it all again
        }
        return Linear(wanted, count, tokenAt);
    }

    template <class TokenAt>
    static int64_t Linear(int32_t wanted, int64_t count, TokenAt&& tokenAt) {
        for (int64_t i = 0; i < count; ++i)
            if (tokenAt(i) == wanted)
                return i;
        return -1;
    }

    const Stats& stats() const { return stats_; }

private:
    void Reset() {
        first_.clear();
        indexed_ = 0;
        ++stats_.rebuilds;
    }

    std::unordered_map<int32_t, int64_t> first_;
    int64_t indexed_ = 0;
    Stats stats_;
};

// The stub the loop jumps to. find(token = ebx, count = rax) returns the index or -1; the stub then
// enters the game's found code with r8 = data + index * stride, or its not-found code with rax = the
// count, as the loop would. The stack is 16-byte aligned at the jump (TryAddDynamicModifier's frame).
inline std::vector<uint8_t> BuildLoopStub(const void* find, const void* dataGlobal, uint32_t stride,
                                          const void* found, const void* notFound) {
    std::vector<uint8_t> c;
    auto put = [&c](std::initializer_list<uint8_t> b) { c.insert(c.end(), b); };
    auto put64 = [&c](const void* p) {
        const auto v = reinterpret_cast<uint64_t>(p);
        for (int i = 0; i < 8; ++i)
            c.push_back(static_cast<uint8_t>(v >> (8 * i)));
    };
    auto jumpTo = [&](const void* to) {
        put({0xFF, 0x25, 0, 0, 0, 0}); // jmp qword [rip+0]
        put64(to);
    };
    put({0x50});                   // push rax          (the count)
    put({0x48, 0x83, 0xEC, 0x28}); // sub rsp,0x28      (shadow space; aligned again)
    put({0x8B, 0xCB});             // mov ecx,ebx       (the token)
    put({0x48, 0x8B, 0xD0});       // mov rdx,rax
    put({0x48, 0xB8});             // mov rax,find
    put64(find);
    put({0xFF, 0xD0});             // call rax
    put({0x48, 0x83, 0xC4, 0x28}); // add rsp,0x28
    put({0x59});                   // pop rcx           (the count)
    put({0x48, 0x85, 0xC0});       // test rax,rax
    const size_t js = c.size();
    put({0x78, 0x00});             // js notFound
    put({0x4C, 0x8B, 0xC8});       // mov r9,rax        (the loop's index, as the game leaves it)
    put({0x49, 0xB8});             // mov r8,dataGlobal
    put64(dataGlobal);
    put({0x4D, 0x8B, 0x00});       // mov r8,[r8]
    put({0x48, 0x69, 0xC0});       // imul rax,rax,stride
    for (int i = 0; i < 4; ++i)
        c.push_back(static_cast<uint8_t>(stride >> (8 * i)));
    put({0x4C, 0x03, 0xC0});       // add r8,rax
    put({0x48, 0x8B, 0xC1});       // mov rax,rcx
    jumpTo(found);
    c[js + 1] = static_cast<uint8_t>(c.size() - (js + 2));
    put({0x48, 0x8B, 0xC1});       // notFound: mov rax,rcx
    jumpTo(notFound);
    return c;
}

} // namespace modlookup
