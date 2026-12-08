// Locations for the outliner's Wars group (re/outliner_wars.md). The group is built from the
// game's megastructure group: the same object and entries, with copies of their vtables whose
// UpdateInternal, CreateSubEntry, GetTitle, GetGroupType and the entries' clicks are ours. The
// rest are the game's functions the group calls and the offsets it reads, each taken from code
// that uses it. Offsets in the comments are Steam 4.6.1's.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../ai/ai_patterns.h"
#include "../../core/locate.h"
#include "../../performance/outliner_patterns.h"

namespace outlinerwars {

struct Locations {
    // The outliner. COutlinerListViewBase::Reload creates each tab's groups; the hook adds ours.
    uint8_t* listReload = nullptr; // COutlinerListViewBase::Reload(view) (hooked)
    size_t listType = 0;           // the view: EOutlinerTabType (0 = Overview)     +0xe4
    size_t listIdler = 0;          // the view: CInGameIdler*                      +0x98
    size_t listGroups = 0;         // the view: CPdxArray<COutlinerGroup*> (size at +0x14)  +0xa8
    uint8_t* appendGroup = nullptr; // CPdxArray<T*>::InsertAtEmplace(array, index, T* const*)
    uint8_t* includeGroup = nullptr; // COutlinerSettings::IncludeGroup(settings, tab, group) -> bool
    uint8_t* gameNew = nullptr;     // operator new
    uint8_t* groupCtor = nullptr;   // COutlinerGroupMegastructure::COutlinerGroupMegastructure(this, idler)
    size_t groupSize = 0;           // its allocation                               0x1c0
    uintptr_t* groupVtbl = nullptr; // its main vtable (kGroupSlots slots)
    size_t groupType = 0;           // COutlinerGroup: EOutLinerGroup               +0x1bc
    size_t groupIdler = 0;          // COutlinerGroup: CInGameIdler*                +0x88
    uint8_t* memberCtor = nullptr;  // COutlinerMemberMegastructure::COutlinerMemberMegastructure(this, idler)
    size_t memberSize = 0;          //                                             0x200
    uintptr_t* memberVtbl = nullptr; // its main vtable (kMemberSlots slots)
    size_t memberIdler = 0;         // COutlinerMember: CInGameIdler*               +0x88
    size_t nameBox = 0, systemBox = 0, icon = 0, upgradeIcon = 0, progressBar = 0; // +0x1d0..+0x1f0
    uint8_t* changeString = nullptr; // CInstantTextBox::ChangeStringInternal<CString>(box, const CString*)
    uint8_t* select = nullptr;       // NOutlinerMemberHelper::Select(CSelectable*, idler)
    uint8_t* focusObject = nullptr;  // CInGameIdler::FocusCameraOnObjectOrSystem(idler, CSpatialObject*)
    uint8_t* focusSystem = nullptr;  // CInGameIdler::FocusCameraOnSystem(idler, CGalacticObject*)

    // The country the player sees.
    uint8_t** gameState = nullptr;      // &g_CurrentGameState
    uint8_t* accessLocalObserved = nullptr; // CGameState::AccessLocalObserved(state) -> CCountry*
    uint8_t* allowGetPlayer = nullptr;      // g_AllowGetPlayer: set around the call, as the game does

    // Countries and wars (shared with [ai_fixes] 2.3: locate::LocateOpportunist).
    uint8_t** countryDb = nullptr;
    size_t countryId = 0;                       // CCountry: uint32 id            +0x20
    size_t countryWars = 0, countryWarCount = 0; // CCountry: uint32 war ids, count
    uint8_t** warDb = nullptr;
    size_t warId = 0;                           // CWar: uint32 id                +0x20
    size_t warName = 0;                         // CWar: CPersistentName          +0x28
    size_t warAttackers = 0, warDefenders = 0;  // CWar: CPdxArray<SWarParticipant> (data +8, count +0x14)
    size_t participantStride = 0, participantCountry = 0; // 0x18, +8
    size_t warExhaustion[2] = {};               // CWar: SWarExhaustionStats (sum first), attackers then defenders
    size_t warBattles = 0;                      // CWar: CPdxArray<SWarBattle>    +0xb0
    size_t battleStride = 0;                    // sizeof(SWarBattle)             0x70
    uint8_t* isHostile = nullptr;               // CCountry::IsHostileCached(country, other)

    // Systems.
    uint8_t** systemDb = nullptr;
    size_t systemId = 0;          // CGalacticObject: uint32 id                    +0x8
    size_t systemSpatial = 0;     // CGalacticObject: CSpatialObject              +0x28
    size_t systemOwner = 0;       // CGalacticObject: owner's id                  +0x1598
    size_t presence = 0, presenceCount = 0; // fleet ids present                  +0x1268/+0x1274
    size_t incoming = 0, incomingCount = 0; // fleet ids on their way             +0x12b0/+0x12bc
    size_t claims = 0, claimCount = 0;      // CPdxArray<CClaim> (0x18 each, owner id at +8)  +0x618/+0x624
    size_t planets = 0, planetCount = 0;    // planet ids                          +0x558/+0x564
    size_t starbases = 0;         // starbase ids (data only; the first is the system's)  +0x630
    uint8_t* systemName = nullptr; // CGalacticObject::GetNameForPlayer(system, CString* out, 0, 0)

    // Starbases and planets.
    uint8_t** starbaseDb = nullptr;
    size_t starbaseId = 0;            // CStarbase: uint32 id                     +0x8
    uint8_t* getOccupier = nullptr;   // CStarbase::GetOccupier(starbase, TPdxRef<CCountry>* out)
    uint8_t** planetDb = nullptr;
    size_t planetId = 0;              // CPlanet: uint32 id                       +0x18
    size_t planetCarrier = 0;         // CPlanet: sub-object with owner/controller getters  +0x20
    size_t carrierOwnerSlot = 0, carrierControllerSlot = 0; // its vtable: (this, TPdxRef* out)  +0x58/+0x60
    uint8_t* planetName = nullptr;    // CPlanet::GetLocalName(planet + planetCarrier, CString* out): a carrier method
    uint8_t* bombarded = nullptr;     // CPlanet::IsBeingBombarded(planet, bool damaging)
    size_t planetBombardment = 0;     // CPlanet: the object it asks; null on some planets   +0xce8
    uint8_t* invaded = nullptr;       // CPlanet::IsBeingInvaded(planet, TPdxRef<CCountry>* attacker, bool)

