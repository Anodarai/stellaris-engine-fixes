// Patterns and locators for startup lookup hashes (fast_startup_lookups) and script reader
// speedups (fast_script_reader).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "../core/locate.h"

namespace locate {

struct StartupLookupLocations {
    // Modifier definitions array: [data, count] (count at +0xC)
    uint8_t* modDefs = nullptr;
    size_t modDefStride = 0;
    size_t modDefToken = 0;

    // CPdxModifier::TryReadMember scan patch
    uint8_t* tryReadPatch = nullptr;
    uint8_t* tryReadFound = nullptr;
    uint8_t* tryReadNotFound = nullptr;

    // CModifier::TryAddDynamicModifier scan patch
    uint8_t* addDynPatch = nullptr;
    uint8_t* addDynFound = nullptr;
    uint8_t* addDynNone = nullptr;

    // CReader::FindVariable (hooked, 14 stolen bytes)
    uint8_t* findVar = nullptr;
    size_t varArrayData = 0;
    size_t varArrayCount = 0;
    size_t varStride = 0;
    size_t varToken = 0;

    // CReader::ReadVariable inline global @variable scan patch
    uint8_t* globalVars = nullptr;
    uint8_t* globVarPatch = nullptr;
    uint8_t* globVarFound = nullptr;
    uint8_t* globVarNone = nullptr;

