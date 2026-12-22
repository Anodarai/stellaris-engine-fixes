// [numeric_fixes] remove_all_districts_guard: the script effect `remove_all_districts = yes` on a colony
// that has no districts.
//
// CRemoveAllDistrictsEffect::ExecuteActual (4.6.1 Steam 14189a6e0, GOG 4.5.2 141723390) takes the
// scope's colony, removes its districts from the last down to index 1, and then, for the one it keeps:
//
//   mov rdx,[TPdxRef<CDistrict>::_pDatabase]
//   mov rbx,[rsp+30h]
//   test rdx,rdx / jz null
//   mov rax,[rdi+88h]          ; colony->_Districts._pData        <- the 18 bytes replaced
//   mov r8d,[rax]              ; element 0's id, read whatever _nSize is
//   mov eax,r8d
//   and eax,0FFFFFFh
//   cmp eax,[rdx+20h] / ...    ; the id lookup; a stale id gives the null district
//   mov rcx,rdi
//   mov dword [rax+1C8h],1     ; ...whose _Level is then written
//   mov rdi,[rsp+20h] / add rsp,28h / jmp CColony::EnsurePopJobsAreUpToDate
//
// With `_nSize == 0` the read goes through an empty array's pointer (null when it never held anything:
// an access violation) or reads a stale id and writes 1 into the shared null district. The fix replaces
// those 18 position-independent bytes with a jump to a stub that, for `_nSize <= 0`, counts the call
// and goes straight to the epilogue (rcx = colony), so EnsurePopJobsAreUpToDate still runs as it did;
// otherwise it runs the same 18 bytes and returns. A colony with districts is untouched.
//
// Two variants: 4.6.0+ keeps the colony in rdi, 4.5.x in rsi (and calls CDistrict::SetToBeKilled where
// 4.6 inlines it). Exactly one of them matches once in every Windows build 4.5.2-4.6.2, Steam and GOG
// [V, sigscan]. The offsets of _pData and _nSize are read from the matched code and checked against
// each other. No game access here: test/districtguard_test.cpp runs the stub on fake colonies.
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../core/locate.h"

