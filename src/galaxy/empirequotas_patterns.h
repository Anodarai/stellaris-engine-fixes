// [empire_quotas]: where a new galaxy's random empires get their government (re/empire_quotas.md).
//
// CGalaxyGenerator::GenerateFromRandomScenario and GenerateFromStaticScenario both call, in order,
// CalcDesignsForEmpires, GenerateEmpireSpeciesClasses, RandomizeEmpireGovernments(n, nAdvanced,
// nNomads, CCrudeRandom*, SGalaxyGenerationMetaData*) and GenerateEmpireSpecies (GOG 4.5.2 names;
// 4.6.2 Steam 140a9c480, called at 140aa0758 and 140aa0eaa). The metadata holds the empire designs
// (an array at +0x80, 0xcc0 bytes each, _bRandomized at +0x80) and the species class each empire was
// given (an array of CSpeciesClass* at +0x38, read again by GenerateEmpireSpecies).
//
// For each randomized design RandomizeEmpireGovernments builds a CGovernmentRestrictionsSolver whose
// _Config (an SEthicGovernmentConfiguration) has the species class and nothing else, and runs
//
//   BA 0A 00 00 00          mov edx,0Ah
//   44 8B C2                mov r8d,edx
//   48 8D 8D <solver>       lea rcx,[rbp+solver]
//   E8 ....                 call CGovernmentRestrictionsSolver::RunStateMachine   <- hooked
//   84 C0 / 0F 84 ....      test al,al / jz
//   49 8D 8E <d.ethics>     lea rcx,[r14+design ethics]
//   48 8D 95 <ethics>       lea rdx,[rbp+solver._Config._Ethics]
//   E8 ....                 call CPdxArray::operator=
//   48 8B 85 <authority>    mov rax,[rbp+solver._Config._pAuthority]
//   49 89 86 <d.authority>  mov [r14+...],rax
//   49 8D 8E <d.civics>     lea rcx,[r14+design civics]
//   48 8D 95 <civics>       lea rdx,[rbp+solver._Config._Civics]
//   E8 ....                 call CPdxArray::operator=
//   48 8B 8D <origin>       mov rcx,[rbp+solver._Config._pOrigin]
//   49 89 8E <d.origin>     mov [r14+...],rcx
//
// which fills the rest at random and copies the result into the design. The solver's first state,
// DoStart, takes restrictions from whatever authority, civics, origin and species class _Config
// already has and lists the ethics, authorities and origins the rest may come from
// (_PreferredEthics, _PotentialEthics, _PotentialAuthorities, _PotentialOrigins, in that order,
// CPdxArrays of 0x18 bytes). Civics are drawn one at a time by ChooseCivicForFilling in DoFillCivics.
// So a rule's parts are filled into _Config before RunStateMachine and its exclusions are taken out
// of those lists after DoStart, and out of each civic drawn.
//
// While the authority, ethics or origin is still open, the Deduce states run a copy of the solver to
// the end and take its _Config. The copy fills civics before all ethics are in, and DoFillCivics
// first drops every civic in _Config whose `possible` fails, so a required civic that needs an ethic
// not yet drawn (fanatic purifiers: militarist or spiritualist) is lost there and the copy draws
// others in its place. So the required civics are also put back on each DoFillCivics call, through
// its one call in HandleState.
//
// Matched on Steam 4.6.2 only: 4.6.0 and 4.6.1 match the solver call but were compiled differently
// inside the solver.
#pragma once

#include <string>
#include <vector>

#include "../core/locate.h"

