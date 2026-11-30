// Where spawn_system's code and data are (spawnsystem_runtime.inl; re/spawn_system.md). Found from
// CSpawnSystemEffect::ExecuteActual: each function it reaches is a call target that is checked
// against its prologue, and each offset is read out of an instruction. Matches the Steam and GOG
// 4.5.2 through 4.5.4 and 4.6.0 builds.
#pragma once

#include <string>

#include "../core/locate.h"

namespace spawnsystem {

struct Locations {
    // Hooked functions.
    uint8_t* execute = nullptr;        // CSpawnSystemEffect::ExecuteActual(effect, scope)
    uint8_t* findPosition = nullptr;   // CSystemPlacementUtil::FindFinalPosition (9 arguments, below)
    uint8_t* spawn = nullptr;          // CSpawnSystemEffect::SpawnSystem -> CGalacticObject*
    uint8_t* initSystem = nullptr;     // CGalacticObject::InitializeSystem
    uint8_t* generateMap = nullptr;    // CGameState::GenerateGalacticMap(state)
    uint8_t* databaseArrays = nullptr; // CGameState::UpdateDatabaseArrays(state)
    uint8_t* pixelTable = nullptr;     // CTerraIncognitaMap::CreatePixelSystemOwnershipTable(systems)
    uint8_t* distances = nullptr;      // CGalacticDistanceCache::BuildHyperlaneDistances(cache, systems)
    bool pixelTableHasSize = false;    // 4.6.0 also passes the grid size in edx
    // Called.
    uint8_t* lengthSquared = nullptr; // CVector2<CFixedPoint> squared length (vector*, out*) -> out*
    // Data.
    uint8_t** gameState = nullptr;  // g_CurrentGameState
    uint8_t** systemDb = nullptr;   // TPdxRef<CGalacticObject>::_pDatabase
    uint8_t** nullSystem = nullptr; // TPdxNullObject<CGalacticObject>::_pInstance
    size_t stateSystems = 0;        // CGameState: CPdxArray<TPdxRef<CGalacticObject>>'s data (count at +0xC)
    size_t stateFlags = 0;          // CGameState: optimisation flags; bit 1 while a spawn batch is open
    size_t objectId = 0;            // CGalacticObject: its own id
    size_t positionBase = 0;        // CGalacticObject: the sub-object whose virtual slot returns the position
    size_t positionSlot = 0;        //   that slot's byte offset; the CCelestialCoordinate has x at +8, y at +0x10
    size_t lanes = 0;               // CGalacticObject: CPdxArray<CHyperlane>'s data
    size_t laneCount = 0;           //   and count
    size_t laneTo = 0;              // CHyperlane: the system it leads to
    size_t laneSize = 0;            // sizeof(CHyperlane)
};

// Bytes each hook moves to its trampoline; the prologue patterns below are exactly these
// instructions (pushes, register moves and stores, and immediate stack adjustments).
constexpr size_t kExecuteStolen = 19;
constexpr size_t kFindPositionStolen = 19;
constexpr size_t kSpawnStolen = 15;
constexpr size_t kInitSystemStolen = 20;
constexpr size_t kGenerateMapStolen = 15;
constexpr size_t kDatabaseArraysStolen = 17;
constexpr size_t kPixelTableStolen = 15;
constexpr size_t kPixelTableStolen460 = 17;
constexpr size_t kDistancesStolen = 14;

// ExecuteActual: push rbp .. r15; sub rsp,imm32; lea rbp,[rsp+N]; mov [rbp+N],rbx;
// mov r14,rdx (the scope); mov rbx,rcx (the effect).
constexpr char kExecute[] = "40 55 56 57 41 54 41 55 41 56 41 57 48 81 EC ?? ?? ?? ?? 48 8D 6C 24 ?? "
                            "48 89 9D ?? ?? ?? ?? 4C 8B F2 48 8B D9";
constexpr char kExecute460[] = "40 55 56 57 41 54 41 55 41 56 41 57 48 81 EC ?? ?? ?? ?? 48 8D 6C 24 ?? "
                               "48 89 9D ?? ?? ?? ?? 48 8B F2 48 8B D9";
constexpr size_t kExecuteSize = 0x700;
// The call of FindFinalPosition, then the galactic-core check of its result: +21 call.
constexpr char kFindCall[] = "4D 8B CE 4C 8D 45 ?? 48 8D 95 ?? ?? ?? ?? 48 8D 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? "
                             "8B 85 ?? ?? ?? ?? 83 F8 FF 75";
constexpr char kFindCall460[] = "4C 8B CE 4C 8D 45 ?? 48 8D 95 ?? ?? ?? ?? 48 8D 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? "
                                "8B 85 ?? ?? ?? ?? 83 F8 FF 75";
// The call of SpawnSystem: +17 call.
constexpr char kSpawnCall[] = "4C 8B 8B ?? ?? ?? ?? 4D 8B C6 48 8D 55 ?? 48 8B CB E8 ?? ?? ?? ?? 48 8B F0";
constexpr char kSpawnCall460[] = "4C 8B 8B ?? ?? ?? ?? 4C 8B C6 48 8D 55 ?? 48 8B CB E8 ?? ?? ?? ?? 4C 8B F0";
// After the hyperlane: +0 call CSystemPlacementUtil::AddHyperlane, +5 mov rdi,[g_CurrentGameState],
// +12 test byte [rdi+flags],1, +21 call CGalacticMapCache::Update.
constexpr char kAfterLane[] = "E8 ?? ?? ?? ?? 48 8B 3D ?? ?? ?? ?? F6 87 ?? ?? ?? ?? 01 75 05 E8";

constexpr char kFindPositionPrologue[] = "48 8B C4 4C 89 48 20 4C 89 40 18 48 89 50 10 48 89 48 08";
constexpr char kFindPositionPrologue460[] = "48 8B C4 4C 89 48 20 4C 89 40 18 48 89 48 08 55 53 56 57";
constexpr size_t kFindPositionSize = 0x1600;
// The possible-target loop's distance: +8 call the squared length, +13 mov rax,[rax].
constexpr char kLengthCall[] = "48 8D 55 ?? 48 8D 4D ?? E8 ?? ?? ?? ?? 48 8B 00 48 85 C0 7E ?? 48 8B";
constexpr char kLengthPrologue[] = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 4C 8B 09";

constexpr char kSpawnPrologue[] = "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18";
constexpr size_t kSpawnSize = 0x380;
// In SpawnSystem: mov rcx,[g_CurrentGameState]; call (CreateNewStar, then GenerateGalacticMap).
constexpr char kStateCall[] = "48 8B 0D ?? ?? ?? ?? E8";
// In SpawnSystem: lea r8,[rsp+N]; mov rdx,rsi; mov rcx,rbx; call InitializeSystem.
constexpr char kInitCall[] = "4C 8D 44 24 ?? 48 8B D6 48 8B CB E8";
constexpr char kInitPrologue[] = "4C 89 4C 24 20 4C 89 44 24 18 48 89 54 24 10 48 89 4C 24 08";

constexpr char kGenerateMapPrologue[] = "48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56";
constexpr size_t kGenerateMapHead = 0x100;
// GenerateGalacticMap's start: mov rsi,rcx; call UpdateDatabaseArrays.
constexpr char kDatabaseArraysCall[] = "48 8B F1 E8";
constexpr char kDatabaseArraysCall460[] = "48 8B D9 E8";
constexpr char kDatabaseArraysPrologue[] = "48 89 4C 24 08 53 55 56 57 41 56 41 57 48 83 EC ??";
// test byte [rsi+flags],1; jnz; mov rcx,rbx; call CreatePixelSystemOwnershipTable.
constexpr char kPixelCall[] = "F6 86 ?? ?? ?? ?? 01 75 ?? 48 8B CB E8";
constexpr char kPixelPrologue[] = "48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56";
// 4.6.0: test [rbx+flags],1; jnz past the call; lea rcx,[rbx+systems]; mov edx,[rax+grid size]; call.
constexpr char kPixelCall460[] = "F6 83 ?? ?? ?? ?? 01 75 19 48 8B 83 ?? ?? ?? ?? "
                                 "48 8D 8B ?? ?? ?? ?? 8B 90 ?? ?? ?? ?? E8";
constexpr char kPixelPrologue460[] = "40 55 53 56 57 41 54 41 55 41 56 41 57 48 83 EC ??";

// CGalacticMapCache::Update: mov rdx,[g_CurrentGameState]; add rdx,systems array; call
// BuildHyperlaneDistances.
constexpr char kDistancesCall[] = "48 8B 15 ?? ?? ?? ?? 48 81 C2 ?? ?? ?? ?? E8";
constexpr char kDistancesPrologue[] = "48 89 4C 24 08 55 41 54 41 55 41 56 41 57";
constexpr size_t kUpdateSize = 0x60;

// FilterNearbyAndPossibleSystems' walk over every system: mov rax,[g_CurrentGameState];
// mov rcx,[rax+data]; movsxd rax,[rax+count]; mov [rsp+N],rcx; lea rax,[rcx+rax*4].
constexpr char kSystemWalk[] =
    "48 8B 05 ?? ?? ?? ?? 48 8B 88 ?? ?? ?? ?? 48 63 80 ?? ?? ?? ?? 48 89 4C 24 ?? 48 8D 04 81";
constexpr char kSystemWalk460[] =
    "48 8B 05 ?? ?? ?? ?? 4C 8B A0 ?? ?? ?? ?? 48 63 80 ?? ?? ?? ?? 49 8D 04 84 48 89 44 24 ?? 4C 3B E0 "
    "0F 84 ?? ?? ?? ?? 4C 8B B4 24 ?? ?? ?? ?? 0F 29 74 24 ??";
constexpr size_t kSystemWalkReach = 0x100;
// Its TPdxRef lookup, the null instance, then the position call:
//   +9 the database  +46 the id offset  +52 the null instance  +76/+80 the position sub-object
//   +83 the virtual slot
constexpr char kSystemLookup[] =
    "44 8B 01 41 8B C8 48 8B 05 ?? ?? ?? ?? 81 E1 FF FF FF 00 3B 48 20 73 ?? 8B D1 48 8B 48 18 48 03 D2 "
    "4C 8B 7C D1 08 4D 85 FF 74 ?? 45 39 47 ?? 74 ?? 4C 8B 3D ?? ?? ?? ?? 4C 89 BC 24 ?? ?? ?? ?? 4C 3B FE "
    "0F 84 ?? ?? ?? ?? 49 8B 47 ?? 49 8D 4F ?? FF 50 ??";
// 4.6.0 checks the database twice (+3 and +20) and holds the system in rbp:
// +57 id, +63 null instance, +92/+96 position sub-object, +99 virtual slot.
constexpr char kSystemLookup460[] =
    "48 83 3D ?? ?? ?? ?? 00 74 ?? 45 8B 04 24 41 8B C8 48 8B 05 ?? ?? ?? ?? 81 E1 FF FF FF 00 3B 48 20 "
    "73 ?? 8B D1 48 8B 48 18 48 03 D2 48 8B 6C D1 08 48 85 ED 74 ?? 44 39 45 ?? 74 ?? 48 8B 2D ?? ?? ?? ?? "
    "48 8B 8C 24 ?? ?? ?? ?? 48 89 6C 24 ?? 48 3B E9 0F 84 ?? ?? ?? ?? 48 8B 45 ?? 48 8D 4D ?? FF 50 ??";

// CSystemPlacementUtil::AddHyperlane adds the lane both ways: mov rcx,rsi; call
// CGalacticObject::AddHyperlane(const CHyperlane&).
constexpr char kLaneAddCall[] = "48 8B CE E8";
constexpr size_t kPlacementLaneSize = 0xA5;
// CGalacticObject::AddHyperlane(const CHyperlane&):
//   +12 mov eax,[rcx+id]  +21 cmp [rdx+to],eax  +27 add rcx,lanes  +36 mov edx,[rcx+count]
constexpr char kAddLane[] = "48 89 5C 24 08 57 48 83 EC 20 8B 41 ?? 48 8B FA 48 8B D9 39 42 ?? 74 ?? "
                            "48 81 C1 ?? ?? ?? ?? 4C 8B C2 8B 51 ?? E8";
// The lane checksum's loop: +3 mov r8,[rcx+lanes data]  +13 movsxd r10,[rcx+count]  +17 shl r10,5
constexpr char kLaneChecksum[] = "4C 8B 81 ?? ?? ?? ?? 45 33 DB 4C 63 91 ?? ?? ?? ?? 49 C1 E2 05";

inline uint8_t* FindOneWithin(uint8_t* begin, size_t size, const char* what, const char* pattern,
                              std::string& error) {
    const auto hits = locate::FindAll(begin, begin + size, locate::Parse(pattern), 2);
    if (hits.size() != 1) {
        error = std::string(what) + (hits.empty() ? ": not found" : ": more than one match");
        return nullptr;
    }
    return hits[0];
}

inline bool Locate(const locate::Image& img, Locations& out, std::string& error) {
    using locate::Disp32;
    using locate::MatchAt;
    using locate::Parse;
    using locate::RelTarget;
    const auto legacy = locate::FindInCode(img, kExecute, 2);
    const auto borealis = locate::FindInCode(img, kExecute460, 2);
    if (legacy.size() + borealis.size() != 1) {
        error = "CSpawnSystemEffect::ExecuteActual: expected one matching prologue";
        return false;
    }
    const bool borealisLayout = !borealis.empty();
    uint8_t* execute = borealisLayout ? borealis[0] : legacy[0];
    uint8_t* findCall = FindOneWithin(execute, kExecuteSize, "its FindFinalPosition call",
                                     borealisLayout ? kFindCall460 : kFindCall, error);
    uint8_t* spawnCall = FindOneWithin(execute, kExecuteSize, "its SpawnSystem call",
                                      borealisLayout ? kSpawnCall460 : kSpawnCall, error);
    if (!findCall || !spawnCall)
        return false;
    uint8_t* afterLane = FindOneWithin(spawnCall, 0x100, "its map cache update", kAfterLane, error);
    if (!afterLane)
        return false;
    Locations l;
    l.execute = execute;
    l.findPosition = RelTarget(findCall + 22, findCall + 26);
    l.spawn = RelTarget(spawnCall + 18, spawnCall + 22);
    l.gameState = reinterpret_cast<uint8_t**>(RelTarget(afterLane + 8, afterLane + 12));
    l.stateFlags = static_cast<size_t>(Disp32(afterLane + 14));
    uint8_t* placementLane = RelTarget(afterLane + 1, afterLane + 5);
    uint8_t* update = RelTarget(afterLane + 22, afterLane + 26);
    if (!MatchAt(l.findPosition, Parse(borealisLayout ? kFindPositionPrologue460 : kFindPositionPrologue)) ||
        !MatchAt(l.spawn, Parse(kSpawnPrologue))) {
        error = "FindFinalPosition or SpawnSystem: unexpected prologue";
        return false;
    }

    uint8_t* lengthCall =
        FindOneWithin(l.findPosition, kFindPositionSize, "FindFinalPosition's distance", kLengthCall, error);
    if (!lengthCall)
        return false;
    l.lengthSquared = RelTarget(lengthCall + 9, lengthCall + 13);
    if (!MatchAt(l.lengthSquared, Parse(kLengthPrologue))) {
        error = "the squared length: unexpected prologue";
        return false;
    }

    uint8_t* initCall = FindOneWithin(l.spawn, kSpawnSize, "SpawnSystem's InitializeSystem call", kInitCall, error);
    if (!initCall)
        return false;
    l.initSystem = RelTarget(initCall + 12, initCall + 16);
    if (!MatchAt(l.initSystem, Parse(kInitPrologue))) {
        error = "InitializeSystem: unexpected prologue";
        return false;
    }
    // Of SpawnSystem's calls that take the game state, GenerateGalacticMap is the one that
    // creates the pixel table unless the batch flag is set.
    const locate::Pattern pixelCall = Parse(borealisLayout ? kPixelCall460 : kPixelCall);
    uint8_t* pixelSite = nullptr;
    for (uint8_t* at : locate::FindAll(l.spawn, l.spawn + kSpawnSize, Parse(kStateCall), 8)) {
        if (RelTarget(at + 3, at + 7) != reinterpret_cast<uint8_t*>(l.gameState))
            continue;
        uint8_t* fn = RelTarget(at + 8, at + 12);
        if (!MatchAt(fn, Parse(kGenerateMapPrologue)))
            continue;
        auto pixel = locate::FindAll(fn, fn + kGenerateMapHead, pixelCall, 2);
        if (pixel.size() != 1 || static_cast<size_t>(Disp32(pixel[0] + 2)) != l.stateFlags)
            continue;
        if (l.generateMap) {
            error = "SpawnSystem: two candidates for GenerateGalacticMap";
            return false;
        }
        l.generateMap = fn;
        pixelSite = pixel[0];
    }
    if (!l.generateMap) {
        error = "SpawnSystem: GenerateGalacticMap not found";
        return false;
    }
    l.pixelTableHasSize = borealisLayout;
    const size_t pixelCallOffset = borealisLayout ? 29 : 12;
    l.pixelTable = RelTarget(pixelSite + pixelCallOffset + 1, pixelSite + pixelCallOffset + 5);
    uint8_t* arraysCall = FindOneWithin(l.generateMap, 0x38, "GenerateGalacticMap's database update",
                                       borealisLayout ? kDatabaseArraysCall460 : kDatabaseArraysCall, error);
    if (!arraysCall)
        return false;
    l.databaseArrays = RelTarget(arraysCall + 4, arraysCall + 8);
    if (!MatchAt(l.pixelTable, Parse(borealisLayout ? kPixelPrologue460 : kPixelPrologue)) ||
        !MatchAt(l.databaseArrays, Parse(kDatabaseArraysPrologue))) {
        error = "the pixel table or UpdateDatabaseArrays: unexpected prologue";
        return false;
    }

    uint8_t* distCall = FindOneWithin(update, kUpdateSize, "the map cache's distance rebuild", kDistancesCall, error);
    if (!distCall)
        return false;
    if (RelTarget(distCall + 3, distCall + 7) != reinterpret_cast<uint8_t*>(l.gameState)) {
        error = "the map cache update reads another game state";
        return false;
    }
    l.distances = RelTarget(distCall + 15, distCall + 19);
    const size_t systemsArray = static_cast<size_t>(Disp32(distCall + 10));
    if (borealisLayout && static_cast<size_t>(Disp32(pixelSite + 19)) != systemsArray) {
        error = "the pixel table and the distance rebuild disagree about the systems";
        return false;
    }
    if (!MatchAt(l.distances, Parse(kDistancesPrologue))) {
        error = "BuildHyperlaneDistances: unexpected prologue";
        return false;
    }

    uint8_t* walk =
        locate::FindOne(img, "the walk over every system", borealisLayout ? kSystemWalk460 : kSystemWalk, error);
    if (!walk)
        return false;
    if (RelTarget(walk + 3, walk + 7) != reinterpret_cast<uint8_t*>(l.gameState) ||
        static_cast<size_t>(Disp32(walk + 10)) != systemsArray + 8 ||
        static_cast<size_t>(Disp32(walk + 17)) != systemsArray + 0x14) {
        error = "the system walk and the map cache disagree about the systems";
        return false;
    }
    l.stateSystems = systemsArray + 8;
    uint8_t* lookup = FindOneWithin(walk, kSystemWalkReach, "the system lookup",
                                    borealisLayout ? kSystemLookup460 : kSystemLookup, error);
    if (!lookup)
        return false;
    const size_t dbDisp = borealisLayout ? 20 : 9;
    const size_t nullDisp = borealisLayout ? 63 : 52;
    l.systemDb = reinterpret_cast<uint8_t**>(RelTarget(lookup + dbDisp, lookup + dbDisp + 4));
    l.nullSystem = reinterpret_cast<uint8_t**>(RelTarget(lookup + nullDisp, lookup + nullDisp + 4));
    l.objectId = lookup[borealisLayout ? 57 : 46];
    l.positionBase = lookup[borealisLayout ? 92 : 76];
    l.positionSlot = lookup[borealisLayout ? 99 : 83];
    if (borealisLayout && RelTarget(lookup + 3, lookup + 8) != reinterpret_cast<uint8_t*>(l.systemDb)) {
        error = "the system lookup checks a different database for null";
        return false;
    }
    if (lookup[borealisLayout ? 96 : 80] != l.positionBase) {
        error = "the system lookup: the position call uses two sub-objects";
        return false;
    }

    uint8_t* addCall = FindOneWithin(placementLane, kPlacementLaneSize, "CSystemPlacementUtil::AddHyperlane",
                                     kLaneAddCall, error);
    if (!addCall)
        return false;
    uint8_t* addLane = RelTarget(addCall + 4, addCall + 8);
    if (!MatchAt(addLane, Parse(kAddLane)) || addLane[12] != l.objectId) {
        error = "CGalacticObject::AddHyperlane: unexpected code";
        return false;
    }
    const size_t laneArray = static_cast<size_t>(Disp32(addLane + 27));
    l.laneTo = addLane[21];
    l.lanes = laneArray + 8;
    l.laneCount = laneArray + addLane[36];
    uint8_t* checksum = locate::FindOne(img, "the hyperlane checksum", kLaneChecksum, error);
    if (!checksum)
        return false;
    if (static_cast<size_t>(Disp32(checksum + 3)) != l.lanes ||
        static_cast<size_t>(Disp32(checksum + 13)) != l.laneCount) {
        error = "the hyperlane checksum and AddHyperlane disagree about the lanes";
        return false;
    }
    l.laneSize = size_t(1) << checksum[20];
    out = l;
    return true;
}

// ---------------------------------------------------------------------------
// The distance rebuild's A* (fast_hyperlane_distances, hyperlanedistances_runtime.inl)
//
// BuildHyperlaneDistances runs, for every system with lanes, a parallel loop over the systems after
// it (the row worker below, and a copy of it inlined in the worker threads' job); each pair whose
// distance is still -100000 (unknown) gets an A* search, which writes the distance and jump count of
// every pair along the path it finds:
//   CFixedPoint* FindPath(CFixedPoint* result, const CGalacticObject* from, const CGalacticObject* to,
//                         CFixedPoint* distance, Table* distances, Table* scratch, Table* jumps)
// A table (CTriangularLookupTable) holds its entries' data and, per row, the index of the row's
// first entry: pair (i, j), i < j, is data[rows[i] + j - i - 1].
struct DistanceLocations {
    uint8_t* findPath = nullptr; // the A*, hooked
    size_t tableData = 0;        // table: entries' data pointer
    size_t tableRows = 0;        //   per-row start indices' data pointer (their count 12 bytes after)
    size_t laneLength = 0;       // CHyperlane: its length (CFixedPoint)
};

constexpr size_t kFindPathStolen = 16;
// mov [rsp+20h],r9; mov [rsp+18h],r8; mov [rsp+8],rcx; push rbp .. r15; sub rsp,imm32
constexpr char kFindPathPrologue[] = "4C 89 4C 24 20 4C 89 44 24 18 48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 "
                                     "41 57 48 81 EC";
constexpr size_t kFindPathSize = 0xA00;
// The row worker's start: mov rax,[rcx+source]; mov ebp,[rax+id]; and ebp,0FFFFFFh; mov r8,[rcx]
// (the distance table); mov rcx,[r8+rows] +19; mov r9d,[rcx+rbp*4]; lea r10d,[rbp+1];
// lea r11,[r9*8]; mov r14,[r8+data] +39.
constexpr char kRowWorker[] = "48 8B 41 20 8B 68 ?? 81 E5 FF FF FF 00 4C 8B 01 49 8B 48 ?? 44 8B 0C A9 44 8D 55 01 "
                              "4E 8D 1C CD 00 00 00 00 4D 8B 70 ??";
constexpr size_t kRowWorkerSize = 0x110;
// cmp r10d,[r8+row count]
constexpr char kRowCount[] = "45 3B 50";
// The row worker's pair once r8 holds the other system: lane count +3 and id +13, the unknown check
// (cmp qword [r9],-100000), then the A* call at +74 with the tables from the worker's closure.
constexpr char kRowPair[] = "41 83 B8 ?? ?? ?? ?? 00 74 ?? 41 8B 40 ?? 25 FF FF "
                            "FF 00 2B C5 FF C8 4D 8D 0C C6 49 81 39 60 79 FE FF 75 ?? 48 8B 47 10 48 8B 4F 08 4C 8B 17 "
                            "48 89 44 24 30 48 89 4C 24 28 4C 89 54 24 20 48 8B 57 20 48 8D 8C 24 ?? ?? ?? ?? E8";
// In the A*: mov r9,[rax+lanes]; mov eax,[r9+r13+to] +11.
constexpr char kPathLanes[] = "4C 8B 88 ?? ?? ?? ?? 43 8B 44 29 ??";
// In the A*: mov rcx,[r12+cost]; add rcx,[r9+r13+length] +9; cmp rcx,[r10+cost].
constexpr char kPathLength[] = "49 8B 4C 24 ?? 4B 03 4C 29 ?? 49 3B 4A";

inline bool LocateDistances(const locate::Image& img, const Locations& l, DistanceLocations& out,
                            std::string& error) {
    using locate::Disp32;
    using locate::MatchAt;
    using locate::Parse;
    using locate::RelTarget;
    uint8_t* worker = locate::FindOne(img, "the distance rebuild's row worker", kRowWorker, error);
    if (!worker)
        return false;
    uint8_t* pair = FindOneWithin(worker, kRowWorkerSize, "the row worker's A* call", kRowPair, error);
    uint8_t* count = FindOneWithin(worker, 0x60, "the row worker's row count", kRowCount, error);
    if (!pair || !count)
        return false;
    DistanceLocations d;
    d.tableRows = worker[19];
    d.tableData = worker[39];
    if (count[3] != d.tableRows + 0xC || worker[6] != l.objectId || pair[13] != l.objectId ||
        static_cast<size_t>(Disp32(pair + 3)) != l.laneCount) {
        error = "the row worker disagrees with spawn_system about the tables or the systems";
        return false;
    }
    d.findPath = RelTarget(pair + 75, pair + 79);
    if (!MatchAt(d.findPath, Parse(kFindPathPrologue))) {
        error = "the A*: unexpected prologue";
        return false;
    }
    uint8_t* lanes = FindOneWithin(d.findPath, kFindPathSize, "the A*'s lanes", kPathLanes, error);
    uint8_t* length = FindOneWithin(d.findPath, kFindPathSize, "the A*'s lane length", kPathLength, error);
    if (!lanes || !length)
        return false;
    if (static_cast<size_t>(Disp32(lanes + 3)) != l.lanes || lanes[11] != l.laneTo) {
        error = "the A* disagrees with spawn_system about the lanes";
        return false;
    }
    d.laneLength = length[9];
    if (d.laneLength == l.laneTo || d.laneLength + 8 > l.laneSize) {
        error = "the A*: unexpected lane length offset";
        return false;
    }
    out = d;
    return true;
}

} // namespace spawnsystem