namespace districtguard {

// The whole ExecuteActual, 4.6.0+ (colony in rdi).
constexpr char kExecute46[] =
    "48 83 EC 28 80 B9 ?? ?? ?? ?? 00 0F 84 ?? ?? ?? ?? 48 8B CA 48 89 7C 24 20 E8 ?? ?? ?? ?? "
    "48 8B 50 08 48 8B F8 48 8D 48 08 FF 52 08 84 C0 0F 84 ?? ?? ?? ?? "
    "48 89 5C 24 30 8B 9F ?? ?? ?? ?? FF CB 83 FB 01 0F 8C ?? ?? ?? ?? "
    "48 63 C3 48 89 6C 24 38 48 89 74 24 40 48 8D 34 85 00 00 00 00 90 "
    // the loop, from the last district down to index 1
    "48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? 48 8B 87 ?? ?? ?? ?? 44 8B 04 06 41 8B C0 25 FF FF FF 00 "
    "3B 42 20 73 ?? 8B C8 48 8B 42 18 48 03 C9 48 8B 4C C8 08 48 85 C9 74 ?? 44 39 41 08 74 ?? "
    "48 8B 0D ?? ?? ?? ?? 81 89 ?? ?? ?? ?? 00 00 00 80 48 8B 01 FF 50 10 "
    "44 8D 43 01 8B D3 48 8D 8F ?? ?? ?? ?? E8 ?? ?? ?? ?? FF CB 48 83 EE 04 83 FB 01 7D ?? "
    "48 8B 74 24 40 48 8B 6C 24 38 "
    // element 0, read unconditionally
    "48 8B 15 ?? ?? ?? ?? 48 8B 5C 24 30 48 85 D2 74 ?? "
    "48 8B 87 ?? ?? ?? ?? 44 8B 00 41 8B C0 25 FF FF FF 00 "
    "3B 42 20 73 ?? 8B C8 48 8B 42 18 48 03 C9 48 8B 44 C8 08 48 85 C0 74 ?? 44 39 40 08 74 ?? "
    "48 8B 05 ?? ?? ?? ?? 48 8B CF C7 80 ?? ?? ?? ?? 01 00 00 00 "
    "48 8B 7C 24 20 48 83 C4 28 E9 ?? ?? ?? ?? 48 8B 7C 24 20 48 83 C4 28 C3";

// The same in 4.5.x (colony in rsi; the loop calls CDistrict::SetToBeKilled).
constexpr char kExecute45[] =
    "48 83 EC 28 80 B9 ?? ?? ?? ?? 00 0F 84 ?? ?? ?? ?? 48 8B CA 48 89 74 24 40 E8 ?? ?? ?? ?? "
    "48 8B 50 08 48 8B F0 48 8D 48 08 FF 52 08 84 C0 0F 84 ?? ?? ?? ?? "
    "48 89 5C 24 30 8B 9E ?? ?? ?? ?? FF CB 83 FB 01 0F 8C ?? ?? ?? ?? "
    "48 63 C3 48 89 6C 24 38 48 89 7C 24 20 48 8D 3C 85 00 00 00 00 90 "
    "48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? 48 8B 86 ?? ?? ?? ?? 44 8B 04 07 41 8B C0 25 FF FF FF 00 "
    "3B 42 20 73 ?? 8B C8 48 8B 42 18 48 03 C9 48 8B 4C C8 08 48 85 C9 74 ?? 44 39 41 08 74 ?? "
    "48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "44 8D 43 01 8B D3 48 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? FF CB 48 83 EF 04 83 FB 01 7D ?? "
    "48 8B 7C 24 20 48 8B 6C 24 38 "
    "48 8B 15 ?? ?? ?? ?? 48 8B 5C 24 30 48 85 D2 74 ?? "
    "48 8B 86 ?? ?? ?? ?? 44 8B 00 41 8B C0 25 FF FF FF 00 "
    "3B 42 20 73 ?? 8B C8 48 8B 42 18 48 03 C9 48 8B 44 C8 08 48 85 C0 74 ?? 44 39 40 08 74 ?? "
    "48 8B 05 ?? ?? ?? ?? 48 8B CE C7 80 ?? ?? ?? ?? 01 00 00 00 "
    "48 8B 74 24 40 48 83 C4 28 E9 ?? ?? ?? ?? 48 8B 74 24 40 48 83 C4 28 C3";

// Where things are in each variant, from the function's start.
struct Variant {
    const char* pattern;
    uint8_t colonyReg; // 6 = rsi, 7 = rdi
    size_t sizeLoad;   // mov ebx,[colony+_nSize]
    size_t loopData;   // mov rax,[colony+_pData] in the loop
    size_t array;      // lea rcx,[colony+_Districts] (RemoveRange's this)
    size_t site;       // mov rax,[colony+_pData] after the loop: the replaced bytes
    size_t epilogue;   // mov rcx,colony; mov dword [rax+_Level],1; then the epilogue's register restore
};
constexpr Variant kVariants[] = {
    {kExecute46, 7, 57, 108, 186, 236, 291},
    {kExecute45, 6, 57, 108, 175, 225, 280},
};

constexpr size_t kStolen = 18; // mov rax,[colony+data]; mov r8d,[rax]; mov eax,r8d; and eax,0FFFFFFh

struct Location {
    uint8_t* function = nullptr; // ExecuteActual
    uint8_t* at = nullptr;       // the replaced bytes
    uint8_t* resume = nullptr;   // at + kStolen
    uint8_t* skipTo = nullptr;   // the epilogue: restores the saved register, tail-calls EnsurePopJobsAreUpToDate
    uint8_t colonyReg = 0;
    uint32_t dataOffset = 0; // _Districts._pData
    uint32_t sizeOffset = 0; // _Districts._nSize
};

inline uint32_t Read32(const uint8_t* p) {
    uint32_t v;
    memcpy(&v, p, sizeof(v));
    return v;
}

// The bytes the stub replaces, for a colony register and _pData offset.
inline void Original(uint8_t colonyReg, uint32_t dataOffset, uint8_t out[kStolen]) {
    const uint8_t code[kStolen] = {0x48, 0x8B, static_cast<uint8_t>(0x80 | colonyReg), 0, 0, 0, 0,
                                   0x44, 0x8B, 0x00, 0x41, 0x8B, 0xC0, 0x25, 0xFF, 0xFF, 0xFF, 0x00};
    memcpy(out, code, kStolen);
    memcpy(out + 3, &dataOffset, sizeof(dataOffset));
}

inline bool Locate(const locate::Image& img, Location& loc, std::string& error) {
    const Variant* variant = nullptr;
    uint8_t* fn = nullptr;
    for (const Variant& v : kVariants) {
        auto hits = locate::FindInCode(img, v.pattern, 2);
        if (hits.size() > 1) {
            error = "remove_all_districts: more than one match";
            return false;
        }
        if (hits.size() == 1) {
            if (fn) {
                error = "remove_all_districts: both variants match";
                return false;
            }
            fn = hits[0];
            variant = &v;
        }
    }
    if (!fn) {
        error = "remove_all_districts: not found";
        return false;
    }
    const uint32_t size = Read32(fn + variant->sizeLoad + 2);
    const uint32_t loopData = Read32(fn + variant->loopData + 3);
    const uint32_t array = Read32(fn + variant->array + 3);
    const uint32_t data = Read32(fn + variant->site + 3);
    // One CPdxArray<int>: _pData at +8 and _nSize at +0x14 of the array RemoveRange is given.
    if (loopData != data || array + 8 != data || array + 0x14 != size) {
        error = "remove_all_districts: the district array's offsets disagree";
        return false;
    }
    loc.function = fn;
    loc.at = fn + variant->site;
    loc.resume = loc.at + kStolen;
    loc.skipTo = fn + variant->epilogue + 3 + 10;
    loc.colonyReg = variant->colonyReg;
    loc.dataOffset = data;
    loc.sizeOffset = size;
    return true;
}

// The stub. `emptyCount` counts the calls on colonies without districts (atomically). Registers: on
// the normal path exactly as the replaced bytes leave them; on the empty path rax is spent (the
// epilogue doesn't read it) and rcx = colony, as the game sets it before its write.
inline std::vector<uint8_t> BuildStub(const Location& loc, volatile int64_t* emptyCount) {
    std::vector<uint8_t> c;
    auto put = [&c](std::initializer_list<uint8_t> b) { c.insert(c.end(), b); };
    auto put32 = [&c](uint32_t v) {
        for (int i = 0; i < 4; ++i)
            c.push_back(static_cast<uint8_t>(v >> (8 * i)));
    };
    auto put64 = [&c](uint64_t v) {
        for (int i = 0; i < 8; ++i)
            c.push_back(static_cast<uint8_t>(v >> (8 * i)));
    };
    auto jump = [&](const void* to) {
        put({0xFF, 0x25, 0, 0, 0, 0}); // jmp qword [rip+0]
        put64(reinterpret_cast<uint64_t>(to));
    };
    put({0x83, static_cast<uint8_t>(0xB8 | loc.colonyReg)}); // cmp dword [colony+disp32],0
    put32(loc.sizeOffset);
    put({0x00});
    const size_t jle = c.size();
    put({0x7E, 0x00}); // jle empty
    uint8_t original[kStolen];
    Original(loc.colonyReg, loc.dataOffset, original);
    c.insert(c.end(), original, original + kStolen);
    jump(loc.resume);
    c[jle + 1] = static_cast<uint8_t>(c.size() - (jle + 2));
    // empty: count, rcx = colony, the epilogue.
    put({0x48, 0xB8}); // mov rax,imm64
    put64(reinterpret_cast<uint64_t>(emptyCount));
    put({0xF0, 0x48, 0xFF, 0x00});                                 // lock inc qword [rax]
    put({0x48, 0x8B, static_cast<uint8_t>(0xC8 | loc.colonyReg)}); // mov rcx,colony
    jump(loc.skipTo);
    return c;
}

} // namespace districtguard
