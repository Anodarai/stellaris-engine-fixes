// [gameplay] multiplicative_modifiers: the three functions that add a source into a modifier's totals.
//
// A CModifier (CPdxModifier<ModifierType,...>) keeps its keys in two parallel arrays: the types
// (int32, data +0x10, count +0x1c) and the entries (16 bytes: int64 value, int32 type; data +0x38,
// count +0x44). Each key's definition (CPdxModifierDefinition, 0xb0 bytes, in the global
// CPdxModifier::_Definitions) starts with its name (CString _Tag) and has its category at +0x9c; a
// key is only added when that category is in the modifier's own mask (+0xac).
//
//   AddModifierEntry(mod, entry)              (4.6.1 Steam 2c8f30)  total += value
//   AddModifierEntry(mod, entry, scale)       (4.6.1 Steam 2c9170)  total += value * scale
//   AddModifierValueOnly(mod, source, scale)  (4.6.1 Steam 44cac0)  each of source's entries, scaled
//
// Each finds the key in the types array and adds to its entry, or appends the key and sets the
// definition's Used flag. AddModifierInternal (every AddModifier, the modifier node tree's rebuild,
// AddModifierNode) calls the first two; triggered modifiers, jobs and ship modifiers the third.
// Five functions add inline into a temporary modifier instead (CStarbase::RecalcCachedBuiltShipModifiers,
// CGalacticObject::UpdateTriggerModifiers_PopJobs and _Buildings, CFederationProgression::
// CalculateInternalModifier, GetJobsFromHoldings); that temporary then enters through these.
// GOG 4.5.2 names, re/modifier_curve.md. One match each in every Windows build 4.5.2-4.6.1.
#pragma once

#include <string>

#include "../core/locate.h"

