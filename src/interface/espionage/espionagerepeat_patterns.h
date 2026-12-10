// Locations for repeating espionage operations (src/interface/espionage/espionagerepeat.h).
#pragma once
#include "../../core/locate.h"
#include "../starbase/shipyardreinforce_patterns.h"
#include "../uishortcuts.h"

namespace espionagerepeat {
// CCreateOperationLayerController::Create(this):
//   +000: 19-byte prologue (no relative operands)
//   +01D: mov rcx, [g_CurrentGameState]
//   +024: call CGameState::AccessLocalObserved
//   +148: cmp dword ptr [rsi+118h], 1 ; sete cl (autolaunch checkbox state)
//   +151: lea r8, [rdi+258h]          ; _Targets._Selected
//   +161: lea rax, [rdi+288h]         ; _SelectedAssets
//   +176: mov r9, [rdi+78h]           ; _pType
//   +17A: mov r8d, [rdi+2e8h]         ; _Network
//   +185: call CCreateEspionageOperationCommand::CCreateEspionageOperationCommand
//   +192: call CCreateEspionageOperationCommand::IsValid
//   +1A5: mov ecx, 78h ; call operator_new
inline constexpr char kCreateOp[] =
    "48 89 5C 24 10 48 89 74 24 18 55 57 41 56 48 8D 6C 24 E0 48 81 EC 20 01 00 00 48 8B F9 "
    "48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B D8 48 8B 4F 10 48 8B 11 4C 8B 82 A0 02 00 00";
inline constexpr size_t kCreateOpStolen = 19;
inline constexpr char kCreateOpCommandCall[] =
    "4C 8B 4F 78 44 8B 87 E8 02 00 00 48 8D 4D A0 E8 ?? ?? ?? ?? 90 33 D2 48 8D 4D A0 E8 ?? ?? ?? ??";
inline constexpr char kCreateOpAlloc[] = "B9 78 00 00 00 E8 ?? ?? ?? ??";

// COngoingOperationLayerController::Abort(this):
//   +000: 15-byte prologue (no relative operands)
//   +013: mov rcx, [g_CurrentGameState]
//   +01A: call CGameState::AccessLocalObserved
//   +021: mov r8d, [rbx+120h]         ; _Operation
//   +028: mov rdx, [TPdxRef<CEspionageOperation>::_pDatabase]
//   +061: mov ecx, [rdx+0ACh]         ; op->_SpyNetwork
//   +128: xor edx, edx ; mov rcx, r8 ; call PostCommandToSession
inline constexpr char kAbortOp[] =
    "48 89 5C 24 10 48 89 74 24 18 57 48 83 EC 50 48 8B D9 "
    "48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 4C 8B C8 44 8B 83 20 01 00 00 "
    "48 8B 15 ?? ?? ?? ?? 48 85 D2 74 26 41 8B C0 25 FF FF FF 00 3B 42 20 73 19";
inline constexpr size_t kAbortOpStolen = 15;
inline constexpr char kAbortOpPost[] = "33 D2 49 8B C8 E8 ?? ?? ?? ?? C7 43 1C FF FF FF FF";

// COngoingOperationLayerController::ToggleAutoAcceptEvents(this):
//   +023: mov r8, [TPdxRef<CEspionageOperation>::_pDatabase]
//   +066: movzx ebp, byte ptr [rdx+2F0h] ; _Settings
//   +107: mov eax, [rsi+0ACh]            ; _SpyNetwork
//   +10D: mov r8, [TPdxRef<CSpyNetwork>::_pDatabase]
inline constexpr char kToggleAutoAccept[] =
    "48 89 5C 24 10 48 89 6C 24 18 56 57 41 54 41 56 41 57 48 83 EC 50 48 8B D9 "
    "48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 4C 8B C8 4C 8B 05 ?? ?? ?? ?? 48 8B 35 ?? ?? ?? ?? "
    "8B 9B 20 01 00 00";
inline constexpr char kToggleSpyNetDb[] = "8B 86 AC 00 00 00 4C 8B 05 ?? ?? ?? ?? 4D 85 C0";

// CCreateEspionageOperationCommand::ReadCommandMember(this, reader, token):
//   token immediates are wildcarded so version token shifts don't break the match.
//   +038: mov rdx, [TGameDatabase<CEspionageOperationTypeDatabase>::_pInstance]
//   +047: mov [rdi+20h], rax ; _pOperationType
inline constexpr char kReadCmdMember[] =
    "48 89 5C 24 08 57 48 83 EC 20 48 8B DA 48 8B F9 "
    "41 81 F8 ?? ?? ?? ?? 0F 8F 8A 00 00 00 74 62 "
    "41 83 F8 ?? 74 46 "
    "41 81 F8 ?? ?? ?? ?? 74 27 "
    "41 81 F8 ?? ?? ?? ?? 75 7F "
    "48 8B 15 ?? ?? ?? ?? 48 8B CB E8 ?? ?? ?? ?? 48 89 47 20";

// Verified struct offsets (GOG 4.5.2 PDB + Steam 4.6.1 decomp).
inline constexpr size_t kCmdSize = 0x78;
inline constexpr size_t kViewOngoingController = 0x98;
inline constexpr size_t kViewCreateController = 0x1c0;
inline constexpr size_t kViewOperation = 0xb28;
inline constexpr size_t kOngoingLayer = 0x08;
inline constexpr size_t kOngoingAutoAccept = 0x68;
inline constexpr size_t kOngoingOperation = 0x120;
inline constexpr size_t kCreateLayer = 0x10;
inline constexpr size_t kCreateType = 0x78;
inline constexpr size_t kCreateTargetSelected = 0x258; // _Targets (0x230) + _Selected (0x28)
inline constexpr size_t kCreateNetwork = 0x2e8;
inline constexpr size_t kOpTypeKey = 0x10;             // TGameDatabaseObject::_Key (CString)
inline constexpr size_t kOpType = 0x78;                // CEspionageOperation::_pType
inline constexpr size_t kOpTarget = 0x80;              // CEspionageOperation::_Target (CScopeObjectReference)
inline constexpr size_t kOpSpyNetwork = 0xac;          // CEspionageOperation::_SpyNetwork
inline constexpr size_t kOpSettings = 0x2f0;           // CEspionageOperation::_Settings (bit 1 = AutoAcceptEvent)
inline constexpr uint8_t kOpAutoAcceptMask = 0x02;
inline constexpr size_t kSpyNetOwner = 0x18;           // CSpyNetwork::_Owner
inline constexpr size_t kSpyNetActiveOpsData = 0x68;   // CSpyNetwork::_ActiveOperations._pData
inline constexpr size_t kSpyNetActiveOpsCount = 0x74;  // CSpyNetwork::_ActiveOperations._nSize
inline constexpr size_t kScopeRefType = 0x08;          // CScopeObjectReference::_eScopeType
inline constexpr size_t kScopeRefObjectId = 0x10;      // CScopeObjectReference::_nObjectID
inline constexpr size_t kScopeRefLocalObject = 0x1c;   // CScopeObjectReference::_pLocalObject
// Inside NParserUtil::ReadKeyReference<CEspionageOperationTypeDatabase> (called by ReadCommandMember):
//   mov esi, [r15+count] ; test esi, esi ; jle ... ; mov r12, [r15+data]
//   0x50/0x5c in 4.5.x, 0x58/0x64 in 4.6.x.
inline constexpr char kReadKeyRefArray[] = "41 8B 77 ?? 85 F6 7E ?? 4D 8B 67 ??";

struct Locations {
    uint8_t* createOp = nullptr;
    uint8_t* abortOp = nullptr;
    uint8_t** gameState = nullptr;
    uint8_t* accessLocalObserved = nullptr;
    uint8_t* cmdCtor = nullptr;
    uint8_t* cmdIsValid = nullptr;
    uint8_t* allocate = nullptr;
    uint8_t* postCommand = nullptr;
    uint8_t** opDatabase = nullptr;
    uint8_t** spyNetworkDatabase = nullptr;
    uint8_t** opTypeDatabase = nullptr;
    uint8_t* checkBoxFactory = nullptr;
    uint8_t* checkBoxSetState = nullptr;
    uint8_t* textBoxInstantiate = nullptr;
    size_t checkBoxState = 0;
    size_t opTypeDbArrayData = 0;
    size_t opTypeDbArrayCount = 0;
};

inline bool Locate(const locate::Image& image, Locations& out, std::string& error) {
    Locations found;
    found.createOp = locate::FindOne(image, "CCreateOperationLayerController::Create", kCreateOp, error);
    found.abortOp = locate::FindOne(image, "COngoingOperationLayerController::Abort", kAbortOp, error);
    auto* toggle =
        locate::FindOne(image, "COngoingOperationLayerController::ToggleAutoAcceptEvents", kToggleAutoAccept, error);
    auto* readCmd =
        locate::FindOne(image, "CCreateEspionageOperationCommand::ReadCommandMember", kReadCmdMember, error);
    found.checkBoxFactory =
        locate::FindOne(image, "CButtonType::InstansiateCheckBox", shipyardreinforce::kCheckBoxFactory, error);
    found.checkBoxSetState =
        locate::FindOne(image, "CCheckBox::SetCheckedWithoutNotify", shipyardreinforce::kCheckBoxSetState, error);
    auto* activate =
        locate::FindOne(image, "CCheckBox::ActivateCurrentState", shipyardreinforce::kCheckBoxActivate, error);
    found.textBoxInstantiate =
        locate::FindOne(image, "CInstantTextBoxType::Instantiate", shipyardreinforce::kTextBoxInstantiate, error);
    if (!found.createOp || !found.abortOp || !toggle || !readCmd || !found.checkBoxFactory ||
        !found.checkBoxSetState || !activate || !found.textBoxInstantiate)
        return false;

    if (!uishortcuts::InFunction(found.checkBoxFactory, 0x140, shipyardreinforce::kCheckBoxFactoryPosition)) {
        error = "checkbox position fields not found";
        return false;
    }
    found.checkBoxState = static_cast<size_t>(locate::Disp32(found.checkBoxSetState + 5));
    if (locate::RelTarget(found.checkBoxSetState + 10, found.checkBoxSetState + 14) != activate ||
        found.checkBoxState < 0x100 || found.checkBoxState > 0x200) {
        error = "CCheckBox::SetCheckedWithoutNotify cross-check failed";
        return false;
    }

    // From CCreateOperationLayerController::Create:
    found.gameState = reinterpret_cast<uint8_t**>(locate::RelTarget(found.createOp + 0x20, found.createOp + 0x24));
    found.accessLocalObserved = locate::RelTarget(found.createOp + 0x25, found.createOp + 0x29);
    auto* cmdCall = uishortcuts::InFunction(found.createOp, 0x200, kCreateOpCommandCall);
    auto* allocCall = uishortcuts::InFunction(found.createOp, 0x200, kCreateOpAlloc);
    if (!cmdCall || !allocCall) {
        error = "CCreateOperationLayerController::Create command calls not found";
        return false;
    }
    found.cmdCtor = locate::RelTarget(cmdCall + 16, cmdCall + 20);
    found.cmdIsValid = locate::RelTarget(cmdCall + 28, cmdCall + 32);
    found.allocate = locate::RelTarget(allocCall + 6, allocCall + 10);

    // From COngoingOperationLayerController::Abort:
    auto** abortGameState =
        reinterpret_cast<uint8_t**>(locate::RelTarget(found.abortOp + 0x15, found.abortOp + 0x19));
    auto* abortObserved = locate::RelTarget(found.abortOp + 0x1a, found.abortOp + 0x1e);
    if (abortGameState != found.gameState || abortObserved != found.accessLocalObserved) {
        error = "Abort gameState/AccessLocalObserved cross-check failed";
        return false;
    }
    found.opDatabase = reinterpret_cast<uint8_t**>(locate::RelTarget(found.abortOp + 0x2b, found.abortOp + 0x2f));
    auto* postCall = uishortcuts::InFunction(found.abortOp, 0x160, kAbortOpPost);
    if (!postCall) {
        error = "COngoingOperationLayerController::Abort PostCommandToSession call not found";
        return false;
    }
    found.postCommand = locate::RelTarget(postCall + 6, postCall + 10);

    // From COngoingOperationLayerController::ToggleAutoAcceptEvents:
    auto** toggleOpDb = reinterpret_cast<uint8_t**>(locate::RelTarget(toggle + 0x2b, toggle + 0x2f));
    if (toggleOpDb != found.opDatabase) {
        error = "ToggleAutoAcceptEvents opDatabase cross-check failed";
        return false;
    }
    auto* spyNetRef = uishortcuts::InFunction(toggle, 0x140, kToggleSpyNetDb);
    if (!spyNetRef) {
        error = "ToggleAutoAcceptEvents spyNetworkDatabase ref not found";
        return false;
    }
    found.spyNetworkDatabase = reinterpret_cast<uint8_t**>(locate::RelTarget(spyNetRef + 9, spyNetRef + 13));

    // From CCreateEspionageOperationCommand::ReadCommandMember:
    found.opTypeDatabase = reinterpret_cast<uint8_t**>(locate::RelTarget(readCmd + 0x3a, readCmd + 0x3e));
    auto* readKeyRef = locate::RelTarget(readCmd + 0x42, readCmd + 0x46);
    auto* arrayLoad = uishortcuts::InFunction(readKeyRef, 0xc0, kReadKeyRefArray);
    if (!arrayLoad) {
        error = "CEspionageOperationTypeDatabase::_Array offsets not found";
        return false;
    }
    found.opTypeDbArrayCount = arrayLoad[3];
    found.opTypeDbArrayData = arrayLoad[11];
    if (found.opTypeDbArrayCount != found.opTypeDbArrayData + 0x0c) {
        error = "CEspionageOperationTypeDatabase::_Array offset cross-check failed";
        return false;
    }

    out = found;
    return true;
}
} // namespace espionagerepeat