    // Fleets.
    uint8_t** fleetDb = nullptr;
    size_t fleetId = 0;          // CFleet: uint32 id                             +0x30
    size_t fleetOwner = 0;       // CFleet: owner's id                            +0x44c
    size_t fleetSelectable = 0;  // CFleet: CSelectable                           +0x18
    size_t fleetSpatial = 0;     // CFleet: CSpatialObject                        +0x38
    uint8_t* hasCombat = nullptr; // CFleet::HasCombat(fleet)
    uint8_t* militaryPower = nullptr; // CFleet::GetMilitaryPower(fleet, int64* out, int mode)
    uint8_t* fleetName = nullptr; // CFleet::GetLocalName(fleet, CString* out)
};

constexpr size_t kGroupSlots = 30;        // COutlinerGroup's main vtable: Select .. GetGroupType
constexpr size_t kGroupUpdateEntry = 22;  // UpdateEntry(group)
constexpr size_t kGroupGetOrCreate = 23;  // GetOrCreateEntry(group, index)
constexpr size_t kGroupCreateSub = 24;    // CreateSubEntry(group)
constexpr size_t kGroupGetTitle = 25;     // GetTitle(group, CString* out)
constexpr size_t kGroupUpdate = 26;       // UpdateInternal(group, bool countOnly) -> int
constexpr size_t kGroupGetType = 29;      // GetGroupType(group)
constexpr size_t kMemberSlots = 31;       // COutlinerMember's main vtable: Select .. GetToolTip
constexpr size_t kMemberLeftClick = 23;   // OnLeftClick(member)
constexpr size_t kMemberFocus = 27;       // FocusCamera(member)
constexpr size_t kMemberTooltip = 28;     // GetToolTipInternal(member, CGuiObject*, CToolTip*) -> bool
// CGuiObject's slots: the game hides an entry's child with 0x88 then Hide, and shows it with 0x90
// then Show (COutlinerMemberMegastructure::UpdateEntry); Hide alone leaves it drawn.
constexpr size_t kGuiShow = 0x70, kGuiHide = 0x78, kGuiHideFirst = 0x88, kGuiShowFirst = 0x90;
constexpr size_t kListReloadStolenBytes = 15;

// COutlinerListViewBase::Reload's group loop:
//   +0  mov r8d,esi; mov edx,[rbx+type]        +9  lea rcx,[r14+settings]; call IncludeGroup
//   +25 mov rdx,[rbx+idler]; mov ecx,esi; call CreateOutlinerGroupFromEnum (+34)
//   +52 mov edx,[rbx+groups+0x14]; lea rcx,[rbx+groups]; call InsertAtEmplace (+65)   +70 inc esi
constexpr char kListLoop[] =
    "44 8B C6 8B 93 ?? ?? ?? ?? 49 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 74 ?? 48 8B 93 ?? ?? ?? ?? 8B CE "
    "E8 ?? ?? ?? ?? 48 89 45 ?? 48 85 C0 74 ?? 4C 8D 45 ?? 8B 93 ?? ?? ?? ?? 48 8D 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "FF C6 83 FE ?? 7C";
// Its prologue: three `mov [rsp+N],reg` (15 bytes, moved by the hook).
constexpr char kListProlog[] =
    "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 41 56 41 57 48 8B EC 48 83 EC ?? 48 8B D9 48 8B 01 FF 50";

// CreateSubEntry: mov ecx,size; call new; ...; mov rdx,[rbx+idler]; mov rcx,rax; call the entry's ctor.
constexpr char kCreateSubEntry[] =
    "40 53 48 83 EC 20 48 8B D9 B9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 89 44 24 ?? 48 8B 93 ?? ?? ?? ?? 48 8B C8 E8";
// GetGroupType: mov eax,[rcx+type]; ret
constexpr char kGetGroupType[] = "8B 81 ?? ?? ?? ?? C3";
// COutlinerGroup::UpdateEntry: the title through GetTitle (slot 0xc8) into ChangeStringInternal.
constexpr char kTitle[] =
    "48 8B 0E 4C 8B 81 C8 00 00 00 48 8D 55 ?? 48 8B CE 41 FF D0 90 48 8B D0 48 8B CB E8";
// A constructor storing the group's four vtables (rdi = this); the group's own begins:
constexpr char kGroupVtblStore[] = "48 8D 05 ?? ?? ?? ?? 48 89 07 48 8D 05 ?? ?? ?? ?? 48 89 47 08";
constexpr char kGroupCtorProlog[] = "48 89 5C 24 08 57 48 83 EC ?? 48 8B DA 48 8B F9";
// CreateOutlinerGroupFromEnum's megastructure case: mov ecx,size; call new; ...; call the ctor.
constexpr char kGroupNew[] = "B9 ?? ?? 00 00 E8 ?? ?? ?? ?? 48 89 45 ?? 48 8B D6 48 8B C8 E8";
// The entry's constructor: its four vtables (rsi = this), then the GUI objects it looks up.
constexpr char kMemberVtblStore[] = "48 8D 05 ?? ?? ?? ?? 48 89 06 48 8D 05 ?? ?? ?? ?? 48 89 46 08";
constexpr char kNameBox[] = "FF 90 D0 00 00 00 48 89 86 ?? ?? ?? ??";
constexpr char kSystemBox[] = "41 FF D0 48 89 86 ?? ?? ?? ??";
constexpr char kIconBox[] = "FF D3 48 89 86 ?? ?? ?? ??";
// The entry's OnLeftClick: mov rcx,[rdi+idler]; lea rdx,[rbx+N]; ... call CInGameIdler::Select.
constexpr char kMegaSelect[] = "48 8B 8F ?? ?? ?? ?? 48 8D 53 ?? 33 C0 48 85 DB 48 0F 44 D0 E8";
// The entry's FocusCamera: ... mov rcx,r9; jmp CInGameIdler::FocusCameraOnObjectOrSystem.
constexpr char kMegaFocus[] = "48 0F 44 D1 49 8B C9 E9";

// CInGameIdler::FocusCameraOnSystem: a coordinate in the system (id at +N of the system).
constexpr char kFocusSystem[] =
    "48 83 EC 58 48 8D 05 ?? ?? ?? ?? 0F 57 C0 0F 11 44 24 28 48 89 44 24 20 33 C0 48 89 44 24 28 48 89 44 24 30 "
    "48 89 44 24 38 48 85 D2 75 ?? C7 44 24 40 FF FF FF FF EB ?? 8B 42 ??";
// In FocusCameraOnObjectOrSystem: a system object goes to SlideCameraToSystem (lea rdx,[rbx-spatial]),
// and a coordinate's system is looked up in the system database.
constexpr char kSystemSpatial[] = "83 F8 04 75 ?? 48 8D 53 ?? 48 8B CF";
constexpr char kSystemDb[] = "FF 50 08 48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? 44 8B 40 20";

// COutlinerGroupMegastructure::UpdateInternal: mov rcx,[g_CurrentGameState]; call AccessLocalObserved.
constexpr char kPlayer[] = "48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 4C 8B F0 C6 05";

// CWar::CWar: ... id at +6; then the name's address (lea rax,[rcx+name]) at +46.
constexpr char kWarCtor[] =
    "C6 41 10 00 C7 41 20 FF FF FF FF 48 8D 05 ?? ?? ?? ?? 48 89 01 48 8D 05 ?? ?? ?? ?? 48 89 41 08 48 8D 05 ?? ?? "
    "?? ?? 48 89 41 18 48 8D 41 ?? 48 89 44 24 ?? 33 FF 89 78 08";
// CWar::UpdateCachedWarExhaustion: the attackers' stats (r8b = 1) stored at +33, the defenders' after.
constexpr char kExhaustion[] =
    "41 B0 01 48 8D 54 24 ?? 48 8B D9 E8 ?? ?? ?? ?? 45 33 C0 48 8D 54 24 ?? 48 8B CB 0F 10 00 0F 11 83";
constexpr char kExhaustionSecond[] = "E8 ?? ?? ?? ?? 0F 10 00 0F 11 83";
// CWar::AddBattle: lea r14,[rcx+battles]; and the element size (imul rdi,rbx,N).
constexpr char kAddBattle[] =
    "48 89 5C 24 18 48 89 6C 24 20 41 54 41 56 41 57 48 83 EC 20 4C 8D B1 ?? ?? ?? ?? 4C 8B E2 49 63 5E 14 48 8B E9 "
    "41 8B 46 10 3B D8";
constexpr char kBattleStride[] = "48 6B FB ??";
// CCountry::IsHostileCached(country, other).
constexpr char kIsHostile[] =
    "48 89 5C 24 08 57 48 83 EC 20 48 8B 42 18 48 8B D9 48 8D 4A 18 48 8B FA FF 50 08 84 C0 75 0B 48 8B 5C 24 30 "
    "48 83 C4 20 5F C3 8B 47 ?? 25 FF FF";

// CGalacticObject::ShouldDisplayOccupation(system, CCountry** occupier, bool* full, CCountry* for), and in it:
constexpr char kOccupation[] =
    "4C 89 44 24 18 56 57 41 56 41 57 48 83 EC 58 49 8B 41 18 49 8D 79 18 48 8B F1 4D 8B F1 48 8B CF 4C 8B FA "
    "FF 50 08 84 C0 75";
constexpr char kOccOwner[] = "44 8B 86 ?? ?? ?? ?? 41 8B C0 25 FF FF FF 00";                // system owner
constexpr char kOccStarbaseDb[] = "48 8B 15 ?? ?? ?? ?? 48 89 9C 24 ?? ?? ?? ?? 48 89 6C 24 ?? 40 32 ED";
constexpr char kOccStarbases[] = "48 8B 86 ?? ?? ?? ?? 44 8B 00 41 8B C0 25 FF FF FF 00";    // its first starbase
// cmp [rbx+id],r8d; ...; call CStarbase::GetOccupier(starbase, &ref)
constexpr char kOccOccupier[] =
    "44 39 43 ?? 74 07 48 8B 1D ?? ?? ?? ?? 48 8B 03 48 8B CB FF 50 08 84 C0 74 ?? 48 8D 94 24 ?? ?? ?? ?? 48 8B CB E8";
constexpr char kOccPlanets[] = "48 8B BE ?? ?? ?? ?? 48 63 86 ?? ?? ?? ?? 4C 8D 24 87";
// The planet's lookup, its carrier (+63), owner (+78, compared with the country's id at +82) and controller (+104).
constexpr char kOccPlanet[] =
    "48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? 44 8B 07 41 8B C0 25 FF FF FF 00 3B 42 20 73 ?? 8B C8 48 8B 42 18 48 03 C9 "
    "48 8B 44 C8 08 48 85 C0 74 ?? 44 39 40 ?? 74 ?? 48 8B 05 ?? ?? ?? ?? 48 8D 58 ?? 48 8B 40 ?? 48 8D 54 24 ?? "
    "48 8B CB FF 50 ?? 41 8B 4E ?? 39 08 0F 85 ?? ?? ?? ?? 48 8B 03 48 8D 54 24 ?? 48 8B CB FF 50 ??";
constexpr size_t kOccupationSearch = 0x220;

// CGalacticObject::AddPrecalcFleetPresence: the count (+52), the fleet's id (+72), the ids (+79).
constexpr char kPresence[] =
    "48 89 5C 24 18 57 48 83 EC 20 48 8B 01 48 8B DA 48 8B F9 FF 50 08 84 C0 0F 84 ?? ?? ?? ?? 48 8B 43 18 48 8D "
    "4B 18 FF 50 20 84 C0 0F 84 ?? ?? ?? ?? 48 63 87 ?? ?? ?? ?? 48 89 74 24 38 33 F6 8B D6 85 C0 7E ?? 44 8B 43 "
    "?? 4C 8B C8 48 8B 87";
// CGalacticObject::RemovePrecalcIncomingFleetPresence (a little after it): count (+8), ids (+31).
constexpr char kIncoming[] =
    "48 89 5C 24 08 44 8B 81 ?? ?? ?? ?? 33 C0 48 8B DA 4C 8B D1 45 85 C0 7E ?? 8B 4A ?? 4D 8B 8A ?? ?? ?? ?? 41 39 "
    "09 74";
// CGalacticObject::GetClaimsBy: the count (+22) and the claims (+46).
constexpr char kClaims[] =
    "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 4C 89 74 24 20 8B B9 ?? ?? ?? ?? 45 33 C9 4C 8B 15 ?? ?? ?? ?? "
    "49 8B F0 85 FF 7E ?? 4C 8B B1";
// CGalacticObject::GetNameForPlayer(system, out, a, b).
constexpr char kSystemName[] =
    "48 89 5C 24 08 48 89 54 24 10 57 48 83 EC 30 48 8B FA 48 8B D9 C7 44 24 20 00 00 00 00 48 8B 0D ?? ?? ?? ?? E8 "
    "?? ?? ?? ?? 4C 8B C0 48 8B D7 48 8B CB E8 ?? ?? ?? ?? 48 8B C7 48 8B 5C 24 40 48 83 C4 30 5F C3";

// COutlinerMemberFleet::OnLeftClick: fleet db (+9), the entry's fleet id (+24), the fleet's id (+63)
// and CSelectable (+80); later NOutlinerMemberHelper::Select(selectable, [rdi+idler]).
constexpr char kFleetClick[] =
    "40 57 48 83 EC 20 48 8B 15 ?? ?? ?? ?? 48 8B F9 48 85 D2 74 ?? 44 8B 81 ?? ?? ?? ?? 41 8B C0 25 FF FF FF 00 "
    "3B 42 20 73 ?? 8B C8 48 8B 42 18 48 03 C9 48 8B 4C C8 08 48 85 C9 74 ?? 44 39 41 ?? 74 ?? 48 8B 0D ?? ?? ?? ?? "
    "48 8B 41 18 48 83 C1 18 FF 50 20 84 C0 0F 84";
constexpr char kFleetSelect[] = "48 8B 97 ?? ?? ?? ?? 48 8B CB E8";
// Starbase and civilian fleet FocusCamera: cmp [rax+id],r8d (+3); FocusCameraOnObjectOrSystem(idler,
// object + spatial (+18)). Only the fleet's has the fleet's id offset.
constexpr char kFleetFocus[] =
    "44 39 40 ?? 74 07 48 8B 05 ?? ?? ?? ?? 33 C9 48 8D 50 ?? 48 85 C0 48 0F 44 D1 48 8B 8F ?? ?? ?? ?? E8";
// CFleet::GetOwnershipStatus: the owner's id at +28.
constexpr char kFleetOwner[] =
    "48 89 5C 24 08 57 48 83 EC 20 48 8B 15 ?? ?? ?? ?? 48 8B F9 48 85 D2 74 2D 44 8B 81 ?? ?? ?? ?? 41 8B C0 25 FF "
    "FF FF 00 3B 42 20 73 19 8B C8 48 8B 42 18 48 03 C9 48 8B 5C C8 08 48 85 DB 74 06 44 39 43 20 74 07 48 8B 1D ?? "
    "?? ?? ?? 48 8B 43 18 48 8D 4B 18 FF 50 08 84 C0 75 ?? 33 C0 48 8B 5C 24 30 48 83 C4 20 5F C3 8B 57 ?? 48 8D 8B "
    "?? ?? ?? ?? E8";
// CFleet::HasCombat (CShip's has the same shape inside a longer function).
constexpr char kHasCombat[] =
    "48 8B 81 ?? ?? ?? ?? 83 B8 ?? ?? ?? ?? 00 75 03 32 C0 C3 83 B9 ?? ?? ?? ?? 00 0F 95 C0 C3";
constexpr char kMilitaryPower[] =
    "44 8B 89 ?? ?? ?? ?? 41 8B C1 D1 E8 A8 01 74 ?? 80 B9 ?? ?? ?? ?? 0A 75 ?? 41 C1 E9 09 41 F6 C1 01 74 ?? 48 8B "
    "81 ?? ?? ?? ?? 48 89 02 48 8B C2 C3";
constexpr char kFleetName[] =
    "48 89 5C 24 08 57 48 83 EC 20 48 8B D9 48 8B FA 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 4C 8B C0 48 8B D7 48 8B CB "
    "E8 ?? ?? ?? ?? 48 8B 5C 24 30 48 8B C7 48 83 C4 20 5F C3";

// CPlanet::GetLocalName(planet, out), IsBeingBombarded(planet, damaging), IsBeingInvaded(planet, out, bool).
constexpr char kPlanetName[] =
    "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 30 48 8B DA 48 8B F1 48 8B 15 ?? ?? ?? ?? 48 85 D2 74 2D 44 8B 81 ?? "
    "?? ?? ?? 41 8B C0 25 FF FF FF 00 3B 42 20 73 19 8B C8 48 8B 42 18 48 03 C9 48 8B 7C C8 08 48 85 FF 74 06 44 39 "
    "47 20 74 07 48 8B 3D ?? ?? ?? ?? 48 8B 47 18 48 8D 4F 18 FF 50 08 84 C0 75 ?? 48 8B 06 48 8B D3";
constexpr char kBombarded[] =
    "48 89 5C 24 08 57 48 83 EC 20 48 8B D9 0F B6 FA 48 8B 89 ?? ?? ?? ?? 48 8B 01 FF 50 08 84 C0 74 ?? 40 84 FF 74 "
    "?? 48 83 BB ?? ?? ?? ?? 00 7E";
constexpr char kInvaded[] = "48 89 5C 24 20 57 41 54 41 57 48 83 EC 20 4C 8B 0D ?? ?? ?? ?? 41 0F B6 F8 4C 8B E2 4C 8B F9 4D";

namespace detail {

inline uint8_t* Fn(const locate::Image& img, uintptr_t value) {
    return value >= img.pointerBase ? img.base + (value - img.pointerBase) : nullptr;
}

inline bool InCode(const locate::Image& img, const uint8_t* p) {
    for (const auto& s : img.code)
        if (p >= s.begin && p < s.end)
            return true;
    return false;
}

inline uint8_t* Within(uint8_t* begin, size_t size, const char* pattern) {
    if (!begin)
        return nullptr;
    auto hits = locate::FindAll(begin, begin + size, locate::Parse(pattern), 1);
    return hits.empty() ? nullptr : hits[0];
}

inline size_t U32(const uint8_t* p) { return static_cast<size_t>(static_cast<uint32_t>(locate::Disp32(p))); }

} // namespace detail

// `known`: the megastructure group as [speed]'s outliner sort found it, when that ran first and
// swapped the UpdateInternal slot (the slot then no longer holds the game's function).
inline bool LocateOutliner(const locate::Image& img, Locations& l, std::string& error,
                           const locate::MegaLocations* known = nullptr) {
    using namespace locate;
    using detail::Fn;
    using detail::U32;
    using detail::Within;

    // The list view's group loop and Reload.
    uint8_t* loop = FindOne(img, "COutlinerListViewBase::Reload's group loop", kListLoop, error);
    if (!loop)
        return false;
    l.listReload = FunctionStart(img, loop);
    if (!l.listReload || !MatchAt(l.listReload, Parse(kListProlog)) || loop - l.listReload > 0x400) {
        error = "COutlinerListViewBase::Reload: unexpected prologue";
        return false;
    }
    l.listType = U32(loop + 5);
    l.listIdler = U32(loop + 28);
    uint8_t* createGroup = RelTarget(loop + 35, loop + 39);
    const size_t groupsSize = U32(loop + 54);
    l.listGroups = U32(loop + 61);
    l.appendGroup = RelTarget(loop + 66, loop + 70);
    l.includeGroup = RelTarget(loop + 17, loop + 21);
    if (groupsSize != l.listGroups + 0x14 || !detail::InCode(img, createGroup) || !detail::InCode(img, l.appendGroup) ||
        !detail::InCode(img, l.includeGroup)) {
        error = "COutlinerListViewBase::Reload's group loop: its offsets don't agree";
        return false;
    }

    // The megastructure group: its vtable, from the slot the megastructure sort found.
    MegaLocations mega;
    if (known && known->groupVtblSlot)
        mega = *known;
    else if (!LocateMega(img, mega, error))
        return false;
    l.groupVtbl = mega.groupVtblSlot - kGroupUpdate;
    if (!known && Fn(img, l.groupVtbl[kGroupUpdate]) != mega.groupUpdate) {
        error = "COutlinerGroupMegastructure vtable: UpdateInternal is not where expected";
        return false;
    }
    uint8_t* createSub = Fn(img, l.groupVtbl[kGroupCreateSub]);
    if (!createSub || !MatchAt(createSub, Parse(kCreateSubEntry))) {
        error = "COutlinerGroupMegastructure::CreateSubEntry: unexpected code";
        return false;
    }
    l.memberSize = U32(createSub + 10);
    l.gameNew = RelTarget(createSub + 15, createSub + 19);
    l.groupIdler = U32(createSub + 27);
    l.memberCtor = RelTarget(createSub + 35, createSub + 39);
    uint8_t* getType = Fn(img, l.groupVtbl[kGroupGetType]);
    if (!getType || !MatchAt(getType, Parse(kGetGroupType))) {
        error = "COutlinerGroup::GetGroupType: unexpected code";
        return false;
    }
    l.groupType = U32(getType + 2);
    uint8_t* title = Within(Fn(img, l.groupVtbl[kGroupUpdateEntry]), 0x100, kTitle);
    if (!title) {
        error = "COutlinerGroup::UpdateEntry: the title call not found";
        return false;
    }
    l.changeString = RelTarget(title + 28, title + 32);

    // The group's constructor: the one function storing this vtable that starts like a group's.
    size_t found = 0;
    for (uint8_t* p : FindInCode(img, kGroupVtblStore, 1000)) {
        if (RelTarget(p + 3, p + 7) != reinterpret_cast<uint8_t*>(l.groupVtbl))
            continue;
        uint8_t* start = FunctionStart(img, p);
        if (start && MatchAt(start, Parse(kGroupCtorProlog))) {
            l.groupCtor = start;
            ++found;
        }
    }
    if (found != 1) {
        error = "COutlinerGroupMegastructure's constructor: " + std::to_string(found) + " candidates";
        return false;
    }
    for (uint8_t* p : FindAll(createGroup, createGroup + 0x2000, Parse(kGroupNew), 64)) {
        if (RelTarget(p + 21, p + 25) == l.groupCtor && RelTarget(p + 6, p + 10) == l.gameNew)
            l.groupSize = U32(p + 1);
    }
    if (l.groupSize <= l.groupType || l.groupSize > 0x1000) {
        error = "CreateOutlinerGroupFromEnum: the megastructure group's allocation not found";
        return false;
    }

    // The entry: its vtable and GUI objects, from its constructor.
    uint8_t* store = Within(l.memberCtor, 0x100, kMemberVtblStore);
    uint8_t* name = Within(l.memberCtor, 0x400, kNameBox);
    uint8_t* system = Within(l.memberCtor, 0x400, kSystemBox);
    auto icons = FindAll(l.memberCtor, l.memberCtor + 0x400, Parse(kIconBox), 4);
    if (!store || !name || !system || icons.size() != 3) {
        error = "COutlinerMemberMegastructure's constructor: unexpected code";
        return false;
    }
    l.memberVtbl = reinterpret_cast<uintptr_t*>(RelTarget(store + 3, store + 7));
    l.nameBox = U32(name + 9);
    l.systemBox = U32(system + 6);
    l.icon = U32(icons[0] + 5);
    l.upgradeIcon = U32(icons[1] + 5);
    l.progressBar = U32(icons[2] + 5);
    if (l.systemBox != l.nameBox + 8 || l.icon != l.nameBox + 16 || l.progressBar + 8 > l.memberSize) {
        error = "COutlinerMemberMegastructure: its GUI objects aren't where expected";
        return false;
    }
    uint8_t* click = Within(Fn(img, l.memberVtbl[kMemberLeftClick]), 0x80, kMegaSelect);
    uint8_t* focus = Within(Fn(img, l.memberVtbl[kMemberFocus]), 0x80, kMegaFocus);
    uint8_t* tooltip = Fn(img, l.memberVtbl[kMemberTooltip]);
    if (!click || !focus || !tooltip || FunctionStart(img, tooltip) != tooltip) {
        error = "COutlinerMemberMegastructure's vtable: its click, focus and tooltip aren't where expected";
        return false;
    }
    l.memberIdler = U32(click + 3);
    l.focusObject = RelTarget(focus + 8, focus + 12);
    if (!(l.focusSystem = FindOne(img, "CInGameIdler::FocusCameraOnSystem", kFocusSystem, error)))
        return false;
    l.systemId = l.focusSystem[Parse(kFocusSystem).size() - 1]; // mov eax,[rdx+id]
    uint8_t* spatial = Within(l.focusObject, 0x40, kSystemSpatial);
    uint8_t* systemDb = Within(l.focusObject, 0x200, kSystemDb);
    if (!spatial || !systemDb || static_cast<int8_t>(spatial[8]) >= 0) {
        error = "CInGameIdler::FocusCameraOnObjectOrSystem: unexpected code";
        return false;
    }
    l.systemSpatial = static_cast<size_t>(-static_cast<int8_t>(spatial[8]));
    l.systemDb = reinterpret_cast<uint8_t**>(RelTarget(systemDb + 6, systemDb + 10));

    uint8_t* player = Within(mega.groupUpdate, 0x100, kPlayer);
    if (!player) {
        error = "COutlinerGroupMegastructure::UpdateInternal: the observed country not found";
        return false;
    }
    l.gameState = reinterpret_cast<uint8_t**>(RelTarget(player + 3, player + 7));
    l.accessLocalObserved = RelTarget(player + 8, player + 12);
    // mov byte [g_AllowGetPlayer],1 right before it.
    if (!MatchAt(player - 7, Parse("C6 05 ?? ?? ?? ?? 01"))) {
        error = "COutlinerGroupMegastructure::UpdateInternal: g_AllowGetPlayer not set before the call";
        return false;
    }
    l.allowGetPlayer = RelTarget(player - 5, player);
    return true;
}

// `knownAi`: [ai_fixes]' locations when its opportunist fix ran first and rewrote the code read here.
inline bool LocateWars(const locate::Image& img, Locations& l, std::string& error,
                       const locate::AiFixLocations* knownAi = nullptr) {
    using namespace locate;
    using detail::U32;
    using detail::Within;

    AiFixLocations ai;
    if (knownAi && knownAi->warDb)
        ai = *knownAi;
    else if (!LocateOpportunist(img, ai, error))
        return false;
    l.countryDb = ai.countryDb;
    l.countryId = ai.countryId;
    l.countryWars = ai.countryWars;
    l.countryWarCount = ai.countryWarCount;
    l.warDb = ai.warDb;
    l.warId = ai.warId;
    l.warAttackers = ai.warAttackers;
    l.warDefenders = ai.warDefenders;
    l.participantStride = ai.memberStride;
    l.participantCountry = ai.memberId;

    uint8_t* ctor = FindOne(img, "CWar::CWar", kWarCtor, error);
    if (!ctor)
        return false;
    l.warName = ctor[46];
    uint8_t* exhaustion = FindOne(img, "CWar::UpdateCachedWarExhaustion", kExhaustion, error);
    if (!exhaustion)
        return false;
    l.warExhaustion[0] = U32(exhaustion + 33);
    uint8_t* second = Within(exhaustion + 37, 0x60, kExhaustionSecond);
    uint8_t* battles = FindOne(img, "CWar::AddBattle", kAddBattle, error);
    if (!second || !battles)
        return false;
    l.warExhaustion[1] = U32(second + 11);
    l.warBattles = U32(battles + 23);
    uint8_t* stride = Within(battles, 0x100, kBattleStride);
    l.battleStride = stride ? stride[3] : 0;
    if (ctor[6] != l.warId || l.warExhaustion[1] != l.warExhaustion[0] + 0x40 || l.battleStride != 0x70 ||
        l.participantStride != 0x18) {
        error = "CWar: its layout differs from the checked one";
        return false;
    }
    return (l.isHostile = FindOne(img, "CCountry::IsHostileCached", kIsHostile, error)) != nullptr;
}

inline bool LocateSystems(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    using detail::U32;
    using detail::Within;

    uint8_t* occupation = FindOne(img, "CGalacticObject::ShouldDisplayOccupation", kOccupation, error);
    if (!occupation)
        return false;
    uint8_t* owner = Within(occupation, kOccupationSearch, kOccOwner);
    uint8_t* starbaseDb = Within(occupation, kOccupationSearch, kOccStarbaseDb);
    uint8_t* starbases = Within(occupation, kOccupationSearch, kOccStarbases);
    uint8_t* occupier = Within(occupation, kOccupationSearch, kOccOccupier);
    uint8_t* planets = Within(occupation, kOccupationSearch + 0x40, kOccPlanets);
    uint8_t* planet = Within(occupation, kOccupationSearch + 0x80, kOccPlanet);
    if (!owner || !starbaseDb || !starbases || !occupier || !planets || !planet) {
        error = "CGalacticObject::ShouldDisplayOccupation: unexpected code";
        return false;
    }
    l.systemOwner = U32(owner + 3);
    l.starbaseDb = reinterpret_cast<uint8_t**>(RelTarget(starbaseDb + 3, starbaseDb + 7));
    l.starbases = U32(starbases + 3);
    l.starbaseId = occupier[3];
    l.getOccupier = RelTarget(occupier + 38, occupier + 42);
    l.planets = U32(planets + 3);
    l.planetCount = U32(planets + 10);
    l.planetDb = reinterpret_cast<uint8_t**>(RelTarget(planet + 3, planet + 7));
    l.planetId = planet[50];
    l.planetCarrier = planet[63];
    l.carrierOwnerSlot = planet[78];
    l.carrierControllerSlot = planet[104];
    if (l.planetCount != l.planets + 0xC || planet[82] != l.countryId) { // LocateWars found countryId
        error = "CGalacticObject::ShouldDisplayOccupation: its offsets don't agree";
        return false;
    }

    uint8_t* presence = FindOne(img, "CGalacticObject::AddPrecalcFleetPresence", kPresence, error);
    if (!presence)
        return false;
    l.presenceCount = U32(presence + 52);
    l.presence = U32(presence + 79);
    size_t incomingHits = 0;
    for (uint8_t* p : FindInCode(img, kIncoming, 8)) {
        if (p > presence && p - presence < 0x1000) {
            l.incomingCount = U32(p + 8);
            l.incoming = U32(p + 31);
            ++incomingHits;
        }
    }
    uint8_t* claims = FindOne(img, "CGalacticObject::GetClaimsBy", kClaims, error);
    if (incomingHits != 1 || !claims) {
        if (incomingHits != 1)
            error = "CGalacticObject::RemovePrecalcIncomingFleetPresence: not found after AddPrecalcFleetPresence";
        return false;
    }
    l.claimCount = U32(claims + 22);
    l.claims = U32(claims + 46);
    if (l.presenceCount != l.presence + 0xC || l.incomingCount != l.incoming + 0xC || l.claimCount != l.claims + 0xC) {
        error = "CGalacticObject: its arrays' counts don't follow their data";
        return false;
    }
    return (l.systemName = FindOne(img, "CGalacticObject::GetNameForPlayer", kSystemName, error)) != nullptr;
}

inline bool LocateFleetsAndPlanets(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    using detail::U32;
    using detail::Within;

    uint8_t* click = FindOne(img, "COutlinerMemberFleet::OnLeftClick", kFleetClick, error);
    if (!click)
        return false;
    l.fleetDb = reinterpret_cast<uint8_t**>(RelTarget(click + 9, click + 13));
    l.fleetId = click[63];
    l.fleetSelectable = click[80];
    uint8_t* select = Within(click, 0x100, kFleetSelect);
    if (!select) {
        error = "COutlinerMemberFleet::OnLeftClick: the Select call not found";
        return false;
    }
    l.select = RelTarget(select + 11, select + 15);
    bool agree = true;
    for (uint8_t* p : FindInCode(img, kFleetFocus, 4)) {
        if (RelTarget(p + 34, p + 38) != l.focusObject || p[3] != l.fleetId) // the other is a starbase's (id +8)
            continue;
        agree &= !l.fleetSpatial || l.fleetSpatial == p[18];
        l.fleetSpatial = p[18];
    }
    if (!l.fleetSpatial || !agree) {
        error = "the outliner's fleet camera focus: not found";
        return false;
    }
    uint8_t* owner = FindOne(img, "CFleet::GetOwnershipStatus", kFleetOwner, error);
    if (!owner)
        return false;
    l.fleetOwner = U32(owner + 28);
    // Two byte-identical copies (the second a part of CShip::HasCombat): either does for a fleet.
    const size_t combatSize = Parse(kHasCombat).size();
    for (uint8_t* p : FindInCode(img, kHasCombat, 4)) {
        if (!l.hasCombat)
            l.hasCombat = p;
        else if (memcmp(p, l.hasCombat, combatSize) != 0) {
            l.hasCombat = nullptr;
            break;
        }
    }
    if (!l.hasCombat) {
        error = "CFleet::HasCombat: not found, or its copies differ";
        return false;
    }
    if (!(l.militaryPower = FindOne(img, "CFleet::GetMilitaryPower", kMilitaryPower, error)) ||
        !(l.fleetName = FindOne(img, "CFleet::GetLocalName", kFleetName, error)) ||
        !(l.planetName = FindOne(img, "CPlanet::GetLocalName", kPlanetName, error)) ||
        !(l.bombarded = FindOne(img, "CPlanet::IsBeingBombarded", kBombarded, error)) ||
        !(l.invaded = FindOne(img, "CPlanet::IsBeingInvaded", kInvaded, error)))
        return false;
    l.planetBombardment = U32(l.bombarded + 19); // mov rcx,[rcx+N]
    return l.planetBombardment > l.planetCarrier && l.planetBombardment < 0x4000;
}

inline bool Locate(const locate::Image& img, Locations& l, std::string& error,
                   const locate::MegaLocations* known = nullptr, const locate::AiFixLocations* knownAi = nullptr) {
    return LocateOutliner(img, l, error, known) && LocateWars(img, l, error, knownAi) && LocateSystems(img, l, error) &&
           LocateFleetsAndPlanets(img, l, error);
}

// --- The outliner's options -------------------------------------------------------------------
// The group becomes one of the game's outliner groups (re/outliner_wars.md, "Options"): the
// Overview tab's default groups and the groups a custom tab may hold get our value, settings.txt
// stores it as the game's static token `wars`, and the options window shows it as `concept_wars`.
// The game's functions stay as they are: the calls that turn a group into a token or a title go
// through ours, which answer for our value and pass the rest on.
struct SettingsLocations {
    uint8_t* initPostRead = nullptr; // COutlinerSettings::InitPostRead(settings) (hooked)
    uint8_t* tabMap = nullptr;       // DefaultTabToGroupsMap: unordered_map<EOutlinerTabType, CPdxArray<EOutLinerGroup>>
    uint8_t* customGroups = nullptr; // AvailableGroupsForCustomTab: CPdxArray<EOutLinerGroup>
    uint8_t* tokenToEnum = nullptr;  // TokenToEnum<EOutLinerGroup>(const int* token) -> group
    uint8_t* enumToToken = nullptr;  // EnumToToken<EOutLinerGroup>(const EOutLinerGroup*) -> token
    uint8_t* groupString = nullptr;  // NOutlinerHelpers::GetOutlinerGroupString(CString* out, group) -> out
    uint8_t* readCalls[2] = {};      // the calls to TokenToEnum: SOutlinerGroupSettings and SOutlinerTabSettings::ReadMember
    uint8_t* writeCalls[2] = {};     // the calls to EnumToToken: the same two WriteMembers
    uint8_t* titleCalls[2] = {};     // the calls to GetOutlinerGroupString: COutlinerGroup::GetTitle, the options row
    uint8_t* groupTitle = nullptr;   // COutlinerGroup::GetTitle(group, CString* out)
    uint32_t warsToken = 0;          // the static token "wars"                        0x366f
};

constexpr size_t kInitPostReadStolenBytes = 17; // mov [rsp+8],rcx; push rbp, rbx, rsi, rdi, r12..r15

// SOutlinerGroupSettings::WriteMembers: lea rcx,[rdi+8]; call EnumToToken (+25); mov edx,0xe1 (`type`).
constexpr char kGroupWrite[] =
    "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B F9 48 8B F2 48 83 C1 08 E8 ?? ?? ?? ?? BA E1 00 00 00";
// SOutlinerGroupSettings::ReadMember: the token on the right (+2), then call TokenToEnum (+15).
constexpr char kGroupRead[] = "8B 82 ?? ?? ?? ?? 48 8D 4C 24 40 89 44 24 40 E8 ?? ?? ?? ?? 41 89 41 08";
// SOutlinerTabSettings::ReadMember's sort list: call TokenToEnum (+21); cmp eax,_OL_NUM_OF_GROUPS_.
constexpr char kTabRead[] =
    "8B 86 ?? ?? ?? ?? 48 8D 8C 24 ?? ?? ?? ?? 89 84 24 ?? ?? ?? ?? E8 ?? ?? ?? ?? 89 84 24 ?? ?? ?? ?? 83 F8 ?? 74";
// SOutlinerTabSettings::WriteMembers' sort list: call EnumToToken (+3); then CWriter::WriteIndent.
constexpr char kTabWrite[] = "48 8B CB E8 ?? ?? ?? ?? 8B F0 48 8B CF E8 ?? ?? ?? ?? 80 7F 18 00 74";
// COutlinerGroup::GetTitle: mov edx,[rcx+type] (+11); call GetOutlinerGroupString (+20).
constexpr char kGroupTitle[] = "40 53 48 83 EC 70 48 8B DA 8B 91 ?? ?? ?? ?? 48 8D 4C 24 40 E8";
// COutlinerGroupOptionsEntry::OnUpdate: mov edx,[rcx+group]; call GetOutlinerGroupString (+28).
constexpr char kOptionsTitle[] =
    "48 89 5C 24 08 55 48 8D 6C 24 A9 48 81 EC A0 00 00 00 48 8B D9 8B 51 ?? 48 8D 4D 27 E8";
// COutlinerSettings::InitPostRead: no tabs read -> RevertTabSettingsToDefault; IsDefaultTabSettings;
// then mov rdi,[DefaultTabToGroupsMap+8] (+59), the map's list.
constexpr char kInitPostRead[] =
    "48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 8B EC 48 83 EC ?? 48 8B F1 83 79 ?? 00 75 ?? E8 ?? ?? ?? ?? "
    "E9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 0F 85 ?? ?? ?? ?? 48 8B 3D";
// COutlinerSettings::GetGroupsForTab: a custom tab's groups (lea rax,[AvailableGroupsForCustomTab], +33);
// else the map's bucket mask (mov r8,[map+0x30], +45).
constexpr char kGroupsForTab[] =
    "89 54 24 10 48 83 EC 08 48 63 C2 44 8B CA 4C 8D 04 C0 48 8B 41 10 42 80 7C C0 45 00 74 ?? 48 8D 05 ?? ?? ?? ?? "
    "48 83 C4 08 C3 4C 8B 05";

// The static token "wars": GetTokenArray registers it with lea r8,["wars"]; mov edx,id.
inline bool LocateWarsToken(const locate::Image& img, uint32_t& token, std::string& error) {
    static const uint8_t text[] = {0, 'w', 'a', 'r', 's', 0};
    std::vector<const uint8_t*> strings;
    for (const auto& s : img.data)
        for (const uint8_t* p = s.begin; p + sizeof(text) <= s.end; ++p)
            if (p[1] == 'w' && memcmp(p, text, sizeof(text)) == 0)
                strings.push_back(p + 1);
    size_t found = 0;
    for (const auto& s : img.code) {
        for (const uint8_t* p = s.begin; p + 12 <= s.end; ++p) {
            if (p[0] != 0x4C || p[1] != 0x8D || p[2] != 0x05 || p[7] != 0xBA)
                continue;
            const uint8_t* target = locate::RelTarget(p + 3, p + 7);
            for (const uint8_t* str : strings) {
                if (target == str) {
                    token = static_cast<uint32_t>(locate::Disp32(p + 8));
                    ++found;
                }
            }
        }
    }
    if (found != 1 || token == 0 || token > 0x100000) {
        error = "the static token \"wars\": " + std::to_string(found) + " registrations";
        return false;
    }
    return true;
}

// `groupType`: COutlinerGroup's EOutLinerGroup offset, as LocateOutliner read it.
inline bool LocateSettings(const locate::Image& img, SettingsLocations& s, size_t groupType, std::string& error) {
    using namespace locate;
    uint8_t* groupWrite = FindOne(img, "SOutlinerGroupSettings::WriteMembers", kGroupWrite, error);
    uint8_t* groupRead = groupWrite ? FindOne(img, "SOutlinerGroupSettings::ReadMember", kGroupRead, error) : nullptr;
    uint8_t* tabRead = groupRead ? FindOne(img, "SOutlinerTabSettings::ReadMember", kTabRead, error) : nullptr;
    uint8_t* tabWrite = tabRead ? FindOne(img, "SOutlinerTabSettings::WriteMembers", kTabWrite, error) : nullptr;
    uint8_t* title = tabWrite ? FindOne(img, "COutlinerGroup::GetTitle", kGroupTitle, error) : nullptr;
    uint8_t* options = title ? FindOne(img, "COutlinerGroupOptionsEntry::OnUpdate", kOptionsTitle, error) : nullptr;
    uint8_t* init = options ? FindOne(img, "COutlinerSettings::InitPostRead", kInitPostRead, error) : nullptr;
    uint8_t* forTab = init ? FindOne(img, "COutlinerSettings::GetGroupsForTab", kGroupsForTab, error) : nullptr;
    if (!forTab)
        return false;
    s.writeCalls[0] = groupWrite + 25;
    s.writeCalls[1] = tabWrite + 3;
    s.readCalls[0] = groupRead + 15;
    s.readCalls[1] = tabRead + 21;
    s.titleCalls[0] = title + 20;
    s.titleCalls[1] = options + 28;
    auto target = [](uint8_t* call) { return RelTarget(call + 1, call + 5); };
    s.enumToToken = target(s.writeCalls[0]);
    s.tokenToEnum = target(s.readCalls[0]);
    s.groupString = target(s.titleCalls[0]);
    if (target(s.writeCalls[1]) != s.enumToToken || target(s.readCalls[1]) != s.tokenToEnum ||
        target(s.titleCalls[1]) != s.groupString || !detail::InCode(img, s.enumToToken) ||
        !detail::InCode(img, s.tokenToEnum) || !detail::InCode(img, s.groupString)) {
        error = "the outliner settings' token and title calls don't agree";
        return false;
    }
    if (detail::U32(title + 11) != groupType) {
        error = "COutlinerGroup::GetTitle: the group type isn't at the offset GetGroupType reads";
        return false;
    }
    s.groupTitle = title;
    s.initPostRead = init;
    s.tabMap = RelTarget(init + 59, init + 63) - 8;
    s.customGroups = RelTarget(forTab + 33, forTab + 37);
    if (RelTarget(forTab + 45, forTab + 49) != s.tabMap + 0x30) {
        error = "DefaultTabToGroupsMap: InitPostRead and GetGroupsForTab disagree";
        return false;
    }
    return LocateWarsToken(img, s.warsToken, error);
}

// --- The entry's own window (the UI mods) -----------------------------------------------------
// COutlinerMemberMegastructure's constructor names its GUI type, then calls
// COutlinerMember::COutlinerMember(this, idler, const CString* type). For our entries the call
// goes through ours, which passes kEntryWindow instead when a UI mod defines it (re/outliner_wars.md).
constexpr char kEntryWindow[] = "sef_outliner_wars_entry_window";

struct WindowLocations {
    uint8_t* memberBaseCall = nullptr; // the E8 call to COutlinerMember::COutlinerMember
    size_t guiTypes = 0;               // CGui: the GUI types; its vtable +8 finds one by name, or null  +0x110
    size_t idlerGui = 0;               // CInGameIdler: CGui*                             +0xf0
    size_t memberWindow = 0;           // COutlinerMember: its window; finds children by name (kGuiFindButton)  +0x70
};

// The UI mods' header backgrounds: one is shown behind a war's title, the other behind a section's
// heading, when the entry is built from kEntryWindow.
constexpr char kWarHeader[] = "sef_war_header";
constexpr char kSectionHeader[] = "sef_section_header";
// CGuiObject's typed child lookups by name (CString*): 0xc0 a button (COutlinerMember's ctor and
// UpdateBackground find "background"), 0xd0 an instant text box ("name", "system"), 0xe0 an icon.
// A name not found, or of another type, gives a shared stand-in, never null.
constexpr size_t kGuiFindButton = 0xc0;

// The entry's ctor, finding "system": mov rcx,[rsi+window]; mov rax,[rcx]; mov r8,[rax+0xd0].
constexpr char kMemberWindow[] = "48 8B 4E ?? 48 8B 01 4C 8B 80 D0 00 00 00";

// The call: lea r8,[rbp+name]; mov rdx,rbx; mov rcx,rsi; call (+10).
constexpr char kMemberBaseCall[] = "4C 8D 45 ?? 48 8B D3 48 8B CE E8";
// The name's first 16 bytes, copied with movups xmm0,[rip+text].
constexpr char kMemberName[] = "0F 10 05 ?? ?? ?? ?? 0F 11 00";
// CGui::GetGuiType(gui, name): lea rbx,[rcx+types] (+13); call [rax+8]; a missing type is logged
// and replaced, so we ask the types ourselves.
constexpr char kGetGuiType[] =
    "48 89 5C 24 10 57 48 83 EC 40 48 8D 99 ?? ?? ?? ?? 48 8B FA 48 8B 03 48 8B CB FF 50 08 48 85 C0 0F 85";

// COutlinerListViewBase::Reload, before GetGuiType("outliner_min_size"): mov rax,[rbx+idler];
// mov rdi,[rax+gui] (+10).
constexpr char kIdlerGui[] = "48 8B 83 ?? ?? ?? ?? 48 8B B8 ?? ?? ?? ??";

// `l`: LocateOutliner's results (the entry's constructor, the list view's Reload and idler).
inline bool LocateEntryWindow(const locate::Image& img, const Locations& l, WindowLocations& w, std::string& error) {
    uint8_t* memberCtor = l.memberCtor;
    using namespace locate;
    uint8_t* call = detail::Within(memberCtor, 0x100, kMemberBaseCall);
    uint8_t* name = detail::Within(memberCtor, 0x100, kMemberName);
    static const char kGameName[] = "outliner_member_megastructure_entry_window";
    if (!call || !name || name > call || memcmp(RelTarget(name + 3, name + 7), kGameName, 16) != 0 ||
        !detail::InCode(img, RelTarget(call + 11, call + 15))) {
        error = "COutlinerMemberMegastructure's constructor: the base constructor's call not found";
        return false;
    }
    uint8_t* types = FindOne(img, "CGui::GetGuiType", kGetGuiType, error);
    if (!types)
        return false;
    w.memberBaseCall = call + 10;
    w.guiTypes = detail::U32(types + 13);
    for (uint8_t* p : FindAll(l.listReload, l.listReload + 0x200, Parse(kIdlerGui), 4)) {
        if (detail::U32(p + 3) == l.listIdler) {
            w.idlerGui = detail::U32(p + 10);
            break;
        }
    }
    if (!w.idlerGui || w.idlerGui > 0x1000 || !w.guiTypes || w.guiTypes > 0x1000) {
        error = "COutlinerListViewBase::Reload: the idler's CGui not found";
        return false;
    }
    uint8_t* window = detail::Within(memberCtor, 0x400, kMemberWindow);
    if (!window || window < call) {
        error = "COutlinerMemberMegastructure's constructor: the window's lookup not found";
        return false;
    }
    w.memberWindow = window[3];
    return true;
}

// --- Opening a war's window ---------------------------------------------------------------------
// The member's right click (by default FocusCamera, like its double click) on a war's title opens
// the war's window the way the diplomacy view's war list does (CWarOverviewList::OnItemClick):
// the war checks itself (its interface at +0x18, slot 1), then
//   CInGameIdler::CloseTopBarViews(g_CurrentInGameIdler);
//   CWarOverview::ShowForWar(g_CurrentInGameIdler->views[0x1b], war);
constexpr size_t kMemberRightClick = 24; // OnRightClick(member)

struct WarWindowLocations {
    uint8_t** idler = nullptr;      // g_CurrentInGameIdler
    uint8_t* closeTopBar = nullptr; // CInGameIdler::CloseTopBarViews(idler)
    uint8_t* showForWar = nullptr;  // CWarOverview::ShowForWar(view, CWar*)
    size_t overview = 0;            // CInGameIdler: the CWarOverview*        +0xba0
    size_t warCheck = 0;            // CWar: the interface whose slot 1 says the war is real  +0x18
    size_t warCheckSlot = 0;        // its byte offset                                         +8
};

// OnItemClick's end: cmp [rbx+id],eax; je; mov rbx,[null war]; then from q = +12: mov rax,[rbx+check];
// lea rcx,[rbx+check]; call [rax+slot]; test al,al; je; mov rcx,[idler] (q+15); call CloseTopBarViews
// (q+22); mov rcx,[idler] (q+27); mov rdx,rbx; mov rcx,[rcx+overview] (q+37); add rsp,20; pop rbx;
// jmp ShowForWar (q+49).
constexpr char kWarListClick[] = "39 43 ?? 74 ?? 48 8B 1D ?? ?? ?? ?? 48 8B 43 ?? 48 8D 4B ?? FF 50 ?? 84 C0 74 ?? "
                                 "48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 8B D3 48 8B 89 ?? ?? ?? ?? "
                                 "48 83 C4 20 5B E9";

inline bool LocateWarWindow(const locate::Image& img, const Locations& l, WarWindowLocations& w, std::string& error) {
    using namespace locate;
    uint8_t* p = FindOne(img, "CWarOverviewList::OnItemClick", kWarListClick, error);
    if (!p)
        return false;
    uint8_t* q = p + 12; // mov rax,[rbx+check]
    uint8_t* idler = RelTarget(q + 18, q + 22);
    if (p[2] != l.warId || q[3] != q[7] || idler != RelTarget(q + 30, q + 34)) {
        error = "CWarOverviewList::OnItemClick: the war id or the idler disagree";
        return false;
    }
    w.idler = reinterpret_cast<uint8_t**>(idler);
    w.closeTopBar = RelTarget(q + 23, q + 27);
    w.showForWar = RelTarget(q + 50, q + 54);
    w.overview = detail::U32(q + 40);
    w.warCheck = q[3];
    w.warCheckSlot = q[10];
    if (!detail::InCode(img, w.closeTopBar) || !detail::InCode(img, w.showForWar) || w.overview > 0x4000) {
        error = "CWarOverviewList::OnItemClick: its calls are not in the code";
        return false;
    }
    // The member's right click: mov rax,[rcx]; rex jmp [rax+FocusCamera's slot].
    const uint8_t* right = detail::Fn(img, l.memberVtbl[kMemberRightClick]);
    if (!right || !MatchAt(right, Parse("48 8B 01 48 FF A0")) || detail::U32(right + 6) != kMemberFocus * 8) {
        error = "the outliner member's right click is not FocusCamera";
        return false;
    }
    return true;
}

} // namespace outlinerwars