namespace empirequotas {

// RandomizeEmpireGovernments' RunStateMachine call and what follows it (matches 4.6.0-4.6.2).
constexpr char kSolve[] =
    "BA 0A 00 00 00 44 8B C2 48 8D 8D ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? "
    "49 8D 8E ?? ?? ?? ?? 48 8D 95 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 85 ?? ?? ?? ?? 49 89 86 ?? ?? ?? ?? "
    "49 8D 8E ?? ?? ?? ?? 48 8D 95 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 8D ?? ?? ?? ?? 49 89 8E";
constexpr size_t kSolveSolver = 11, kSolveCall = 15, kSolveEthics = 38, kSolveAuthority = 50, kSolveCivics = 71,
                 kSolveOrigin = 83;

// The per-design loop: the designs, the species classes, the design's _bRandomized.
//   4D 8B B2 <designs>  mov r14,[r10+80h] / 4D 03 F0 add r14,r8 / 49 8B 42 <classes> mov rax,[r10+38h]
//   4C 8B 2C 02 mov r13,[rdx+rax] / 41 3B ?? cmp / 0F 9C C0 setl al / 41 80 BE <flag> 00 cmp byte [r14+80h],0
constexpr char kLoop[] = "4D 8B B2 ?? ?? ?? ?? 4D 03 F0 49 8B 42 ?? 4C 8B 2C 02 41 3B ?? 0F 9C C0 41 80 BE ?? ?? ?? ?? 00 0F 84";
constexpr size_t kLoopDesigns = 3, kLoopClasses = 13, kLoopFlag = 27;

// The loop's step: inc ecx / mov [rsp+?],ecx / add r8,<design size> / mov [rbp+?],r8 / add rdx,8.
constexpr char kStride[] = "FF C1 89 4C 24 ?? 49 81 C0 ?? ?? ?? ?? 4C 89 45 ?? 48 83 C2 08";
constexpr size_t kStrideSize = 9;

// The first CPdxArray<T*>::InsertAt(array, index, source, count) call: (arr, 0, nullptr, 0).
constexpr char kInsertAt[] = "45 33 C9 45 33 C0 33 D2 48 8D 4D ?? E8";
constexpr size_t kInsertAtCall = 12;

// The nomad flags' shuffle: mov rdx,[rbp+random] / lea rcx,[rsp+flags] / call
// NArrayUtil::ShuffleArray<CPdxArray<bool,int>,CCrudeRandom>. Before it, the first num_nomad_empires
// of the random designs after the humans' are flagged nomadic; it shuffles those flags.
constexpr char kNomadShuffle[] = "48 8B 95 ?? ?? ?? ?? 48 8D 4C 24 ?? E8";
constexpr size_t kNomadShuffleCall = 12;
// mov r11,[_DLCMask] / shr r11,22h / and r11b,1: without that DLC no nomads are flagged or shuffled.
constexpr char kNomadDlc[] = "4C 8B 1D ?? ?? ?? ?? 49 C1 EB 22 41 80 E3 01";
constexpr int kNomadDlcBit = 0x22, kMachineAgeDlcBit = 0x19; // NGameDLC::GetDLCFromName

// CountHumanEmpiresToSpawn, the function's first call: mov rax,[rax+90h] / mov [rbp+?],rax / call.
constexpr char kHumans[] = "48 8B 80 ?? ?? ?? ?? 48 89 45 ?? E8";
constexpr size_t kHumansCall = 11;

// DoStart: the potential origins (Append), potential ethics (InsertAtEmplace at the end) and preferred
// ethics (FilterExpensiveEthics).
constexpr char kStartEthics[] = "49 8D 8E ?? ?? ?? ?? 4C 8D 84 24 ?? ?? ?? ?? 8B 51 14 E8";
constexpr char kStartOrigins[] = "49 8D 8E ?? ?? ?? ?? 48 8D 94 24 ?? ?? ?? ?? E8";
constexpr char kStartPreferred[] = "4D 8D 86 ?? ?? ?? ?? 8B D0 E8 ?? ?? ?? ?? 49 8D BE";
// The Deduce states' solver copy and take-back (DeduceAuthority and DeduceOrigin share them):
//   mov rdx,rbx / lea rcx,[rsp+copy] / call CGovernmentRestrictionsSolver(copy) / nop / mov byte [rbp+?],1
//   lea rcx,[rbx+10h] / lea rdx,[rsp+copy._Config] / call SEthicGovernmentConfiguration::operator= / nop /
//   lea rcx,[rsp+copy] / call ~CGovernmentRestrictionsSolver
// SEF uses them to run a copy taken before a rule's parts went in when the rule's solve fails, so the empire
// gets the game's own government rather than none.
constexpr char kSolverCopy[] = "48 8B D3 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 90 C6 85 ?? ?? ?? ?? 01";
constexpr size_t kSolverCopyCall = 8;
constexpr char kSolverTake[] = "48 8D 4B 10 48 8D 54 24 ?? E8 ?? ?? ?? ?? 90 48 8D 4C 24 ?? E8";
constexpr size_t kSolverTakeAssign = 9, kSolverTakeDestroy = 20;

// A game database's objects: mov rax,[db] / mov r?,[rax+objects] / movsxd rax,[rax+count].
constexpr char kDatabase[] = "48 8B 05 ?? ?? ?? ?? ?? 8B ?? ?? 48 63 40 ??";
constexpr size_t kDatabaseObjects = 10, kDatabaseCount = 14;

// DoFillCivics' draw: mov edx,ebp / mov rcx,r15 / call ChooseCivicForFilling / then IsValid on it.
constexpr char kCivicDraw[] = "8B D5 49 8B CF E8 ?? ?? ?? ?? 48 8B C8 4C 8B E0 48 8B 10 FF 52 08 84 C0 0F 84";
constexpr size_t kCivicDrawCall = 5;

// CSpecies::GetRandomClass: mov r15,[TGameDatabase<CSpeciesClassDatabase>::_pInstance] / ... / movsxd r13,[r15+count].
constexpr char kSpeciesClasses[] = "4C 8B 3D ?? ?? ?? ?? 4C 89 7D ?? 4D 63 6F ?? 44 89 6D";
constexpr size_t kSpeciesClassesCount = 14;

// A game database: TGameDatabase<T>::_pInstance and where its objects are.
struct Database {
    uint8_t** instance = nullptr; // the global
    uint32_t objects = 0;         // CPdxArray<T*>: data pointer
    uint32_t count = 0;           // and count
};

struct Locations {
    // RandomizeEmpireGovernments
    uint8_t* randomize = nullptr;
    std::vector<uint8_t*> randomizeCalls; // its callers' call instructions
    uint8_t* solveCall = nullptr;        // its RunStateMachine call
    uint8_t* insertAt = nullptr;         // CPdxArray<T*>::InsertAt
    uint8_t* countHumans = nullptr;      // CountHumanEmpiresToSpawn
    uint8_t* nomadShuffleCall = nullptr; // its ShuffleArray call on the nomad flags
    const uint64_t* dlcMask = nullptr;
    uint32_t designs = 0, classes = 0, randomizedFlag = 0, designSize = 0;
    // Solver offsets (from the solver's start)
    uint32_t ethics = 0, authority = 0, civics = 0, origin = 0;
    uint32_t preferredEthics = 0, potentialEthics = 0, potentialAuthorities = 0, potentialOrigins = 0;
    // DoStart and its call; ChooseCivicForFilling's call in DoFillCivics
    uint8_t* doStart = nullptr;
    uint8_t* doStartCall = nullptr;
    uint8_t* civicDrawCall = nullptr;
    uint8_t* fillCivicsCall = nullptr; // HandleState's DoFillCivics call
    uint8_t* solverCopy = nullptr;     // CGovernmentRestrictionsSolver(dst, src), the copy constructor
    uint8_t* configAssign = nullptr;   // SEthicGovernmentConfiguration::operator=(dst, src)
    uint8_t* solverDestroy = nullptr;  // ~CGovernmentRestrictionsSolver
    Database civicsDb, ethicsDb, authoritiesDb, speciesClassesDb;
};

namespace detail {

// Every E8 call in code whose target is `target`.
inline std::vector<uint8_t*> CallsTo(const locate::Image& img, const uint8_t* target, size_t limit = 16) {
    std::vector<uint8_t*> out;
    for (const locate::Section& s : img.code) {
        for (uint8_t* p = s.begin; p + 5 <= s.end && out.size() < limit; ++p) {
            p = static_cast<uint8_t*>(memchr(p, 0xE8, s.end - 5 - p + 1));
            if (!p)
                break;
            if (locate::RelTarget(p + 1, p + 5) == target)
                out.push_back(p);
        }
    }
    return out;
}

inline uint8_t* CallTarget(uint8_t* call) { return call[0] == 0xE8 ? locate::RelTarget(call + 1, call + 5) : nullptr; }

inline uint32_t Disp(const uint8_t* p) { return static_cast<uint32_t>(locate::Disp32(p)); }

// The one match of `pattern` inside [fn, fn + size) (from fn's start to the next 512 KB at most).
inline uint8_t* FindIn(uint8_t* fn, size_t size, const char* what, const char* pattern, std::string& error) {
    return locate::FindWithin(fn, size, what, pattern, error);
}

} // namespace detail

// --- The setup screen's tab (empirequotas_tab.inl) --------------------------------------------

// CGameSetupGalaxyView's constructor: CGuiView("gamesetup_setupview"), then its three vtables.
constexpr char kSetupView[] =
    "48 8D 15 ?? ?? ?? ?? E8 ?? ?? ?? ?? 90 48 8D 05 ?? ?? ?? ?? 48 89 06 48 8D 05 ?? ?? ?? ?? 48 89 46 38 "
    "48 8D 05 ?? ?? ?? ?? 48 89 46 40 48 89 9E 98 00 00 00 48 89 BE A0 00 00 00";
constexpr size_t kSetupViewName = 3, kSetupViewVtable = 16, kSetupViewUpdateSlot = 0x20;
constexpr char kSetupViewWindow[] = "gamesetup_setupview";
// Its Update: the settings list's update (+0x108), then the AI empires preview.
constexpr char kSetupViewUpdate[] =
    "40 53 48 83 EC 20 48 8B D9 48 8B 89 ?? ?? 00 00 48 85 C9 74 09 48 8B 01 FF 90 08 01 00 00";
// CMPGameSetupView's constructor: CGuiView("mp_game_setup") at +0x10, CGameSetup, then the vtables.
constexpr char kLobbyView[] =
    "48 8D 15 ?? ?? ?? ?? 48 83 C1 10 E8 ?? ?? ?? ?? 90 48 8D 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 90 "
    "48 8D 05 ?? ?? ?? ?? 48 89 06 48 8D 05 ?? ?? ?? ?? 48 89 46 10 48 8D 05 ?? ?? ?? ?? 48 89 46 48";
constexpr size_t kLobbyViewName = 3, kLobbyViewVtable = 43;
constexpr char kLobbyViewWindow[] = "mp_game_setup";
// Its Update (of the CGuiView part): CGameSetup's update first; later the players are counted:
//   mov r11,[g_CurrentGameState]; movsxd r12,[r11+count]; mov rbx,r12; test r12d,r12d; jle
constexpr char kLobbyViewUpdate[] = "40 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? "
                                    "4C 8B F1 33 F6 44 8B E6 89 B5 ?? ?? ?? ?? 48 81 C1 ?? ?? ?? ?? E8";
constexpr char kLobbyHumans[] = "4C 8B 1D ?? ?? ?? ?? 4D 63 63 ?? 49 8B DC 45 85 E4 0F 8E";
// DoStart's checks, which say what the game may pick at random:
//   civics: test byte [rbx+isOrigin],1 / jz / IsPlayable(civic) / ... / cmp byte [rbx+hidden],0 / jnz /
//           mov rcx,[rbx+potential]
constexpr char kStartCivic[] =
    "F6 83 ?? ?? ?? ?? 01 0F 84 ?? ?? ?? ?? 48 8B CB E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 48 8B CB E8 ?? ?? ?? ?? "
    "84 C0 0F 85 ?? ?? ?? ?? 41 38 6E 0A 75 ?? 40 38 6B ?? 0F 85 ?? ?? ?? ?? 48 8B 8B ?? ?? ?? ??";
constexpr size_t kStartCivicOrigin = 2, kStartCivicPlayable = 16, kStartCivicHidden = 54, kStartCivicPotential = 64;
//   ethics: IsPlayable(ethic, country)
constexpr char kStartEthic[] = "49 8B 96 ?? ?? ?? ?? 48 8B CB E8 ?? ?? ?? ?? 84 C0 0F 84";
constexpr size_t kStartEthicPlayable = 10;
//   authorities: IsPlayable(authority) / jz / ... / cmp byte [r15+hidden],0 / jnz / mov rcx,[r15+potential]
constexpr char kStartAuthority[] =
    "4D 8B 7D 00 49 8B CF E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 41 80 7E 0A 00 0F 85 ?? ?? ?? ?? "
    "41 80 7F ?? 00 0F 85 ?? ?? ?? ?? 49 8B 8F ?? ?? ?? ??";
constexpr size_t kStartAuthorityPlayable = 7, kStartAuthorityHidden = 34, kStartAuthorityPotential = 45;
// CSpecies::GetRandomClass' loop: CSpeciesClass::IsRandomized(class, null country).
constexpr char kRandomClass[] = "49 8B 47 ?? 4E 8B 3C 28 33 D2 49 8B CF E8 ?? ?? ?? ?? 84 C0 0F 84";
constexpr size_t kRandomClassCall = 13;
// PdxLocalize(CString* out, const {text, size, flag}*) and the string's destructor, as one label sets
// its text (the same code as fleetautomation::kToggleLabel, which has it in its context).
constexpr char kLocalize[] =
    "48 8B 9F ?? ?? ?? ?? 41 8B 45 20 49 83 7E 18 10 72 03 4D 8B 36 4C 89 75 ?? 89 45 ?? C6 45 ?? 00 0F 28 45 ?? "
    "66 0F 7F 45 ?? 48 8D 55 ?? 48 8D 4D ?? E8 ?? ?? ?? ?? 90 48 8B D0 48 8B CB E8 ?? ?? ?? ?? 90 48 8D 4D ?? E8";
constexpr size_t kLocalizeCall = 49, kLocalizeDestroy = 71;

struct TabLocations {
    uintptr_t* updateSlot = nullptr; // CGameSetupGalaxyView's vtable: Update
    uint8_t* update = nullptr;
    uint8_t* localize = nullptr;
    uint8_t* destroyString = nullptr;
    uint8_t* civicPlayable = nullptr;     // bool(civic)
    uint8_t* authorityPlayable = nullptr; // bool(authority)
    uint8_t* ethicPlayable = nullptr;     // bool(ethic, country or null)
    uint8_t* classRandomized = nullptr;   // bool(class, country or null)
    uint32_t civicIsOrigin = 0;           // bit 0 of this byte
    uint32_t hidden = 0;                  // civics and authorities: not listed in the empire designer
    uint32_t civicPotential = 0, authorityPotential = 0; // CGovernmentRestrictions*
};

// The multiplayer lobby's screen (CMPGameSetupView).
struct LobbyLocations {
    uintptr_t* updateSlot = nullptr; // the vtable of its CGuiView: Update
    uint8_t* update = nullptr;
    uint8_t* const* gameState = nullptr; // g_CurrentGameState
    uint32_t humanCount = 0;             // its players
};

inline bool LocateLobby(const locate::Image& img, LobbyLocations& out, std::string& error) {
    uint8_t* view = locate::FindOne(img, "CMPGameSetupView's constructor", kLobbyView, error);
    if (!view)
        return false;
    const uint8_t* name = locate::RelTarget(view + kLobbyViewName, view + kLobbyViewName + 4);
    if (memcmp(name, kLobbyViewWindow, sizeof(kLobbyViewWindow)) != 0) {
        error = "CMPGameSetupView's constructor names another window";
        return false;
    }
    uint8_t* vtable = locate::RelTarget(view + kLobbyViewVtable, view + kLobbyViewVtable + 4);
    out.updateSlot = reinterpret_cast<uintptr_t*>(vtable + kSetupViewUpdateSlot);
    for (uint8_t* u : locate::FindInCode(img, kLobbyViewUpdate, 16))
        if (*out.updateSlot == img.pointerBase + static_cast<uintptr_t>(u - img.base))
            out.update = u;
    if (!out.update) {
        error = "CMPGameSetupView::Update is not in its vtable";
        return false;
    }
    uint8_t* humans = detail::FindIn(out.update, 0x600, "CMPGameSetupView::Update's player count", kLobbyHumans, error);
    if (!humans)
        return false;
    out.gameState = reinterpret_cast<uint8_t* const*>(locate::RelTarget(humans + 3, humans + 7));
    out.humanCount = humans[10];
    return true;
}

// After Locate(): `quotas` has DoStart and the species class database.
inline bool LocateTab(const locate::Image& img, const Locations& quotas, TabLocations& out, std::string& error) {
    using detail::CallTarget;
    using detail::Disp;
    uint8_t* view = locate::FindOne(img, "CGameSetupGalaxyView's constructor", kSetupView, error);
    if (!view)
        return false;
    const uint8_t* name = locate::RelTarget(view + kSetupViewName, view + kSetupViewName + 4);
    if (memcmp(name, kSetupViewWindow, sizeof(kSetupViewWindow)) != 0) {
        error = "CGameSetupGalaxyView's constructor names another window";
        return false;
    }
    uint8_t* vtable = locate::RelTarget(view + kSetupViewVtable, view + kSetupViewVtable + 4);
    out.updateSlot = reinterpret_cast<uintptr_t*>(vtable + kSetupViewUpdateSlot);
    std::vector<uint8_t*> updates = locate::FindInCode(img, kSetupViewUpdate, 16);
    for (uint8_t* u : updates)
        if (*out.updateSlot == img.pointerBase + static_cast<uintptr_t>(u - img.base))
            out.update = u;
    if (!out.update) {
        error = "CGameSetupGalaxyView::Update is not in its vtable";
        return false;
    }
    constexpr size_t span = 0x800;
    uint8_t* civic = detail::FindIn(quotas.doStart, span, "DoStart's origin checks", kStartCivic, error);
    uint8_t* ethic = civic ? detail::FindIn(quotas.doStart, span, "DoStart's ethic check", kStartEthic, error) : nullptr;
    uint8_t* authority =
        ethic ? detail::FindIn(quotas.doStart, span, "DoStart's authority checks", kStartAuthority, error) : nullptr;
    uint8_t* cls = authority ? locate::FindOne(img, "GetRandomClass' class check", kRandomClass, error) : nullptr;
    if (!cls)
        return false;
    out.civicIsOrigin = Disp(civic + kStartCivicOrigin);
    out.civicPlayable = CallTarget(civic + kStartCivicPlayable);
    out.hidden = civic[kStartCivicHidden];
    out.civicPotential = Disp(civic + kStartCivicPotential);
    out.ethicPlayable = CallTarget(ethic + kStartEthicPlayable);
    out.authorityPlayable = CallTarget(authority + kStartAuthorityPlayable);
    out.authorityPotential = Disp(authority + kStartAuthorityPotential);
    out.classRandomized = CallTarget(cls + kRandomClassCall);
    if (authority[kStartAuthorityHidden] != out.hidden || !out.civicPlayable || !out.ethicPlayable ||
        !out.authorityPlayable || !out.classRandomized) {
        error = "DoStart's checks look wrong";
        return false;
    }
    // Every copy of the label code must call the same two functions.
    for (uint8_t* p : locate::FindInCode(img, kLocalize, 8)) {
        uint8_t* localize = CallTarget(p + kLocalizeCall);
        uint8_t* destroy = CallTarget(p + kLocalizeDestroy);
        if ((out.localize && localize != out.localize) || (out.destroyString && destroy != out.destroyString)) {
            error = "PdxLocalize: its matches call different functions";
            return false;
        }
        out.localize = localize;
        out.destroyString = destroy;
    }
    if (!out.localize || !out.destroyString) {
        error = "PdxLocalize: not found";
        return false;
    }
    return true;
}

inline bool Locate(const locate::Image& img, Locations& out, std::string& error) {
    using detail::Disp;
    // RandomizeEmpireGovernments: its solver call, then the function around it.
    uint8_t* solve = locate::FindOne(img, "RandomizeEmpireGovernments' solver call", kSolve, error);
    if (!solve)
        return false;
    out.solveCall = solve + kSolveCall;
    uint32_t solver = Disp(solve + kSolveSolver);
    auto field = [&](size_t at) { return Disp(solve + at) - solver; };
    out.ethics = field(kSolveEthics);
    out.authority = field(kSolveAuthority);
    out.civics = field(kSolveCivics);
    out.origin = field(kSolveOrigin);
    if (out.authority != out.ethics + 0x18 || out.civics != out.authority + 8 || out.origin != out.civics + 0x18) {
        error = "the solver's configuration has an unexpected layout";
        return false;
    }
    out.randomize = locate::FunctionStart(img, solve);
    if (!out.randomize || solve - out.randomize > 0x2000) {
        error = "RandomizeEmpireGovernments' start not found";
        return false;
    }
    size_t span = static_cast<size_t>(solve - out.randomize) + 0x800;
    uint8_t* loop = detail::FindIn(out.randomize, span, "RandomizeEmpireGovernments' design loop", kLoop, error);
    uint8_t* stride = loop ? detail::FindIn(out.randomize, span, "the design loop's step", kStride, error) : nullptr;
    uint8_t* insert = stride ? detail::FindIn(out.randomize, span, "CPdxArray::InsertAt", kInsertAt, error) : nullptr;
    uint8_t* humans = insert ? detail::FindIn(out.randomize, 0x80, "CountHumanEmpiresToSpawn", kHumans, error) : nullptr;
    uint8_t* shuffle =
        humans ? detail::FindIn(out.randomize, span, "the nomad flags' shuffle", kNomadShuffle, error) : nullptr;
    uint8_t* dlc = shuffle ? detail::FindIn(out.randomize, span, "the nomads' DLC check", kNomadDlc, error) : nullptr;
    if (!dlc)
        return false;
    out.dlcMask = reinterpret_cast<const uint64_t*>(dlc + 7 + static_cast<int32_t>(Disp(dlc + 3)));
    out.nomadShuffleCall = shuffle + kNomadShuffleCall;
    out.designs = Disp(loop + kLoopDesigns);
    out.classes = loop[kLoopClasses];
    out.randomizedFlag = Disp(loop + kLoopFlag);
    out.designSize = Disp(stride + kStrideSize);
    out.insertAt = detail::CallTarget(insert + kInsertAtCall);
    out.countHumans = detail::CallTarget(humans + kHumansCall);
    if (out.designSize < 0x400 || out.designSize > 0x4000 || out.randomizedFlag >= out.designSize || !out.insertAt ||
        !out.countHumans) {
        error = "RandomizeEmpireGovernments' design loop looks wrong";
        return false;
    }
    out.randomizeCalls = detail::CallsTo(img, out.randomize);
    if (out.randomizeCalls.size() != 2) {
        error = "RandomizeEmpireGovernments has " + std::to_string(out.randomizeCalls.size()) + " callers, not 2";
        return false;
    }

    // The solver's DoStart: candidate lists and the databases.
    uint8_t* ethics = locate::FindOne(img, "the solver's potential ethics", kStartEthics, error);
    if (!ethics)
        return false;
    out.doStart = locate::FunctionStart(img, ethics);
    if (!out.doStart || ethics - out.doStart > 0x1000) {
        error = "the solver's DoStart not found";
        return false;
    }
    size_t startSpan = static_cast<size_t>(ethics - out.doStart) + 0x400;
    uint8_t* origins = detail::FindIn(out.doStart, startSpan, "the solver's potential origins", kStartOrigins, error);
    uint8_t* preferred =
        origins ? detail::FindIn(out.doStart, startSpan, "the solver's preferred ethics", kStartPreferred, error) : nullptr;
    if (!preferred)
        return false;
    out.potentialEthics = Disp(ethics + 3);
    out.potentialOrigins = Disp(origins + 3);
    out.preferredEthics = Disp(preferred + 3);
    out.potentialAuthorities = out.potentialEthics + 0x18;
    if (out.preferredEthics + 0x18 != out.potentialEthics || out.potentialOrigins != out.potentialEthics + 0x30) {
        error = "the solver's candidate lists have an unexpected layout";
        return false;
    }
    std::vector<uint8_t*> dbs =
        locate::FindAll(out.doStart, out.doStart + startSpan + 0x400, locate::Parse(kDatabase), 8, 0);
    if (dbs.size() < 3) {
        error = "the solver's databases not found";
        return false;
    }
    Database* order[3] = {&out.civicsDb, &out.ethicsDb, &out.authoritiesDb}; // DoStart reads them in this order
    for (int i = 0; i < 3; ++i) {
        order[i]->instance = reinterpret_cast<uint8_t**>(locate::RelTarget(dbs[i] + 3, dbs[i] + 7));
        order[i]->objects = dbs[i][kDatabaseObjects];
        order[i]->count = dbs[i][kDatabaseCount];
    }
    std::vector<uint8_t*> startCalls = detail::CallsTo(img, out.doStart);
    if (startCalls.size() != 1) {
        error = "the solver's DoStart has " + std::to_string(startCalls.size()) + " calls, not 1";
        return false;
    }
    out.doStartCall = startCalls[0];

    uint8_t* draw = locate::FindOne(img, "DoFillCivics' civic draw", kCivicDraw, error);
    uint8_t* species = draw ? locate::FindOne(img, "the species class database", kSpeciesClasses, error) : nullptr;
    if (!species)
        return false;
    out.civicDrawCall = draw + kCivicDrawCall;
    uint8_t* fill = locate::FunctionStart(img, draw, true); // the draw is in a chained part
    std::vector<uint8_t*> fillCalls = fill && draw - fill < 0x400 ? detail::CallsTo(img, fill) : std::vector<uint8_t*>{};
    if (fillCalls.size() != 1) {
        error = "DoFillCivics has " + std::to_string(fillCalls.size()) + " calls, not 1";
        return false;
    }
    out.fillCivicsCall = fillCalls[0];

    // The solver's copy constructor, _Config assignment and destructor: every match must agree.
    auto agree = [&](const char* what, const char* pattern, size_t at, uint8_t*& into) {
        std::vector<uint8_t*> hits = locate::FindInCode(img, pattern, 8);
        into = nullptr;
        for (uint8_t* h : hits) {
            uint8_t* t = detail::CallTarget(h + at);
            if (!t || (into && t != into)) {
                error = std::string(what) + ": its matches call different functions";
                into = nullptr;
                return false;
            }
            into = t;
        }
        if (!into)
            error = std::string(what) + ": not found";
        return into != nullptr;
    };
    if (!agree("the solver's copy", kSolverCopy, kSolverCopyCall, out.solverCopy) ||
        !agree("the solver copy's take-back", kSolverTake, kSolverTakeAssign, out.configAssign) ||
        !agree("the solver copy's destructor", kSolverTake, kSolverTakeDestroy, out.solverDestroy))
        return false;
    out.speciesClassesDb.instance = reinterpret_cast<uint8_t**>(locate::RelTarget(species + 3, species + 7));
    out.speciesClassesDb.objects = out.civicsDb.objects; // every TGameDatabase keeps them in the same place
    out.speciesClassesDb.count = species[kSpeciesClassesCount];
    if (out.speciesClassesDb.count != out.civicsDb.count || out.ethicsDb.objects != out.civicsDb.objects ||
        out.authoritiesDb.objects != out.civicsDb.objects) {
        error = "the game databases have an unexpected layout";
        return false;
    }
    return true;
}

} // namespace empirequotas
