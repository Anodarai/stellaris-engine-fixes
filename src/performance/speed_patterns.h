// Locations for the [speed] savings (simulation_runtime.inl, loadtime_runtime.inl): fleet
// automation's intel lookup, the combat participants map, the AI's megastructure placement, the
// lexer's token strings, the modifier documentation and the deferred references.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "../core/locate.h"
#include "armynames.h"

namespace locate {

// --- Fleet automation's intel lookup (fast_intel_lookup) ------------------------------------

// Fleet automation's pathfinding and the intel lookup inside it (re/simulation_speed.md).
struct IntelLocations {
    uint8_t* lookup =
        nullptr; // intel(country, system id, owner id): the country's intel on the owner's fleets there (hooked)
    uint8_t* search = nullptr; // the shortest-path search fleet automation runs; 6 integer arguments (hooked)
    size_t selfObject = 0;     // CCountry: pointer to an object whose +selfId is the country's own id
    size_t selfId = 0;
    uint8_t* selfRelation = nullptr;       // the relation used for the country itself
    size_t relData = 0, relCount = 0;      // CCountry: relations, 0x70 bytes each, owner id first
    size_t relObject = 0;                  // relation object within an entry
    uint8_t** defaultRelation = nullptr;   // the relation used when there is none
    size_t relVirtual = 0;                 // vtable byte offset of the relation's check
    size_t relFlags = 0, relSharedBit = 0; // flags word and the bit for shared intel
    uint8_t** countryDb = nullptr;         // &TPdxRef<CCountry>::_pDatabase
    uint8_t** nullCountry = nullptr;       // &TPdxNullObject<CCountry>::_pInstance
    size_t countryId = 0;
    size_t ownerIntel = 0;              // CCountry: the hash table of intel per system id
    uint8_t* hashFind = nullptr;        // its lookup: int find(table, system id)
    size_t noOwnIntel = 0;              // CCountry: int, non-zero: no intel of its own
    uint8_t* ownIntelExpired = nullptr; // bool f(country): its own intel is out of date
    size_t sysData = 0, sysCount = 0;   // CCountry: per-system entries, 0x28 bytes each
    size_t sysKey = 0;                  // entry: system id
    size_t subData = 0, subCount = 0;   // entry: sub-entries, 0x18 bytes each
    size_t subValue = 0;                // sub-entry: int; the result is the largest, at least 0
};

// The intel lookup, whole (re/simulation_speed.md, "Fleet automation"). Its first 15 bytes (three
// `mov [rsp+N], reg`) are moved by the hook. Strides (0x70, 0x28, 0x18) are fixed in the pattern;
// the offsets read from it are listed in LocateIntel.
constexpr char kIntelLookup[] =
    "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 20 48 8B 81 ?? ?? ?? ?? 41 8B D8 8B FA 48 8B F1 "
    "44 3B 40 ?? 75 ?? 4C 8D 35 ?? ?? ?? ?? EB ?? 48 8B 91 ?? ?? ?? ?? 48 63 81 ?? ?? ?? ?? 4C 6B C0 70 4C 03 C2 "
    "49 3B D0 74 ?? 0F 1F 00 39 1A 74 ?? 48 83 C2 70 49 3B D0 75 ?? 49 3B D0 4C 8D 72 ?? 4C 0F 44 35 ?? ?? ?? ?? "
    "49 8B 06 49 8B CE FF 50 ?? 84 C0 74 ?? 41 8B 46 ?? 48 C1 E8 ?? A8 01 74 ?? 48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? "
    "8B C3 25 FF FF FF 00 3B 42 20 73 ?? 8B C8 48 8B 42 18 48 03 C9 48 8B 4C C8 08 48 85 C9 74 ?? 39 59 ?? 74 ?? "
    "48 8B 0D ?? ?? ?? ?? 48 81 C1 ?? ?? ?? ?? 8B D7 E8 ?? ?? ?? ?? EB ?? 83 BE ?? ?? ?? ?? 00 75 ?? 48 8B CE "
    "E8 ?? ?? ?? ?? 84 C0 75 ?? 48 63 86 ?? ?? ?? ?? 48 8B 96 ?? ?? ?? ?? 48 8D 0C 80 48 8D 04 CA 48 3B D0 74 ?? "
    "0F 1F 40 00 39 7A ?? 74 ?? 48 83 C2 28 48 3B D0 75 ?? 33 C0 48 8B 5C 24 30 48 8B 74 24 38 48 8B 7C 24 40 "
    "48 83 C4 20 41 5E C3 48 85 D2 74 ?? 48 63 42 ?? 45 33 C0 4C 8B 4A ?? 48 8D 0C 40 49 8D 04 C9 4C 3B C8 74 ?? "
    "0F 1F 40 00 66 0F 1F 84 00 00 00 00 00 45 3B 41 ?? 45 0F 4C 41 ?? 49 83 C1 18 4C 3B C8 75 ?? 41 8B C0 EB";

constexpr size_t kIntelLookupStolenBytes = 15;

// Fleet automation's call of the search (+35 call): six arguments, the last two on the stack.
constexpr char kSearchCall[] =
    "4C 8B 42 08 48 8D 4C 24 ?? 48 8B 12 4C 8B CF 48 89 44 24 ?? 48 8D 44 24 ?? 48 89 44 24 28 4C 89 54 24 20 "
    "E8 ?? ?? ?? ?? EB";

// The search's prologue: its first 15 bytes (three `mov [rsp+N], reg`) are moved by the hook. Seven
// template copies share it, hence the call site above. The body after the xmm6 spill differs in 4.6.0.
constexpr char kSearchPrologue[] =
    "4C 89 4C 24 20 4C 89 44 24 18 48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 81 EC ?? ?? ?? ?? "
    "48 8D 6C 24 ?? 0F 29 75 ??";

constexpr size_t kSearchStolenBytes = 15;

// Fills `out` for the fast intel lookup; false and `error` on failure.
inline bool LocateIntel(const Image& img, IntelLocations& out, std::string& error) {
    uint8_t* f = FindOne(img, "fleet intel lookup", kIntelLookup, error);
    if (!f)
        return false;
    out.lookup = f;
    out.selfObject = static_cast<size_t>(Disp32(f + 24));
    out.selfId = f[39];
    out.selfRelation = RelTarget(f + 45, f + 49);
    out.relData = static_cast<size_t>(Disp32(f + 54));
    out.relCount = static_cast<size_t>(Disp32(f + 61));
    out.relObject = f[99];
    out.defaultRelation = reinterpret_cast<uint8_t**>(RelTarget(f + 104, f + 108));
    out.relVirtual = f[116];
    out.relFlags = f[124];
    out.relSharedBit = f[128];
    out.countryDb = reinterpret_cast<uint8_t**>(RelTarget(f + 136, f + 140));
    out.countryId = f[178];
    out.nullCountry = reinterpret_cast<uint8_t**>(RelTarget(f + 184, f + 188));
    out.ownerIntel = static_cast<size_t>(Disp32(f + 191));
    out.hashFind = RelTarget(f + 198, f + 202);
    out.noOwnIntel = static_cast<size_t>(Disp32(f + 206));
    out.ownIntelExpired = RelTarget(f + 217, f + 221);
    out.sysCount = static_cast<size_t>(Disp32(f + 228));
    out.sysData = static_cast<size_t>(Disp32(f + 235));
    out.sysKey = f[258];
    out.subCount = f[302];
    out.subData = f[309];
    out.subValue = f[339];
    if (out.relSharedBit > 31 || f[344] != out.subValue) { // cmovl reads the same field as the cmp
        error = "fleet intel lookup: unexpected operands";
        return false;
    }

    uint8_t* call = FindOne(img, "fleet automation's search call", kSearchCall, error);
    if (!call)
        return false;
    out.search = RelTarget(call + 36, call + 40);
    if (!MatchAt(out.search, Parse(kSearchPrologue))) {
        error = "fleet automation's search: unexpected prologue";
        return false;
    }
    return true;
}

// --- Combat participants map (skip_empty_combat_entries) ------------------------------------

// CGameState::MicroUpdate's per-tick map of fleet id -> SCombatParticipants (re/simulation_speed.md).
struct CombatLocations {
    uint8_t* insert = nullptr; // the map's insert: (unused, {entry, inserted} out, hash, id*, value*) (hooked)
    int32_t* count = nullptr;  // the static map's entry count (MicroUpdate empties the map each tick)
    // SCombatParticipants: 7 arrays 0x18 bytes apart, count at +countFirst + 0x18 * i; a 16-bit
    // field at +tail. Read from MicroUpdate's copy of an entry.
    size_t countFirst = 0, countLast = 0, tail = 0;
};

// MicroUpdate, first fleet loop: the end of the fleet id's FNV hash, then the insert of the fleet's
// combat participants (+38 call), then the test of the result's "inserted" flag.
constexpr char kCombatInsertCall[] =
    "41 C1 E8 18 ?? 33 C0 ?? 69 C0 93 01 00 01 48 8D 44 24 ?? 48 89 44 24 20 4C 8D 8D ?? ?? ?? ?? "
    "48 8D 95 ?? ?? ?? ?? E8 ?? ?? ?? ?? 80 BD ?? ?? ?? ?? 00 75";

// The insert's prologue: its first 15 bytes (three `mov [rsp+N], reg`) are moved by the hook.
constexpr char kCombatInsertPrologue[] =
    "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 41 56 41 57 48 8D AC 24 ?? ?? ?? ?? "
    "48 81 EC ?? ?? ?? ?? 48 8B F2 4D 63 F8 48 63 15";

constexpr size_t kCombatInsertStolenBytes = 15;

// MicroUpdate, second fleet loop: the copy of a found entry. The first array's count and data
// (+33, +37); the last array's count and data (+3, +10) and the 16-bit field (+31).
constexpr char kCombatCopyFirst[] =
    "48 85 FF 0F 84 ?? ?? ?? ?? 4C 89 AD ?? ?? ?? ?? 48 89 B5 ?? ?? ?? ?? 48 89 B5 ?? ?? ?? ?? "
    "44 8B 4F ?? 4C 8B 47 ?? 33 D2";

constexpr char kCombatCopyLast[] =
    "44 8B 8F ?? ?? ?? ?? 4C 8B 87 ?? ?? ?? ?? 33 D2 48 8D 8D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "0F B7 87 ?? ?? ?? ?? 66 89 85";

// Fills `out` with MicroUpdate's combat participants map insert and the entry layout.
inline bool LocateCombat(const Image& img, CombatLocations& out, std::string& error) {
    uint8_t* call = FindOne(img, "combat participants insert call", kCombatInsertCall, error);
    if (!call)
        return false;
    out.insert = RelTarget(call + 39, call + 43);
    if (!MatchAt(out.insert, Parse(kCombatInsertPrologue))) {
        error = "combat participants insert: unexpected prologue";
        return false;
    }
    // The prologue loads the hash mask (+41 movsxd rdx, [rip+X]); the count is the int before it.
    out.count = reinterpret_cast<int32_t*>(RelTarget(out.insert + 44, out.insert + 48) - 4);
    uint8_t* first = FindOne(img, "combat participants copy (first array)", kCombatCopyFirst, error);
    if (!first)
        return false;
    uint8_t* last = FindOne(img, "combat participants copy (last array)", kCombatCopyLast, error);
    if (!last)
        return false;
    // Both copies are in the second loop, after the insert, in this order.
    if (first < call || first - call > 0x1000 || last < first || last - first > 0x200) {
        error = "combat participants copy: not where expected in MicroUpdate";
        return false;
    }
    size_t firstData = first[37], lastData = static_cast<size_t>(Disp32(last + 10));
    out.countFirst = first[33];
    out.countLast = static_cast<size_t>(Disp32(last + 3));
    out.tail = static_cast<size_t>(Disp32(last + 31));
    // Arrays: data pointer then count 0xc further; 7 of them 0x18 apart; the 16-bit field after.
    if (out.countFirst != firstData + 0xc || out.countLast != lastData + 0xc ||
        out.countLast != out.countFirst + 6 * 0x18 || out.tail != out.countLast + 4) {
        error = "combat participants: unexpected entry layout";
        return false;
    }
    return true;
}

// --- AI megastructure placement (mega_afford_cache) -----------------------------------------

// The AI's megastructure placement (re/simulation_speed.md): FindBestPositionForMegaStructure
// scores every reachable system, and each score's CanQueue calls CanAfford(country), which
// doesn't depend on the system.
struct MegaAffordLocations {
    uint8_t* canAfford = nullptr; // CMegaStructureType::CanAfford(type, country, CString* why) (hooked)
    uint8_t* findBest = nullptr;  // CAIInteriorMinister::FindBestPositionForMegaStructure (hooked)
};

// CMegaStructureType::CanQueue's call of CanAfford (+23), unless told to skip the cost:
//   cmp byte [rsp+X],0 / jnz / mov r8,rbp (why) / mov rdx,rbx (country) / mov rcx,rsi (type) / call
constexpr char kCanAffordCall[] =
    "80 BC 24 ?? ?? ?? ?? 00 0F 85 ?? ?? ?? ?? 4C 8B C5 48 8B D3 48 8B CE E8 ?? ?? ?? ?? 84 C0 0F 85";

// CanAfford: its first 15 bytes (push rbp / sub rsp,70h / lea rbp / mov [rbp+60h],rbx) are taken.
constexpr char kCanAffordPrologue[] =
    "40 55 48 83 EC 70 48 8D 6C 24 20 48 89 5D 60 48 89 75 68 48 89 7D 70 49 8B F0 48 8B DA 4C 8B C1 48 8B 05";

constexpr size_t kCanAffordStolenBytes = 15;

// FindBestPositionForMegaStructure: the prologue (15 bytes of spills taken), CollectReachableSystem,
// then the inlined CCrudeRandom seeding.
constexpr char kFindBestPosition[] =
    "48 89 5C 24 20 4C 89 44 24 18 48 89 4C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 ?? ?? ?? ?? "
    "48 81 EC ?? ?? ?? ?? 4D 8B F9 48 8B F2 4C 8B F1 49 8B D1 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 90 45 33 E4 "
    "44 89 A5 ?? ?? ?? ?? 69 85 ?? ?? ?? ?? B3 85 D6 4A";

constexpr size_t kFindBestPositionStolenBytes = 15;

inline bool LocateMegaAfford(const Image& img, MegaAffordLocations& out, std::string& error) {
    uint8_t* call = FindOne(img, "megastructure CanAfford call", kCanAffordCall, error);
    if (!call)
        return false;
    out.canAfford = RelTarget(call + 24, call + 28);
    if (!MatchAt(out.canAfford, Parse(kCanAffordPrologue))) {
        error = "megastructure CanAfford: unexpected prologue";
        return false;
    }
    out.findBest = FindOne(img, "FindBestPositionForMegaStructure", kFindBestPosition, error);
    return out.findBest != nullptr;
}

// --- AI fleet assignment distances (ai_distance_cache) --------------------------------------

// CAIMilitaryMinister::TryAssignMilitaryFleetsToGroup sorts the available fleets by their distance
// to the target, and the sort's comparator calls CGalacticMapCache::GetDistance for both fleets: a
// bypass-aware A* search per call (re/late_game_461.md section 2).
struct AiDistanceLocations {
    uint8_t* getDistance = nullptr;   // CGalacticMapCache::GetDistance(out, country, from, to) (hooked)
    uint8_t* insertionCall = nullptr; // the call of the sort's insertion-sort instance (redirected)
    uint8_t* stableCall = nullptr;    // the call of its stable-sort instance (redirected)
    uint8_t* insertionSort = nullptr; // _Insertion_sort_unchecked(first, last, pred*)
    uint8_t* stableSort = nullptr;    // _Stable_sort_unchecked(first, last, count, buffer, size, pred*)
};

// GetDistance: the prologue (its first 15 bytes, three spills, are taken), the map cache's flag,
// both systems' validity calls and "same system: 0". Matches once in every Windows build 4.5.2-4.6.1.
constexpr char kGetDistance[] =
    "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 40 83 3D ?? ?? ?? ?? 00 49 8B F9 49 8B F0 "
    "48 8B EA 48 8B D9 0F 84 ?? ?? ?? ?? 49 8B 00 49 8B C8 FF 50 08 84 C0 0F 84 ?? ?? ?? ?? 48 8B 07 48 8B CF "
    "FF 50 08 84 C0 74 ?? 48 3B F7 75 ?? 48 C7 03 00 00 00 00";

constexpr size_t kGetDistanceStolenBytes = 15;

// TryAssignMilitaryFleetsToGroup's sort of the fleet array: up to 32 fleets an insertion sort (+44),
// else a temporary buffer and a stable sort (+122), both with the comparator lambda.
constexpr char kFleetDistanceSort[] =
    "4D 8B 77 08 48 8D 44 24 ?? 48 89 44 24 ?? 4C 89 6C 24 ?? 49 63 7F 14 49 8D 2C FE 48 83 FF 20 7F ?? "
    "4C 8D 44 24 ?? 48 8B D5 49 8B CE E8 ?? ?? ?? ?? EB ?? 48 8B C7 48 99 48 2B C2 48 D1 F8 48 8B D7 48 2B D0 "
    "48 8D 8C 24 ?? ?? ?? ?? E8 ?? ?? ?? ?? 90 48 8D 44 24 ?? 48 89 44 24 28 48 8B 84 24 ?? ?? ?? ?? "
    "48 89 44 24 20 4C 8B 8C 24 ?? ?? ?? ?? 4C 8B C7 48 8B D5 49 8B CE E8 ?? ?? ?? ??";

inline bool LocateAiDistance(const Image& img, AiDistanceLocations& out, std::string& error) {
    out.getDistance = FindOne(img, "CGalacticMapCache::GetDistance", kGetDistance, error);
    if (!out.getDistance)
        return false;
    uint8_t* p = FindOne(img, "the AI's fleet distance sort", kFleetDistanceSort, error);
    if (!p)
        return false;
    out.insertionCall = p + 44;
    out.stableCall = p + 122;
    out.insertionSort = RelTarget(p + 45, p + 49);
    out.stableSort = RelTarget(p + 123, p + 127);
    // The insertion sort calls the comparator, and the comparator calls GetDistance: that is what
    // ties this sort to the distances.
    for (const uint8_t* q = out.insertionSort; q + 5 <= out.insertionSort + 0xC0; ++q) {
        if (*q != 0xE8)
            continue;
        const uint8_t* lambda = RelTarget(q + 1, q + 5);
        if (CallsWithin(img, lambda, 0x180, out.getDistance))
            return true;
    }
    error = "the AI's fleet distance sort: its comparator doesn't call GetDistance";
    return false;
}

// --- Ship modifier lookups (fast_ship_modifiers) ---------------------------------------------

// CShipSize::GetModifierValue(size, out, modifier, type): two linear searches of the modifier's
// type array (re/late_game_461.md section 3). The pattern is the whole function, with only its three
// GetModifierType calls and the modifier type table's global left open, so a match is exactly the
// code fast_ship_modifiers reproduces: types `int`s at +0x10, count +0x1C, values at +0x38 in 16-byte
// entries; type records 0xB0 bytes with flag bit 5 at +0xA8 (clamp to 0..100000). Identical in every
// Windows build 4.5.2-4.6.1.
struct ShipModifierLocations {
    uint8_t* getValue = nullptr;     // CShipSize::GetModifierValue (hooked)
    uint8_t* getType = nullptr;      // CShipSize::GetModifierType(size, type)
    uint8_t** typeTable = nullptr;   // the modifier type records (a pointer, read at each call)
};

constexpr char kShipModifierValue[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 54 41 56 41 57 48 83 EC 20 41 8B "
    "70 1C 33 DB 4C 8B 3D ?? ?? ?? ?? 49 8B E8 4C 8B F2 4C 8B D1 8B C3 41 BC A0 86 01 00 85 F6 7E 13 "
    "49 8B 50 10 48 63 C8 44 39 0C 8A 74 38 FF C0 3B C6 7C F1 41 8B D1 49 8B CA E8 ?? ?? ?? ?? 8B D0 "
    "48 8B FB 85 F6 0F 8E A4 00 00 00 4C 8B 45 10 8B C3 48 63 C8 41 39 14 88 74 5C FF C0 3B C6 7C F1 "
    "E9 8A 00 00 00 49 8B 78 38 48 03 C9 49 63 C1 48 8B 3C CF 48 69 C8 B0 00 00 00 42 8B 84 39 A8 00 "
    "00 00 C1 E8 05 A8 01 74 1E 48 85 FF 79 12 41 8B D1 49 8B CA 48 8B FB E8 ?? ?? ?? ?? 8B D0 EB AB "
    "49 3B FC 49 0F 4F FC 41 8B D1 49 8B CA E8 ?? ?? ?? ?? 8B D0 EB 95 48 8B 45 38 48 03 C9 48 8B 04 "
    "C8 48 63 CA 48 69 D1 B0 00 00 00 42 8B 8C 3A A8 00 00 00 C1 E9 05 F6 C1 01 74 11 48 85 C0 78 0F "
    "49 3B C4 48 8B D8 49 0F 4F DC EB 03 48 8B D8 48 8B 6C 24 48 48 8D 04 3B 48 8B 5C 24 40 48 8B 74 "
    "24 50 48 8B 7C 24 58 49 89 06 49 8B C6 48 83 C4 20 41 5F 41 5E 41 5C C3";

constexpr size_t kShipModifierValueStolenBytes = 20; // four register spills

inline bool LocateShipModifiers(const Image& img, ShipModifierLocations& out, std::string& error) {
    uint8_t* f = FindOne(img, "CShipSize::GetModifierValue", kShipModifierValue, error);
    if (!f)
        return false;
    out.getValue = f;
    out.typeTable = reinterpret_cast<uint8_t**>(RelTarget(f + 0x27, f + 0x2B));
    out.getType = RelTarget(f + 0x5A, f + 0x5E);
    if (RelTarget(f + 0xB8, f + 0xBC) != out.getType || RelTarget(f + 0xCE, f + 0xD2) != out.getType) {
        error = "CShipSize::GetModifierValue: its three GetModifierType calls differ";
        return false;
    }
    return true;
}

// --- Faction approval (fast_faction_approval) -----------------------------------------------

// CPopFactionDemandType::CalcApprovalEffect(demand, int64* out, CPopFaction*), 4.6.0 and later
// (re/script_profile_461.md section 1). After IsFulfilled it takes one of two branches, the same
// code with the demand's approval and the modifier type differing: scale the approval by 0.01, find
// the faction's country (TPdxRef lookup, the null country if there is none), copy the country's and
// the faction's modifiers into a new two-element array and call the multiplier function on it.
// kFactionApproval runs from the start through the first branch's multiplier call; kFactionApprovalElse
// is the second branch, where the first's jz goes. The offsets, globals and call targets are left
// open and read from both, which must agree. kFactionMultiplier is the whole multiplier function,
// with only the modifier type table's global open: types `int`s at +0x10, count +0x1C, values at
// +0x38 in 16-byte entries, type records 0xB0 bytes with the floor at +0xA0 and the clamp flag (bit 5)
// at +0xA8. 4.5.x computes approval differently and has none of these.
struct FactionApprovalLocations {
    uint8_t* calcApproval = nullptr; // CPopFactionDemandType::CalcApprovalEffect (hooked)
    uint8_t* isFulfilled = nullptr;  // CPopFactionDemandType::IsFulfilled(demand, faction) -> bool
    uint8_t* multiplier = nullptr;   // the modifier multiplier function (only checked)
    uint8_t** countryDb = nullptr;   // TPdxRef<CCountry>::_pDatabase
    uint8_t** nullCountry = nullptr; // the country used when the faction has none
    uint8_t** typeTable = nullptr;   // the modifier type records (a pointer, read at each call)
    uint32_t approval[2] = {};       // demand: the approval when fulfilled, and when not
    int32_t type[2] = {};            // the modifier type for each case
    uint32_t factionCountry = 0;     // faction: its country's id
    uint32_t countryId = 0;          // country: its own id
    uint32_t countryModifier = 0;    // country: its CModifier
    uint32_t factionModifier = 0;    // faction: its CModifier
};

constexpr char kFactionApproval[] =
    "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 41 56 41 57 48 8D AC 24 40 FF FF FF 48 81 EC C0 "
    "01 00 00 49 8B D8 4C 8B FA 48 8B F9 49 8B D0 E8 ?? ?? ?? ?? 48 B9 66 E6 09 6A 01 00 00 00 84 C0 "
    "B8 33 F3 04 B5 0F 84 ?? ?? ?? ?? 4C 8B 8F ?? ?? ?? ?? 49 03 C1 48 3B C1 77 24 49 69 C9 E8 03 00 "
    "00 48 B8 09 E1 D1 C6 11 6B F1 29 48 F7 E9 48 C1 FA 0E 48 8B C2 48 C1 E8 3F 48 03 D0 EB 5E 41 BA "
    "E8 03 00 00 45 8B C2 4D 3B CA 4D 0F 4F C1 4D 0F 4C D1 49 B9 09 E1 D1 C6 11 6B F1 29 49 8B C1 49 "
    "F7 E8 48 8B CA 48 C1 F9 0E 48 8B C1 48 C1 E8 3F 48 03 C8 48 69 C1 A0 86 01 00 4C 2B C0 4D 0F AF "
    "C2 49 0F AF CA 49 8B C1 49 F7 E8 48 C1 FA 0E 48 8B C2 48 C1 E8 3F 48 03 D0 48 03 D1 48 89 95 F8 "
    "00 00 00 8B 43 ?? 4C 8B 05 ?? ?? ?? ?? 4D 85 C0 74 26 8B C8 81 E1 FF FF FF 00 41 3B 48 20 73 18 "
    "8B D1 48 03 D2 49 8B 48 18 48 8B 54 D1 08 48 85 D2 74 05 39 42 ?? 74 07 48 8B 15 ?? ?? ?? ?? 48 "
    "81 C2 ?? ?? ?? ?? 48 8D 4C 24 50 E8 ?? ?? ?? ?? 90 48 8D 93 ?? ?? ?? ?? 48 8D 4D 08 E8 ?? ?? ?? "
    "?? 90 48 8D 3D ?? ?? ?? ?? 48 89 7C 24 30 33 DB 48 89 5C 24 38 48 89 5C 24 40 44 8D 4B 02 4C 8D "
    "44 24 50 33 D2 48 8D 4C 24 30 E8 ?? ?? ?? ?? 41 B9 ?? ?? ?? ?? 4C 8D 44 24 30 48 8D 95 F8 00 00 "
    "00 48 8D 4C 24 48 E8 ?? ?? ?? ??";

constexpr char kFactionApprovalElse[] =
    "48 8B 97 ?? ?? ?? ?? 48 03 C2 48 3B C1 77 24 48 69 CA E8 03 00 00 48 B8 09 E1 D1 C6 11 6B F1 29 "
    "48 F7 E9 48 C1 FA 0E 48 8B C2 48 C1 E8 3F 48 03 D0 EB 5E 41 BA E8 03 00 00 45 8B C2 49 3B D2 4C "
    "0F 4F C2 4C 0F 4C D2 49 B9 09 E1 D1 C6 11 6B F1 29 49 8B C1 49 F7 E8 48 8B CA 48 C1 F9 0E 48 8B "
    "C1 48 C1 E8 3F 48 03 C8 48 69 C1 A0 86 01 00 4C 2B C0 4D 0F AF C2 49 0F AF CA 49 8B C1 49 F7 E8 "
    "48 C1 FA 0E 48 8B C2 48 C1 E8 3F 48 03 D0 48 03 D1 48 89 95 F8 00 00 00 8B 43 ?? 4C 8B 05 ?? ?? "
    "?? ?? 4D 85 C0 74 26 8B C8 81 E1 FF FF FF 00 41 3B 48 20 73 18 8B D1 48 03 D2 49 8B 48 18 48 8B "
    "54 D1 08 48 85 D2 74 05 39 42 ?? 74 07 48 8B 15 ?? ?? ?? ?? 48 81 C2 ?? ?? ?? ?? 48 8D 4C 24 50 "
    "E8 ?? ?? ?? ?? 90 48 8D 93 ?? ?? ?? ?? 48 8D 4D 08 E8 ?? ?? ?? ?? 90 48 8D 3D ?? ?? ?? ?? 48 89 "
    "7C 24 30 33 DB 48 89 5C 24 38 48 89 5C 24 40 44 8D 4B 02 4C 8D 44 24 50 33 D2 48 8D 4C 24 30 E8 "
    "?? ?? ?? ?? 41 B9 ?? ?? ?? ?? 4C 8D 44 24 30 48 8D 95 F8 00 00 00 48 8D 4C 24 48 E8 ?? ?? ?? ??";

constexpr char kFactionMultiplier[] =
    "40 53 56 41 54 41 57 49 63 D9 4C 8B E2 4C 8B F9 81 FB FF FF FF 7F 7C 12 BE A0 86 01 00 48 8B C1 "
    "48 89 31 41 5F 41 5C 5E 5B C3 4D 8B 48 08 49 63 40 14 48 89 6C 24 28 48 69 E8 B8 00 00 00 48 89 "
    "7C 24 30 33 FF 49 03 E9 8B D7 8B CF 4C 3B CD 0F 84 7E 00 00 00 4C 89 6C 24 38 BE A0 86 01 00 4C "
    "69 EB B0 00 00 00 4C 89 74 24 40 4C 03 2D ?? ?? ?? ?? 4D 8B B5 A0 00 00 00 0F 1F 80 00 00 00 00 "
    "45 8B 51 1C 49 3B D6 49 8B C6 48 0F 4F C2 48 8B D0 8B C7 45 85 D2 7E 1C 4D 8B 59 10 0F 1F 40 00 "
    "4C 63 C0 43 39 1C 83 0F 84 94 00 00 00 FF C0 41 3B C2 7C EC 48 8B C7 48 03 C8 49 81 C1 B8 00 00 "
    "00 4C 3B CD 75 BA 4C 8B 74 24 40 48 8B F9 4C 8B 6C 24 38 48 8B 6C 24 28 48 8D 8F A0 86 01 00 48 "
    "8B 7C 24 30 48 3B D1 41 B8 33 F3 04 B5 49 B9 66 E6 09 6A 01 00 00 00 48 0F 4F CA 49 8B 14 24 4A "
    "8D 04 02 49 3B C1 77 6B 4A 8D 04 01 49 3B C1 77 62 48 0F AF D1 48 B8 09 E1 D1 C6 11 6B F1 29 48 "
    "F7 EA 48 C1 FA 0E 48 8B C2 48 C1 E8 3F 48 03 D0 49 8B C7 49 89 14 24 49 89 0F 41 5F 41 5C 5E 5B "
    "C3 41 8B 85 A8 00 00 00 4D 03 C0 C1 E8 05 A8 01 49 8B 41 38 4A 8B 04 C0 0F 84 59 FF FF FF 48 85 "
    "C0 0F 88 4D FF FF FF 48 3B C6 48 0F 4F C6 E9 44 FF FF FF 48 3B CA 49 BB 09 E1 D1 C6 11 6B F1 29 "
    "4C 8B C9 4C 8B D1 4C 0F 4C CA 4C 0F 4F D2 49 8B C3 49 F7 E9 4C 8B C2 49 C1 F8 0E 49 8B C0 48 C1 "
    "E8 3F 4C 03 C0 49 69 C0 A0 86 01 00 4D 0F AF C2 4C 2B C8 49 8B C3 4D 0F AF CA 49 F7 E9 48 C1 FA "
    "0E 48 8B C2 48 C1 E8 3F 48 03 D0 49 8B C7 49 03 D0 49 89 14 24 49 89 0F 41 5F 41 5C 5E 5B C3";

constexpr size_t kFactionApprovalStolenBytes = 20; // three register spills, push rbp, r14, r15

// Where the two branches keep the same things: the second starts 0x1E6 bytes before the first's
// offsets would put them, so each is given for both.
struct FactionBranchOffsets {
    size_t approval, factionCountry, countryDb, countryId, nullCountry, countryModifier, copy1, factionModifier,
        copy2, type, multiplier;
};
constexpr FactionBranchOffsets kFactionBranch[2] = {
    {0x4E, 0xE5, 0xE9, 0x115, 0x11B, 0x122, 0x12C, 0x134, 0x13D, 0x171, 0x187},
    {0x03, 0x9A, 0x9E, 0xCA, 0xD0, 0xD7, 0xE1, 0xE9, 0xF2, 0x126, 0x13C},
};

inline bool LocateFactionApproval(const Image& img, FactionApprovalLocations& out, std::string& error) {
    uint8_t* f = FindOne(img, "CPopFactionDemandType::CalcApprovalEffect", kFactionApproval, error);
    if (!f)
        return false;
    auto inCode = [&](const uint8_t* p, size_t n) {
        for (const auto& s : img.code)
            if (p >= s.begin && p < s.end && n <= static_cast<size_t>(s.end - p))
                return true;
        return false;
    };
    uint8_t* branch[2] = {f, RelTarget(f + 0x47, f + 0x4B)};
    const Pattern elsePattern = Parse(kFactionApprovalElse);
    if (!inCode(branch[1], elsePattern.size()) || !MatchAt(branch[1], elsePattern)) {
        error = "CPopFactionDemandType::CalcApprovalEffect: its unfulfilled branch is not where its jz goes";
        return false;
    }
    auto u32 = [](const uint8_t* p) { return *reinterpret_cast<const uint32_t*>(p); };
    const uint8_t* copy = nullptr;
    for (int i = 0; i < 2; ++i) {
        const uint8_t* b = branch[i];
        const FactionBranchOffsets& o = kFactionBranch[i];
        auto rel = [&](size_t at) { return RelTarget(b + at, b + at + 4); };
        out.approval[i] = u32(b + o.approval);
        out.type[i] = static_cast<int32_t>(u32(b + o.type));
        const uint32_t factionCountry = b[o.factionCountry], countryId = b[o.countryId];
        const uint32_t countryModifier = u32(b + o.countryModifier), factionModifier = u32(b + o.factionModifier);
        auto** countryDb = reinterpret_cast<uint8_t**>(rel(o.countryDb));
        auto** nullCountry = reinterpret_cast<uint8_t**>(rel(o.nullCountry));
        uint8_t* multiplier = rel(o.multiplier);
        if (rel(o.copy1) != rel(o.copy2) || (copy && rel(o.copy1) != copy) ||
            (i == 1 && (factionCountry != out.factionCountry || countryId != out.countryId ||
                        countryModifier != out.countryModifier || factionModifier != out.factionModifier ||
                        countryDb != out.countryDb || nullCountry != out.nullCountry || multiplier != out.multiplier))) {
            error = "CPopFactionDemandType::CalcApprovalEffect: its two branches differ";
            return false;
        }
        copy = rel(o.copy1);
        out.factionCountry = factionCountry;
        out.countryId = countryId;
        out.countryModifier = countryModifier;
        out.factionModifier = factionModifier;
        out.countryDb = countryDb;
        out.nullCountry = nullCountry;
        out.multiplier = multiplier;
    }
    out.calcApproval = f;
    out.isFulfilled = RelTarget(f + 0x30, f + 0x34);
    const Pattern multiplierPattern = Parse(kFactionMultiplier);
    if (!inCode(out.multiplier, multiplierPattern.size()) || !MatchAt(out.multiplier, multiplierPattern)) {
        error = "CPopFactionDemandType::CalcApprovalEffect: its multiplier function is not the one reproduced";
        return false;
    }
    out.typeTable = reinterpret_cast<uint8_t**>(RelTarget(out.multiplier + 0x6E, out.multiplier + 0x72));
    // The ship modifier lookups read the same type table: a second witness for the global.
    ShipModifierLocations ship;
    std::string shipError;
    if (LocateShipModifiers(img, ship, shipError) && ship.typeTable != out.typeTable) {
        error = "CPopFactionDemandType::CalcApprovalEffect: its modifier type table is not the ship lookups'";
        return false;
    }
    return true;
}

// --- Token strings (fast_token_rebuild) -----------------------------------------------------

// The token strings' table: CStaticLexer::RebuildLookup and what it uses (re/load_time.md).
struct LexerLocations {
    uint8_t* rebuild = nullptr;       // CStaticLexer::RebuildLookup() (hooked)
    uint8_t* instance = nullptr;      // returns the lexer
    uint8_t* setSize = nullptr;       // CPdxArray<CString>::SetSizeAndEmplace(array, size)
    uint8_t* assign = nullptr;        // CString::assign(string, text, length)
    size_t array = 0;                 // lexer: the table, a CPdxArray<CString>
    size_t data = 0, count = 0;       // lexer: the table's strings and size
    size_t wanted = 0;                // lexer: how many there should be
    size_t dynData = 0, dynCount = 0; // lexer: the dynamic tokens (CToken*), in id order
    size_t tokenName = 0;             // CToken: char*; its id is the int at +0
};

// CStaticLexer::RebuildLookup, from its start through the loop over the dynamic tokens:
//   +19 call instance / +32 data / +36 count / clear every string / +99 wanted / +106 array /
//   +108 call SetSizeAndEmplace / static tokens, +173 call assign / +199 dynamic count /
//   +211 dynamic data / +226 the token's name / +236 its id / +252 call assign
// Its first 14 bytes (spills, push rsi, rdi, r14) are taken.
constexpr char kRebuildLookup[] =
    "48 89 5C 24 18 48 89 6C 24 20 56 57 41 56 48 83 EC 20 E8 ?? ?? ?? ?? 45 33 F6 48 8B F8 48 8B 50 ?? 48 63 48 ?? "
    "4C 8D 0C 49 49 C1 E1 04 4C 03 CA 49 3B D1 74 ?? 66 66 66 0F 1F 84 00 00 00 00 00 4C 8B C2 48 83 C2 30 "
    "49 83 78 28 10 49 8D 40 10 72 03 48 8B 00 4D 89 70 20 44 88 30 49 3B D1 75 ?? 8B 97 ?? ?? ?? ?? 48 8D 4F ?? "
    "E8 ?? ?? ?? ?? 49 8B F6 E8 ?? ?? ?? ?? 48 8B 5C 30 10 E8 ?? ?? ?? ?? 49 C7 C0 FF FF FF FF 0F 1F 80 00 00 00 00 "
    "49 FF C0 46 38 34 03 75 F7 48 63 04 30 48 8B D3 48 8D 0C 40 48 C1 E1 04 48 03 4F ?? E8 ?? ?? ?? ?? "
    "48 81 C6 20 01 00 00 48 81 FE ?? ?? ?? ?? 7C ?? 41 8B F6 44 39 77 ?? 7E ?? 49 8B DE 0F 1F 00 48 8B 47 ?? "
    "49 C7 C0 FF FF FF FF 48 8B 0C 03 48 8B 51 ?? 49 FF C0 46 38 34 02 75 F7 48 63 01 48 8D 0C 40 48 C1 E1 04 "
    "48 03 4F ?? E8 ?? ?? ?? ??";

constexpr size_t kRebuildLookupStolenBytes = 14;

inline bool LocateLexer(const Image& img, LexerLocations& out, std::string& error) {
    uint8_t* p = FindOne(img, "CStaticLexer::RebuildLookup", kRebuildLookup, error);
    if (!p)
        return false;
    out.rebuild = p;
    out.instance = RelTarget(p + 19, p + 23);
    out.data = p[32];
    out.count = p[36];
    out.wanted = static_cast<size_t>(Disp32(p + 99));
    out.array = p[106];
    out.setSize = RelTarget(p + 108, p + 112);
    out.assign = RelTarget(p + 173, p + 177);
    out.dynCount = p[199];
    out.dynData = p[211];
    out.tokenName = p[226];
    // Both assigns are one function, and every use of the table is the same field.
    if (RelTarget(p + 252, p + 256) != out.assign || p[171] != out.data || p[250] != out.data) {
        error = "CStaticLexer::RebuildLookup: the calls or fields don't agree";
        return false;
    }
    return true;
}

// --- Modifier documentation (skip_modifier_docs) --------------------------------------------

// CModifier::LogDefinitions: only builds the text of modifiers.log and logs it.
struct ModifierDocsLocations {
    uint8_t* logDefinitions = nullptr;
};

// CModifier::LogDefinitions: the prologue (15 bytes of spills taken), then the first appends to
// its text; +92 is the lea of the first one, the documentation's heading.
constexpr char kLogDefinitions[] =
    "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 41 54 41 55 41 56 41 57 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? "
    "45 33 ED 41 8B F5 44 89 AD ?? ?? ?? ?? 44 89 6C 24 ?? 0F 57 C0 F3 0F 7F 44 24 ?? 66 0F 6F 05 ?? ?? ?? ?? "
    "F3 0F 7F 44 24 ?? 44 88 6C 24 ?? 45 8D 45 ?? 48 8D 15 ?? ?? ?? ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ??";

constexpr size_t kLogDefinitionsStolenBytes = 15;

constexpr char kLogDefinitionsHeading[] = "\n == MODIFIER DOCUMENTATION ==";

inline bool LocateModifierDocs(const Image& img, ModifierDocsLocations& out, std::string& error) {
    uint8_t* p = FindOne(img, "CModifier::LogDefinitions", kLogDefinitions, error);
    if (!p)
        return false;
    const uint8_t* heading = RelTarget(p + 92, p + 96);
    size_t n = sizeof(kLogDefinitionsHeading) - 1;
    bool found = false;
    for (const Section& section : img.data) {
        if (heading >= section.begin && heading + n <= section.end)
            found = memcmp(heading, kLogDefinitionsHeading, n) == 0;
    }
    if (!found) {
        error = "CModifier::LogDefinitions: its first text isn't the documentation's heading";
        return false;
    }
    out.logDefinitions = p;
    return true;
}

// --- Deferred references (fast_deferred_unregister) -----------------------------------------

// The list of references the game resolves once all databases are loaded (re/load_time.md).
struct DeferredRefLocations {
    uint8_t* registerRef =
        nullptr; // Register_Internal(resolver, owner, ...): the only code that adds to the list (hooked)
    uint8_t* unregister =
        nullptr; // Unregister(resolver, owner): removes the owner's entries; scans the whole list (hooked)
    size_t data = 0, count = 0; // resolver: the list and its size
    size_t entrySize = 0;       // the list's entries
    size_t owner = 0;           // entry: the owner
};

// CGlobalDeferredDatabaseObjectResolver::Register_Internal, from its prologue (15 bytes of spills
// taken) to the read of its first string.
constexpr char kDeferredRegister[] =
    "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 41 56 41 57 48 8D 6C 24 C1 48 81 EC E0 00 00 00 49 8B F1 4C 8B F2 48 8B F9 45 33 FF "
    "44 89 7C 24 20 4C 89 7D 87 4C 89 7D 8F 66 0F 6F 05 ?? ?? ?? ?? 66 0F 7F 45 9F 44 88 7D 8F 44 89 7D AF 4C 89 7D B7 4C 89 7D BF "
    "66 0F 7F 45 CF 44 88 7D BF 4C 89 7D DF 4C 89 7D 1F 49 8D 50 10 48 83 7A 18 10";

constexpr size_t kDeferredRegisterStolenBytes = 15;

// CGlobalDeferredDatabaseObjectResolver::Unregister, from its prologue (14 bytes taken) to the
// comparison of each entry's owner: +64 count, +81 entry size, +115 data, +120 owner.
constexpr char kDeferredUnregister[] =
    "48 89 54 24 10 48 89 4C 24 08 53 55 56 57 41 54 41 55 41 56 41 57 48 83 EC 58 0F 29 74 24 40 48 8D 05 ?? ?? ?? ?? 48 89 44 24 20 "
    "45 33 C9 4C 89 4C 24 28 45 33 C0 4C 89 44 24 30 33 DB 44 8B 71 14 41 83 EE 01 0F 88 ?? ?? ?? ?? 49 63 C6 4C 69 F8 A8 00 00 00 "
    "49 8B EF 4C 89 BC 24 B8 00 00 00 4D 8D 51 FF F3 0F 10 35 ?? ?? ?? ?? 0F 1F 40 00 48 8B 41 08 4A 39 54 38 60";

constexpr size_t kDeferredUnregisterStolenBytes = 14;

inline bool LocateDeferredRefs(const Image& img, DeferredRefLocations& out, std::string& error) {
    out.registerRef = FindOne(img, "deferred reference Register_Internal", kDeferredRegister, error);
    if (!out.registerRef)
        return false;
    out.unregister = FindOne(img, "deferred reference Unregister", kDeferredUnregister, error);
    if (!out.unregister)
        return false;
    // Neighbours in the same source file.
    if (out.unregister < out.registerRef || out.unregister - out.registerRef > 0x1000) {
        error = "deferred references: Register_Internal and Unregister are not where expected";
        return false;
    }
    const uint8_t* p = out.unregister;
    out.count = p[64];
    out.entrySize = static_cast<size_t>(Disp32(p + 81));
    out.data = p[115];
    out.owner = p[120];
    return true;
}

// --- Logger linear newlines (fast_log_newlines) ---------------------------------------------

// The logger's line formatter converts every '\n' to "\r\n" with one std::string::replace each,
// which is quadratic in message length (e.g. CModifier::LogDefinitions' 4 MB modifiers.log).
struct LogNewlinesLocations {
    uint8_t* loop = nullptr;          // start of the newline loop (patched with a 5-byte rel32 jump)
    uint8_t* exit = nullptr;          // instruction right after the loop's closing jump
    uint8_t* stringReplace = nullptr; // CString::Replace(CString*, pos, count, ptr, len)
    uint8_t stringDisp = 0;           // disp8 in `lea rcx, [rsp + disp]` for the line's CString
};

// The newline loop in CLogger::FormatLine (0xA2 bytes): from `mov rbx, rdi; mov r13d, 1` to its
// backward jump. +0x25 is `jb exit`, +0x93 is the CString stack disp8, +0x94 is `call CString::Replace`.
constexpr char kLogNewlineLoop[] =
    "48 8B DF 41 BD 01 00 00 00 0F 1F 00 48 8D 7C 24 50 48 83 7C 24 68 10 48 0F 43 7C 24 50 48 8B 4C 24 60 49 3B CD "
    "72 7B 48 8D 41 FF 48 3B D8 77 72 48 8D 34 39 48 8D 0C 1F 4C 8B C6 4C 2B C1 BA 0A 00 00 00 E8 ?? ?? ?? ?? 48 85 C0 "
    "48 8B D8 74 52 80 38 0A 75 04 33 C9 EB 05 1B C9 41 0B CD 85 C9 74 0E 48 FF C3 4C 8B C6 4C 2B C3 48 8B CB EB CE "
    "48 2B DF 48 83 FB FF 74 29 48 C7 44 24 20 02 00 00 00 4C 8D 0D ?? ?? ?? ?? 4D 8B C5 48 8B D3 48 8D 4C 24 ?? "
    "E8 ?? ?? ?? ?? 48 83 C3 02 E9 6A FF FF FF";

inline bool LocateLogNewlines(const Image& img, LogNewlinesLocations& out, std::string& error) {
    uint8_t* p = FindOne(img, "logger newline loop", kLogNewlineLoop, error);
    if (!p)
        return false;
    constexpr size_t kLoopLen = 0xA2;
    if (p[0x25] != 0x72 || p + 0x27 + static_cast<int8_t>(p[0x26]) != p + kLoopLen) {
        error = "logger newline loop: exit branch does not match loop end";
        return false;
    }
    out.loop = p;
    out.exit = p + kLoopLen;
    out.stringDisp = p[0x93];
    out.stringReplace = RelTarget(p + 0x95, p + 0x99);
    return true;
}

// --- Army names (fast_army_names) ----------------------------------------------------------------
//
// CNameListManager::TakeRandomArmyName and TakeSequentialArmyName (4.6.1 Steam 50c900, 50cdb0) build a
// list of the hashes of the country's army names each time they name an army: for each owned army,
// CPersistentName::Serialize(&army->_Name, &tmp), strlen of the text, PMurHash32(0, text, len), then
// tmp is freed unless it is inline or its allocator kind is 1. The two calls are redirected to
// armynames::Append's text in a reused buffer, handed back as a kind-1 CString, which nobody frees.
// Steam 4.6.1: calls 50caaa and 50cfc7, Serialize 3eb130, SVariable::Serialize 3e7680.
struct ArmyNameLocations {
    uint8_t* serialize = nullptr;    // CPersistentName::Serialize(name, out)
    uint8_t* varSerialize = nullptr; // CPersistentName::SVariable::Serialize(var, out)
    uint8_t* sites[2] = {};          // the E8 calls of Serialize in the two loops
    armynames::Layout layout;
};

// The call in each loop:
//   +0 add rcx,imm32 (the army's name)  +7 lea rdx,[rbp+d8] (tmp)  +11 call Serialize
//   +16 lea rdx,[rax+10h]  cmp qword [rdx+18h],10h  jb  mov rdx,[rdx]   (the text)
constexpr char kArmyNameLoopCall[] =
    "48 81 C1 ?? ?? 00 00 48 8D 55 ?? E8 ?? ?? ?? ?? 48 8D 50 10 48 83 7A 18 10 72 03 48 8B 12";
// Then, after rax = -1 (6 or 7 bytes): strlen, and the hash call, Steam with xor ecx,ecx (seed 0) first;
// the GOG builds' hash has the seed folded in.
constexpr char kArmyNameLoopHash[] = "48 FF C0 80 3C 02 00 75 F7 44 8B C0";
// Then the hash is moved out of eax (2 or 3 bytes) and tmp freed: cap at d8+28h, kind at d8, buffer
// at d8+10h. Nothing else reads tmp.
//   cmp qword [rbp+d8+28h],10h  jb  cmp dword [rbp+d8],1  je  mov rcx,[rbp+d8+10h]  call free
constexpr char kArmyNameLoopFree[] = "48 83 7D ?? 10 72 0F 83 7D ?? 01 74 09 48 8B 4D ?? E8";

// CPersistentName::Serialize, through the start of its variable loop (4.5.2-4.6.1):
//   +27 lea rdx,[rcx+key+10h]  ... the out CString zeroed, kind 0, cap 0Fh ... strlen of the key, assign
//   +83 mov r15,[rdi+data]  +87 movsxd rdi,dword [rdi+size]  +8B shl rdi,6 (0x40 a variable)
constexpr char kNameSerialize[] =
    "48 89 5C 24 20 48 89 54 24 10 55 56 57 41 54 41 55 41 56 41 57 48 83 EC ?? 48 8B F2 48 8B F9 "
    "C7 44 24 20 00 00 00 00 48 8D 51 ?? 48 83 7A 18 10 72 03 48 8B 12 C7 06 00 00 00 00 "
    "48 C7 46 08 00 00 00 00 48 C7 46 10 00 00 00 00 48 C7 46 20 00 00 00 00 48 C7 46 28 0F 00 00 00 "
    "C6 46 10 00 49 C7 C0 FF FF FF FF 49 FF C0 42 80 3C 02 00 75 F6 48 8B CE E8 ?? ?? ?? ?? "
    "41 B9 01 00 00 00 44 89 4C 24 20 4C 8B 7F ?? 48 63 7F ?? 48 C1 E7 06 49 03 FF";
constexpr size_t kNameSerializeSize = 0x280;

// CPersistentName::SVariable::Serialize, through its first calls (4.5.2-4.6.1):
//   +2A mov rax,[rcx+value]  +2E lea rsi,[rcx+key]  test rax,rax  jz (no value)
//   +3B lea rdx,[rbp+..]  mov rcx,rax  +42 call CPersistentName::Serialize
//   +4A mov r8b,7  mov rdx,rsi  lea rcx,[rbp+..]  +54 call operator+(const CString&, char)
constexpr char kVariableSerialize[] =
    "48 89 5C 24 08 48 89 74 24 18 48 89 54 24 10 55 57 41 56 48 8D 6C 24 ?? 48 81 EC ?? ?? 00 00 "
    "48 8B FA 45 33 F6 44 89 74 24 20 48 8B 41 ?? 48 8D 71 ?? 48 85 C0 0F 84 ?? ?? 00 00 "
    "48 8D 55 ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B D8 41 B0 07 48 8B D6 48 8D 4D ?? E8";

inline bool LocateArmyNames(const Image& img, ArmyNameLocations& out, std::string& error) {
    ArmyNameLocations r;
    uint8_t* v = FindOne(img, "CPersistentName::SVariable::Serialize", kVariableSerialize, error);
    if (!v)
        return false;
    r.varSerialize = v;
    r.serialize = RelTarget(v + 0x43, v + 0x47);
    const Pattern namePattern = Parse(kNameSerialize);
    bool inCode = false;
    for (const auto& s : img.code)
        inCode |= r.serialize >= s.begin && r.serialize + kNameSerializeSize <= s.end;
    if (!inCode || !MatchAt(r.serialize, namePattern) ||
        !CallsWithin(img, r.serialize, kNameSerializeSize, r.varSerialize)) {
        error = "CPersistentName::Serialize: not the function reproduced";
        return false;
    }
    r.layout.key = r.serialize[0x2A] - 0x10;
    r.layout.varsData = r.serialize[0x86];
    r.layout.varsSize = r.serialize[0x8A];
    r.layout.varStride = 0x40;
    r.layout.varValue = v[0x2D];
    r.layout.varKey = v[0x31];
    if (r.layout.varKey != r.layout.key) {
        error = "CPersistentName::SVariable: its key is not where the name's is";
        return false;
    }

    const Pattern hashPattern = Parse(kArmyNameLoopHash), freePattern = Parse(kArmyNameLoopFree);
    const uint8_t* hash = nullptr;
    int found = 0;
    for (uint8_t* h : FindInCode(img, kArmyNameLoopCall, 16)) {
        if (RelTarget(h + 12, h + 16) != r.serialize)
            continue;
        const uint8_t d8 = h[10];
        const uint8_t* strlenLoop = nullptr;
        for (int skip = 6; skip <= 7 && !strlenLoop; ++skip)
            if (MatchAt(h + 30 + skip, hashPattern))
                strlenLoop = h + 30 + skip;
        if (!strlenLoop)
            continue;
        const uint8_t* call = strlenLoop + 12;
        if (call[0] == 0x33 && call[1] == 0xC9)
            call += 2;
        if (call[0] != 0xE8)
            continue;
        const uint8_t* target = RelTarget(call + 1, call + 5);
        const uint8_t* freeCheck = nullptr;
        for (int skip = 2; skip <= 3 && !freeCheck; ++skip)
            if (MatchAt(call + 5 + skip, freePattern))
                freeCheck = call + 5 + skip;
        if (!freeCheck || freeCheck[3] != static_cast<uint8_t>(d8 + 0x28) || freeCheck[9] != d8 ||
            freeCheck[16] != static_cast<uint8_t>(d8 + 0x10) || (hash && target != hash))
            continue;
        if (found == 2) {
            error = "the army name loops: more than two";
            return false;
        }
        hash = target;
        r.sites[found++] = h + 11;
    }
    if (found != 2) {
        error = "the army name loops: " + std::to_string(found) + " found, 2 expected";
        return false;
    }
    out = r;
    return true;
}

} // namespace locate