    // CEffectDatabase::RemoveInstance backward scan patch
    uint8_t* effectRemPatch = nullptr;
    uint8_t* effectRemFound = nullptr;
    uint8_t* effectRemAbsent = nullptr;
    size_t effectArrayData = 0;
    size_t effectArrayCount = 0;
};

constexpr size_t kFindVarStolenBytes = 14;

// CPdxModifier::TryReadMember from entry through its modifier-definition scan.
// +0x29 (41): `xor edi, edi` (patch site); +46 disp32 defs+count; +60 disp32 defs; +66 disp32 token;
// +82 disp32 stride; +53 jle notFound (+0x5B); +73 je found (+0x6D).
constexpr char kStartupTryReadMember[] =
    "48 89 5C 24 08 55 56 57 48 83 EC 60 48 8B DA 48 8B F1 41 83 F8 1B 0F 84 ?? ?? ?? ?? "
    "41 81 F8 F0 00 00 00 0F 84 ?? ?? ?? ?? 33 FF 4C 63 0D ?? ?? ?? ?? 4D 85 C9 7E 24 33 D2 "
    "48 8B 05 ?? ?? ?? ?? 48 05 ?? ?? ?? ?? 44 39 00 74 22 FF C7 48 FF C2 48 05 ?? ?? ?? ?? 49 3B D1 7C EB";

// CModifier::TryAddDynamicModifier scan: +2 `movsxd rax, [defs+count]` (patch site),
// +5 disp32 defs+count, +19 disp32 defs, +26 disp32 token, +32 rel32 found, +42 disp32 stride, +51 none.
constexpr char kStartupAddDynMod[] =
    "8B D8 48 63 05 ?? ?? ?? ?? 85 C0 7E 26 45 33 C9 4C 8B 05 ?? ?? ?? ?? 41 39 98 ?? ?? ?? ?? "
    "0F 84 ?? ?? ?? ?? 49 FF C1 49 81 C0 ?? ?? ?? ?? 4C 3B C8 7C E4 89 06";

// CReader::FindVariable: +9 count, +23 data, +33 token, +46 stride.
// First 14 bytes: `41 56` (2) + `48 83 EC 20` (4) + `48 63 42 14` (4) + `45 33 C9` (3) -> 13;
// + `4D 8B F0` (3) -> 16 bytes! Use 16 stolen bytes.
constexpr size_t kFindVarHookStolen = 16;

constexpr char kStartupFindVariable[] =
    "41 56 48 83 EC 20 48 63 42 ?? 45 33 C9 4D 8B F0 85 C0 7E ?? 4C 8B 42 ?? 4C 8B D0 41 8B D1 "
    "49 8D 40 ?? 39 08 74 ?? 41 FF C1 48 FF C2 48 05 ?? ?? ?? ??";

// CReader::ReadVariable inline global @variable scan (prefix before alignment NOP):
// +6 rel32 FindVariable, +21 disp32 globalVars, +28 jz none, +30 `mov ecx, r12d` (patch site),
// +36 disp32 globalVars+count, +43 jle none, +48 disp32 globalVars+data.
constexpr char kStartupGlobVarPrefix[] =
    "48 8B D3 8B CE E8 ?? ?? ?? ?? 84 C0 0F 85 ?? ?? ?? ?? 48 8D 05 ?? ?? ?? ?? 48 3B D8 74 ?? "
    "41 8B CC 44 8B 05 ?? ?? ?? ?? 45 85 C0 7E ?? 48 8B 1D ?? ?? ?? ??";

// Loop body after the 8-byte (Steam) or 10-byte (GOG) alignment NOP:
// +6 disp32 varStride, +13 disp8 varToken, +16 rel32 found.
constexpr char kStartupGlobVarBody[] =
    "48 63 D1 48 69 C2 ?? ?? ?? ?? 39 74 18 ?? 0F 84 ?? ?? ?? ?? FF C1 41 3B C8 7C E5";

// CEffectDatabase::RemoveInstance: +13 `xor r8d, r8d` (patch site), +19 count, +25 jle absent,
// +30 data, +37 je found (+0x38).
constexpr char kStartupRemoveInstance[] =
    "48 89 5C 24 08 57 48 83 EC 20 48 8B FA 45 33 C0 48 63 51 ?? 48 8B D9 85 D2 7E ?? 48 8B 41 ?? "
    "45 33 C9 48 39 38 74 ?? 41 FF C0 49 FF C1 48 83 C0 08 4C 3B CA 7C EC EB ?? 41 83 F8 FF 7E ??";

inline bool LocateStartupLookups(const Image& img, StartupLookupLocations& out, std::string& error) {
    uint8_t* tr = FindOne(img, "CPdxModifier::TryReadMember", kStartupTryReadMember, error);
    if (!tr)
        return false;
    uint8_t* ad = FindOne(img, "CModifier::TryAddDynamicModifier scan", kStartupAddDynMod, error);
    if (!ad)
        return false;
    uint8_t* fv = FindOne(img, "CReader::FindVariable", kStartupFindVariable, error);
    if (!fv)
        return false;
    uint8_t* gv = FindOne(img, "CReader::ReadVariable global scan", kStartupGlobVarPrefix, error);
    if (!gv)
        return false;
    uint8_t* ri = FindOne(img, "CEffectDatabase::RemoveInstance", kStartupRemoveInstance, error);
    if (!ri)
        return false;

    uint8_t* defs1 = RelTarget(tr + 60, tr + 64);
    uint8_t* defsCnt1 = RelTarget(tr + 46, tr + 50);
    uint8_t* defs2 = RelTarget(ad + 19, ad + 23);
    uint8_t* defsCnt2 = RelTarget(ad + 5, ad + 9);
    size_t tok1 = static_cast<size_t>(Disp32(tr + 66));
    size_t stride1 = static_cast<size_t>(Disp32(tr + 82));
    size_t tok2 = static_cast<size_t>(Disp32(ad + 26));
    size_t stride2 = static_cast<size_t>(Disp32(ad + 42));
    if (defs1 != defs2 || defsCnt1 != defs1 + 0xC || defsCnt2 != defsCnt1 || tok1 != tok2 || stride1 != stride2) {
        error = "startup lookups: modifier definition table mismatch between TryReadMember and TryAddDynamicModifier";
        return false;
    }
    out.modDefs = defs1;
    out.modDefStride = stride1;
    out.modDefToken = tok1;
    out.tryReadPatch = tr + 0x29;
    out.tryReadNotFound = tr + 55 + static_cast<int8_t>(tr[54]);
    out.tryReadFound = tr + 75 + static_cast<int8_t>(tr[74]);
    out.addDynPatch = ad + 2;
    out.addDynFound = RelTarget(ad + 32, ad + 36);
    out.addDynNone = ad + 13 + static_cast<int8_t>(ad[12]);

    out.findVar = fv;
    out.varArrayCount = fv[9];
    out.varArrayData = fv[23];
    out.varToken = fv[33];
    out.varStride = static_cast<size_t>(Disp32(fv + 46));

    // Verify global var prefix calls FindVariable and find its loop body after the alignment NOP.
    if (RelTarget(gv + 6, gv + 10) != fv) {
        error = "startup lookups: global variable scan does not call FindVariable";
        return false;
    }
    uint8_t* gvars = RelTarget(gv + 21, gv + 25);
    if (RelTarget(gv + 36, gv + 40) != gvars + out.varArrayCount ||
        RelTarget(gv + 48, gv + 52) != gvars + out.varArrayData) {
        error = "startup lookups: global variable array offsets mismatch";
        return false;
    }
    uint8_t* gvBody = FindWithin(gv + 52, 48, "global variable loop body", kStartupGlobVarBody, error);
    if (!gvBody)
        return false;
    if (static_cast<size_t>(Disp32(gvBody + 6)) != out.varStride || gvBody[13] != out.varToken) {
        error = "startup lookups: global variable loop stride/token mismatch";
        return false;
    }
    uint8_t* gvNone = gv + 30 + static_cast<int8_t>(gv[29]);
    if (gv + 45 + static_cast<int8_t>(gv[44]) != gvNone || gvBody + 27 != gvNone) {
        error = "startup lookups: global variable scan exit targets mismatch";
        return false;
    }
    out.globalVars = gvars;
    out.globVarPatch = gv + 30;
    out.globVarFound = RelTarget(gvBody + 16, gvBody + 20);
    out.globVarNone = gvNone;

    out.effectArrayCount = ri[19];
    out.effectArrayData = ri[30];
    out.effectRemPatch = ri + 0xD;
    out.effectRemAbsent = ri + 27 + static_cast<int8_t>(ri[26]);
    out.effectRemFound = ri + 39 + static_cast<int8_t>(ri[38]);
    return true;
}

// --- Script reader speedups (fast_script_reader) --------------------------------------------

struct ScriptReaderLocations {
    // CMetaScriptTemplate::ProcessSourceForArguments (hooked, 15 stolen bytes)
    uint8_t* processArgs = nullptr;
    uint8_t* getArgValue = nullptr;
    size_t argArrayData = 0x8;
    size_t argArrayCount = 0;
    size_t argStride = 0;
    size_t argStart = 0;
    size_t argEnd = 0;