namespace modifiercurve {

// AddModifierEntry(mod, entry): 14 bytes moved by the hook (mov [rsp+18h],rbx / push rdi / sub rsp,20h /
// movsxd r9,[rdx+8]).
constexpr char kAddEntry[] =
    "48 89 5C 24 18 57 48 83 EC 20 4C 63 4A 08 48 8B FA 48 8B 05 ?? ?? ?? ?? 48 8B D9 4D 69 C1 ?? ?? ?? ?? "
    "45 8B 84 00 ?? ?? ?? ?? 44 85 81 ?? ?? ?? ?? 74 ?? 48 63 41 ?? 33 D2 44 89 4C 24 30 85 C0 7E ?? 4C 8B C0 "
    "8B CA 48 8B 43 ?? 0F 1F 44 00 00 44 39 08 74 ?? FF C2 48 FF C1 48 83 C0 04 49 3B C8 7C ED 48 8D 4B 08 "
    "48 8D 54 24 30 E8";
constexpr size_t kAddEntryStolen = 14;
constexpr size_t kAddEntryDefinitions = 20; // mov rax,[rip+disp32]: CPdxModifier::_Definitions._pData
constexpr size_t kAddEntryStride = 30;      // imul r8,r9,imm32: sizeof(CPdxModifierDefinition)
constexpr size_t kAddEntryCategory = 38;    // mov r8d,[r8+rax+disp32]: the definition's _Category
constexpr size_t kAddEntryMask = 45;        // test [rcx+disp32],r8d: the modifier's category mask
constexpr size_t kAddEntryCount = 54;       // movsxd rax,[rcx+disp8]: the types' count
constexpr size_t kAddEntryTypes = 74;       // mov rax,[rbx+disp8]: the types' data

// AddModifierEntry(mod, entry, scale): 15 bytes moved (two mov [rsp+N] / push rdi / sub rsp,20h).
constexpr char kAddEntryScaled[] =
    "48 89 5C 24 18 48 89 74 24 20 57 48 83 EC 20 4C 63 52 08 49 8B D8 48 8B 05 ?? ?? ?? ?? 48 8B F2 "
    "4D 69 CA ?? ?? ?? ?? 48 8B F9 45 8B 8C 01 ?? ?? ?? ?? 44 85 89 ?? ?? ?? ?? 0F 84 ?? ?? ?? ?? 48 63 41 ?? "
    "33 D2 44 89 54 24 30 85 C0 7E ?? 4C 8B C0 8B CA 48 8B 47 ?? 44 39 10 74";
constexpr size_t kAddEntryScaledStolen = 15;
constexpr size_t kAddEntryScaledDefinitions = 25;

// AddModifierValueOnly(mod, source, scale): 14 bytes moved (push rbx/rbp/rsi/r13 / sub rsp,38h /
// movsxd rbp,[rdx+44h]).
constexpr char kAddValueOnly[] =
    "40 53 55 56 41 55 48 83 EC 38 48 63 6A ?? 49 8B D8 4C 8B EA 48 8B F1 48 85 ED 0F 8E ?? ?? ?? ?? "
    "48 89 7C 24 60 49 B9 66 E6 09 6A 01 00 00 00 4C 89 64 24 30 49 BB 09 E1 D1 C6 11 6B F1 29 "
    "4C 89 74 24 28 41 BC 33 F3 04 B5 4C 89 7C 24 20 45 33 F6 49 8B 7D ?? 48 8B 05 ?? ?? ?? ?? 49 03 FE "
    "48 63 57 08";
constexpr size_t kAddValueOnlyStolen = 14;
constexpr size_t kAddValueOnlyEntryCount = 13; // movsxd rbp,[rdx+disp8]: the source's entry count
constexpr size_t kAddValueOnlyEntries = 84;    // mov rdi,[r13+disp8]: the source's entry data
constexpr size_t kAddValueOnlyDefinitions = 88;

struct Locations {
    uint8_t* addEntry = nullptr;
    uint8_t* addEntryScaled = nullptr;
    uint8_t* addValueOnly = nullptr;
    uint8_t** definitions = nullptr; // the global holding _Definitions' data pointer
    uint32_t stride = 0;             // sizeof(CPdxModifierDefinition)
    uint32_t category = 0;           // its _Category
    uint32_t settings = 0;           // its _Settings (bit 0 = ShowAsPercent)
    uint32_t mask = 0;               // CModifier: category mask
    uint32_t types = 0, count = 0;   // CModifier: the types' data and count
    uint32_t entries = 0, entryCount = 0; // CModifier: the entries' data and count
};

inline uint32_t Disp32At(const uint8_t* p) { return static_cast<uint32_t>(locate::Disp32(p)); }

inline bool Locate(const locate::Image& img, Locations& out, std::string& error) {
    out.addEntry = locate::FindOne(img, "CPdxModifier::AddModifierEntry", kAddEntry, error);
    if (!out.addEntry)
        return false;
    out.addEntryScaled = locate::FindOne(img, "CPdxModifier::AddModifierEntry (scaled)", kAddEntryScaled, error);
    if (!out.addEntryScaled)
        return false;
    out.addValueOnly = locate::FindOne(img, "CPdxModifier::AddModifierValueOnly", kAddValueOnly, error);
    if (!out.addValueOnly)
        return false;
    uint8_t* defs = locate::RelTarget(out.addEntry + kAddEntryDefinitions, out.addEntry + kAddEntryDefinitions + 4);
    if (defs != locate::RelTarget(out.addEntryScaled + kAddEntryScaledDefinitions,
                                  out.addEntryScaled + kAddEntryScaledDefinitions + 4) ||
        defs != locate::RelTarget(out.addValueOnly + kAddValueOnlyDefinitions,
                                  out.addValueOnly + kAddValueOnlyDefinitions + 4)) {
        error = "the three modifier add functions read different definition tables";
        return false;
    }
    out.definitions = reinterpret_cast<uint8_t**>(defs);
    out.stride = Disp32At(out.addEntry + kAddEntryStride);
    out.category = Disp32At(out.addEntry + kAddEntryCategory);
    out.settings = out.category + 0x0c; // _vMultMin (8 bytes) sits between _Category and _Settings
    out.mask = Disp32At(out.addEntry + kAddEntryMask);
    out.count = out.addEntry[kAddEntryCount];
    out.types = out.addEntry[kAddEntryTypes];
    out.entries = out.addValueOnly[kAddValueOnlyEntries];
    out.entryCount = out.addValueOnly[kAddValueOnlyEntryCount];
    // The layout the hooks assume: a definition starts with its name, holds its category and settings
    // inside, and a modifier's arrays sit where the game's own code reads them.
    if (out.stride < 0x40 || out.stride > 0x400 || out.category + 4 > out.stride || out.settings + 4 > out.stride ||
        out.types >= out.count || out.entries >= out.entryCount || out.mask < out.entryCount) {
        error = "unexpected modifier layout";
        return false;
    }
    return true;
}

} // namespace modifiercurve
