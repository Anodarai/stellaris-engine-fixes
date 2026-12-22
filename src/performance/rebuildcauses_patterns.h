// Patterns for [diagnostics] modifier_rebuild_causes (every Windows build 4.5.2-4.6.2; see
// re/modifier_rebuild_causes.md):
//   - CModifierNodeBase::Invalidate (Steam 4.6.2 +2D4040): mask test, dirty byte, then
//     InvalidateChildren at +56 and CModifierNodeManager::MarkNodeAsInvalid at +78;
//   - InvalidateChildren and MarkNodeAsInvalid, with modifier_cascade_gate's patterns and hook
//     points (gameplay/modifiercascade_patterns.h);
//   - CModifierNodeManager::Update (+33D380), the flush: its disabled, busy and dirty bytes;
//   - CEvent::PerformImmediate (+9FDF40), which runs an event's immediate block and option.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "../core/locate.h"
#include "../gameplay/modifiercascade_patterns.h"

namespace rebuildcauses {

struct Locations {
    uint8_t* invalidate = nullptr;         // CModifierNodeBase::Invalidate
    uint8_t* invalidateChildren = nullptr; // hooked at +kInvChildHookOffset
    uint8_t* markInvalid = nullptr;        // CModifierNodeManager::MarkNodeAsInvalid(mgr, id, type)
    uint8_t* update = nullptr;             // CModifierNodeManager::Update(mgr)
    uint8_t* performImmediate = nullptr;   // CEvent::PerformImmediate(event, mode, data, flags)
    uint8_t* childReturn = nullptr;        // Invalidate's return from InvalidateChildren
    uint8_t* markReturn = nullptr;         // Invalidate's return from MarkNodeAsInvalid
    uint32_t disabled = 0, busy = 0, dirty = 0; // CModifierNodeManager byte offsets
};

// push rbx; sub rsp,20h; the node's id (+8) and category mask (+0xFC); dirty byte (+0x108); then
// call InvalidateChildren, mov r8d,[type+8], call MarkNodeAsInvalid.
constexpr char kInvalidate[] =
    "40 53 48 83 EC 20 83 79 08 FF 48 8B D9 74 ?? 8B 81 FC 00 00 00 85 C0 74 ?? 83 F8 FF 75 ?? 8B C2 EB ?? "
    "83 FA FF 74 ?? 23 C2 85 C0 74 ?? B8 01 00 00 00 86 81 08 01 00 00 E8 ?? ?? ?? ?? 48 8B 03 8B 53 08 "
    "48 8B 0D ?? ?? ?? ?? 44 8B 40 08 E8";
constexpr size_t kInvChildCall = 56, kInvMarkCall = 78;
// Invalidate's own return address, from the slot holding its return from InvalidateChildren:
// push rbx (8) + sub rsp,20h (0x20) + the slot itself (8).
constexpr size_t kInvalidateCallerSlot = 0x30;

// push rbx, rbp, rsi, rdi, r14; sub rsp,70h; mov rsi,rcx (14 bytes, stolen); then
// cmp byte [rcx+disabled],0; jne; xchg [rcx+busy]; jne; xchg [rcx+dirty]; je.
constexpr char kUpdate[] =
    "40 53 55 56 57 41 56 48 83 EC 70 48 8B F1 80 B9 ?? ?? 00 00 00 0F 85 ?? ?? 00 00 B8 01 00 00 00 "
    "86 81 ?? ?? 00 00 84 C0 0F 85 ?? ?? 00 00 33 FF 8B C7 86 81 ?? ?? 00 00 84 C0 0F 84";
constexpr size_t kUpdateStolen = 14, kUpdateDisabled = 16, kUpdateBusy = 34, kUpdateDirty = 52;

// Three register saves (15 bytes, stolen), then the four arguments kept in r14, r15, esi and rbp.
constexpr char kPerformImmediate[] =
    "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 41 56 41 57 48 83 EC 20 49 8B E9 41 8B F0 4C 8B FA "
    "4C 8B F1 4C 8B 99 ?? ?? 00 00 4D 85 DB 74";
constexpr size_t kPerformImmediateStolen = 15;

// The event id, a CString at CEvent+0x10 (4.6.1, checked against event names in the log).
constexpr size_t kEventId = 0x10;

inline bool Locate(const locate::Image& img, Locations& out, std::string& error) {
    uint8_t* inv = locate::FindOne(img, "CModifierNodeBase::Invalidate", kInvalidate, error);
    if (!inv)
        return false;
    uint8_t* children = locate::FindOne(img, "CModifierNodeBase::InvalidateChildren", locate::kCascadeInvChild, error);
    if (!children)
        return false;
    uint8_t* mark = locate::FindOne(img, "CModifierNodeManager::MarkNodeAsInvalid", locate::kCascadeAddInvalid, error);
    if (!mark)
        return false;
    if (locate::RelTarget(inv + kInvChildCall + 1, inv + kInvChildCall + 5) != children ||
        locate::RelTarget(inv + kInvMarkCall + 1, inv + kInvMarkCall + 5) != mark) {
        error = "CModifierNodeBase::Invalidate does not call InvalidateChildren and MarkNodeAsInvalid";
        return false;
    }
    uint8_t* update = locate::FindOne(img, "CModifierNodeManager::Update", kUpdate, error);
    if (!update)
        return false;
    const int32_t disabled = locate::Disp32(update + kUpdateDisabled), busy = locate::Disp32(update + kUpdateBusy),
                  dirty = locate::Disp32(update + kUpdateDirty);
    if (busy <= 0 || dirty != busy + 1 || disabled <= dirty || disabled > 0x10000) {
        error = "CModifierNodeManager::Update's flags are not where expected";
        return false;
    }
    uint8_t* perform = locate::FindOne(img, "CEvent::PerformImmediate", kPerformImmediate, error);
    if (!perform)
        return false;
    out.invalidate = inv;
    out.invalidateChildren = children;
    out.markInvalid = mark;
    out.update = update;
    out.performImmediate = perform;
    out.childReturn = inv + kInvChildCall + 5;
    out.markReturn = inv + kInvMarkCall + 5;
    out.disabled = static_cast<uint32_t>(disabled);
    out.busy = static_cast<uint32_t>(busy);
    out.dirty = static_cast<uint32_t>(dirty);
    return true;
}

} // namespace rebuildcauses