    // CString::ReplaceAll (hooked, 15 stolen bytes)
    uint8_t* replaceAll = nullptr;

    // CString::Assign (from LocateLexer)
    uint8_t* stringAssign = nullptr;

    // Optional 4.6.0+ database lookups (null on 4.5.x):
    uint8_t* traitFind = nullptr;   // CTraitDatabase::FindByName (hooked, 16 stolen bytes)
    uint8_t** nullTrait = nullptr;  // TPdxNullObject<CTrait>::_pInstance
    size_t traitGroups = 0;
    size_t traitGroupsMask = 0;
    size_t traitGroupsExtra = 0;
    size_t traitSlotSize = 0;
    size_t traitSlotUsed = 4;
    size_t traitSlotTraits = 0x38;
    size_t traitKeyOffset = 0x20;

    uint8_t* staticModFind = nullptr;   // CStaticModifierDatabase::Find (hooked, 15 stolen bytes)
    uint8_t** nullStaticMod = nullptr;  // TPdxNullObject<CStaticModifier>::_pInstance
    size_t staticModObjects = 0x50;
    size_t staticModKey = 0x10;
    size_t staticModRemoved = 0x71;
};

constexpr size_t kProcessArgsStolenBytes = 15;
constexpr size_t kReplaceAllStolenBytes = 15;
constexpr size_t kTraitFindStolenBytes = 16;
constexpr size_t kStaticModFindStolenBytes = 15;

// CMetaScriptTemplate::ProcessSourceForArguments:
// +53 argArrayCount, +69 argStride (imm8), +101 rel32 GetArgumentValue, +109 argStart.
constexpr char kStartupProcessArgs[] =
    "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 20 55 41 54 41 55 41 56 41 57 48 8D 6C 24 C9 "
    "48 81 EC E0 00 00 00 4D 8B E8 4C 8B E2 4C 8B F1 33 FF 89 7D ?? 41 8B 70 ?? 83 EE 01 "
    "0F 88 ?? ?? ?? ?? 48 63 C6 4C 6B F8 ??";

// CString::ReplaceAll: 15 stolen bytes (`mov [rsp+8],rbx; mov [rsp+10],rbp; mov [rsp+18],rsi`).
constexpr char kStartupReplaceAll[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 55 41 56 41 57 48 83 EC 30 "
    "49 8B D8 48 8B FA 4C 8B E9 48 C7 C6 FF FF FF FF 66 90 48 FF C6 80 3C 32 00 75 F7 "
    "48 C7 C5 FF FF FF FF 48 FF C5 41 80 3C 28 00 75 F6 45 33 FF";

// CTraitDatabase::FindByName (4.6.0+): +13 disp32 groups, +38 disp8 slotSize, +41 disp8 slotSize + used
// (the next slot's used byte), +48 disp32 extra, +55 disp32 mask. (4.6.1 Steam +557600: groups 0xA8,
// slots 0x50 bytes, used +4, mask 0xB4, extra 0xB8.) Offsets read one byte late (+49, +56) crashed
// the game while it loaded the trait database.
// First 17 bytes: `48 89 54 24 10` (5) + `53` (1) + `48 83 EC 50` (4) + `4C 8B 89 A8 00 00 00` (7).
constexpr size_t kTraitFindHookStolen = 17;

// In the loop over a slot's traits: `movsxd rax,[rbx+4C]` (count), `mov rsi,[rbx+40]` (data), and the
// key compare `mov r8,[rcx+30]; add rcx,20` (the trait's CString at +0x10: size +0x30, text +0x20).
constexpr char kTraitCount[] = "48 63 43 4C";
constexpr char kTraitData[] = "48 8B 73 40";
constexpr char kTraitKey[] = "4C 8B 41 30 48 83 C1 20";

constexpr char kStartupTraitFind[] =
    "48 89 54 24 10 53 48 83 EC 50 4C 8B 89 ?? ?? ?? ?? 4C 8B C1 49 8B D9 41 80 79 04 00 75 0F "
    "66 90 48 8B C3 48 83 C3 ?? 80 78 ?? 00 74 F3 0F B6 89 ?? ?? ?? ?? 41 8B 80 ?? ?? ?? ?? FF C1";

// CStaticModifierDatabase::Find (CGameDatabase<T>::Find, matched near TryAddDynamicModifier):
// +32 disp8 count (objects+0x14), +50 disp8 data (objects+0x8), +125 disp8 removed, +135 disp32 of
// `48 8B 05 <nullInstance>` (at +132). (4.6.1 Steam +407DE0: count 0x64, data 0x58.)
constexpr char kStartupStaticModFind[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 54 41 56 41 57 48 83 EC 20 "
    "8B 69 ?? 33 DB 85 ED 7E ?? 4C 8B 7A 28 48 8D 72 10 4C 8B 71 ?? 4C 8B 62 20 66 0F 1F 84 00 00 00 00 00 "
    "48 63 C3 48 8B D6 49 8B 3C C6 49 83 FF 10 72 03 48 8B 16 48 83 7F 38 10 48 8D 4F 20 4C 8B 47 30 "
    "72 03 48 8B 09 4D 3B C4 75 09 E8 ?? ?? ?? ?? 85 C0 74 08 FF C3 3B DD 7C C7 EB 09 80 7F ?? 00 "
    "48 8B C7 74 07 48 8B 05 ?? ?? ?? ??";

inline bool LocateScriptReader(const Image& img, const uint8_t* addDynAnchor, ScriptReaderLocations& out,
                               std::string& error) {
    LexerLocations lexer;
    if (!LocateLexer(img, lexer, error))
        return false;
    out.stringAssign = lexer.assign;

    uint8_t* pa = FindOne(img, "CMetaScriptTemplate::ProcessSourceForArguments", kStartupProcessArgs, error);
    if (!pa)
        return false;
    uint8_t* ra = FindOne(img, "CString::ReplaceAll", kStartupReplaceAll, error);
    if (!ra)
        return false;

    out.processArgs = pa;
    out.argArrayCount = pa[53];
    out.argStride = pa[69];
    // Find `call GetArgumentValue` (`48 8D 4D 07 E8 ?? ?? ?? ?? 90 44 8B 4B ??`) right after the prologue.
    uint8_t* callSite = FindWithin(pa + 70, 64, "GetArgumentValue call", "48 8D 4D 07 E8 ?? ?? ?? ?? 90 44 8B 4B ??", error);
    if (!callSite)
        return false;
    out.getArgValue = RelTarget(callSite + 5, callSite + 9);
    out.argStart = callSite[13];
    out.argEnd = out.argStart + 4;
    out.replaceAll = ra;

    // Optional 4.6.0+ CTraitDatabase::FindByName
    std::string ignored;
    if (uint8_t* tf = FindOne(img, "CTraitDatabase::FindByName", kStartupTraitFind, ignored)) {
        // Null object load `48 8B 05 ?? ?? ?? ??` near the tail (+0xD0..+0x150).
        uint8_t* nullLoad = FindWithin(tf + 0xD0, 0x80, "null trait load", "48 8B 05 ?? ?? ?? ??", ignored);
        // The fields the hook reads besides those in the pattern, as the loop over a slot uses them.
        const bool layout = FindWithin(tf + 61, 0xA0, "trait count", kTraitCount, ignored) &&
                            FindWithin(tf + 61, 0xA0, "trait data", kTraitData, ignored) &&
                            FindWithin(tf + 61, 0xA0, "trait key", kTraitKey, ignored);
        const size_t slotSize = tf[38];
        const size_t groups = static_cast<size_t>(Disp32(tf + 13));
        const size_t extra = static_cast<size_t>(Disp32(tf + 48));
        const size_t mask = static_cast<size_t>(Disp32(tf + 55));
        // The used byte the loop tests is the first slot's +4, then the next slot's +slotSize+4.
        const bool consistent = slotSize >= 0x50 && tf[41] == slotSize + out.traitSlotUsed && groups < 0x1000 &&
                                extra < 0x1000 && mask < 0x1000 && 0x40 + 0x10 <= slotSize;
        if (nullLoad && layout && consistent) {
            out.traitFind = tf;
            out.traitGroups = groups;
            out.traitSlotSize = slotSize;
            out.traitGroupsExtra = extra;
            out.traitGroupsMask = mask;
            out.nullTrait = reinterpret_cast<uint8_t**>(RelTarget(nullLoad + 3, nullLoad + 7));
        }
    }

    // Optional CStaticModifierDatabase::Find (anchored right after TryAddDynamicModifier).
    if (addDynAnchor) {
        auto hits = FindInCode(img, kStartupStaticModFind, 16);
        uint8_t* best = nullptr;
        size_t bestDist = 0x10000;
        for (uint8_t* h : hits) {
            if (h > addDynAnchor && static_cast<size_t>(h - addDynAnchor) < bestDist) {
                bestDist = static_cast<size_t>(h - addDynAnchor);
                best = h;
            }
        }
        // The count and the data must be one CPdxArray (data +0x8, count +0x14).
        if (best && best[50] >= 0x8 && best[32] == best[50] + 0xC) {
            out.staticModFind = best;
            out.staticModObjects = best[50] - 0x8;
            out.staticModRemoved = best[125];
            out.nullStaticMod = reinterpret_cast<uint8_t**>(RelTarget(best + 135, best + 139));
        }
    }
    return true;
}

} // namespace locate
