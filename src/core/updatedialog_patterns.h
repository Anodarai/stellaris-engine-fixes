// Locates the native Stellaris popup dialogs (CPopupMessageYesNo, CPopupMessageOK) and CGameIdler::Idle
// for the in-game autoupdate prompts. Works on both the main menu (CFrontEndIdler) and in-game
// (CInGameIdler) across 4.5.2-4.6.2 Steam and GOG builds.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "locate.h"

namespace updatedialog {

struct Locations {
    uint8_t* idlerIdle = nullptr;          // CGameIdler::Idle(this, bool)
    uint8_t* addUpdateable = nullptr;      // CGameIdler::AddUpdateable(this, CUpdateable*)
    uint8_t* allocate = nullptr;           // game operator new(size_t)
    void** currentIdler = nullptr;         // g_CurrentIdler
    int popupLayer = 7;                    // _LAYER_POPUP_WINDOWS_
    int popupPriority = 0x9B;              // EInteractionPriority_Popup_Override

    uint8_t* okCtor = nullptr;             // CPopupMessageOK::CPopupMessageOK
    size_t okSize = 0;
    uintptr_t* okDestroySlot = nullptr;
    uint8_t* okDestroy = nullptr;
    uintptr_t* okAcceptSlot = nullptr;
    uint8_t* okAccept = nullptr;

    uint8_t* yesNoCtor = nullptr;          // CPopupMessageYesNo::CPopupMessageYesNo
    size_t yesNoSize = 0;
    uintptr_t* yesNoDestroySlot = nullptr;
    uint8_t* yesNoDestroy = nullptr;
    uintptr_t* yesNoAcceptSlot = nullptr;
    uint8_t* yesNoAccept = nullptr;
    uintptr_t* yesNoDeclineSlot = nullptr;
    uint8_t* yesNoDecline = nullptr;
};

namespace detail {

inline bool InCode(const locate::Image& img, const uint8_t* address, size_t length) {
    for (const auto& section : img.code) {
        if (address >= section.begin && address < section.end &&
            length <= static_cast<size_t>(section.end - address))
            return true;
    }
    return false;
}

inline bool InData(const locate::Image& img, const uint8_t* address, size_t length) {
    for (const auto& section : img.data) {
        if (address >= section.begin && address < section.end &&
            length <= static_cast<size_t>(section.end - address))
            return true;
    }
    return false;
}

inline uint8_t* SlotTarget(const locate::Image& img, const uintptr_t* slot) {
    for (const auto& section : img.data) {
        const auto* at = reinterpret_cast<const uint8_t*>(slot);
        if (at < section.begin || at + sizeof(*slot) > section.end)
            continue;
        auto* code = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(img.base) + (*slot - img.pointerBase));
        if (InCode(img, code, 1))
            return code;
    }
    return nullptr;
}

inline bool ReadDeletingSize(const locate::Image& img, uint8_t* dtor, size_t& outSize) {
    if (!InCode(img, dtor, 0x20))
        return false;
    // Scan up to 0x100 bytes (clamped to code section) for `mov edx, <size>; mov rcx, rbx/rdi/rsi; call op_delete`.
    size_t limit = 0x100;
    for (const auto& section : img.code) {
        if (dtor >= section.begin && dtor < section.end) {
            const size_t avail = static_cast<size_t>(section.end - dtor);
            if (avail < limit)
                limit = avail;
            break;
        }
    }
    auto pat = locate::Parse("BA ?? ?? ?? ?? 48 8B ?? E8 ?? ?? ?? ??");
    auto hits = locate::FindAll(dtor, dtor + limit, pat, 2);
    if (hits.size() != 1)
        return false;
    const uint32_t sz = static_cast<uint32_t>(locate::Disp32(hits[0] + 1));
    if (sz < 0x300 || sz > 0x500)
        return false;
    outSize = sz;
    return true;
}

} // namespace detail

inline bool LocateUpdateDialog(const locate::Image& img, Locations& out, std::string& error) {
    out = {};

    constexpr char kIdlerIdle[] =
        "48 8B C4 88 50 10 55 53 56 57 41 54 41 55 41 56 "
        "41 57 48 8D A8 A8 FE FF FF 48 81 EC 18 02 00 00 "
        "0F 29 70 A8 0F 29 78 98 4C 8B F1 45 33 FF 44 89 "
        "BD 60 01 00 00 84 D2 74 18 48 8B 89 40 01 00 00 "
        "E8 ?? ?? ?? ?? 49 8B 06 49 8B CE FF 90 18 01 00";
    constexpr char kAddUpdateable[] =
        "48 89 5C 24 08 48 89 6C 24 18 48 89 74 24 20 48 89 54 24 10 57 41 56 41 57 "
        "48 83 EC 20 48 8B 02 48 8B E9";
    constexpr char kAllocate[] =
        "40 53 48 83 EC 20 48 8B D9 EB ?? 48 8B CB E8 ?? ?? ?? ?? 85 C0";
    constexpr char kOkCtor[] =
        "48 8B C4 48 89 58 10 48 89 70 18 48 89 48 08 57 "
        "48 83 EC 60 49 8B F8 48 8B F2 48 8B D9 C7 40 C8 "
        "00 00 00 00 48 C7 40 D0 00 00 00 00 48 C7 40 F0 "
        "0F 00 00 00 48 C7 40 E8 0F 00 00 00 F2 0F 10 05";
    constexpr char kOkDialogCall[] =
        "C7 44 24 28 ?? ?? ?? ?? C7 44 24 20 ?? ?? ?? ?? 45 33 C9 4C 8D 44 24 30 "
        "48 8B 15 ?? ?? ?? ?? E8 ?? ?? ?? ??";
    constexpr char kYesNoCopy[] =
        "0F 10 05 ?? ?? ?? ?? 0F 11 00 0F B7 0D ?? ?? ?? ?? 66 89 48 10 "
        "0F B6 0D ?? ?? ?? ?? 88 48 12";
    constexpr char kYesNoDialogCall[] =
        "45 33 C9 4C 8D 44 24 ?? 48 8B 15 ?? ?? ?? ?? 48 8B CB E8 ?? ?? ?? ??";
    constexpr char kVtableSet[] =
        "48 8D 05 ?? ?? ?? ?? 48 89 03 48 8D 05 ?? ?? ?? ?? 48 89 43 38 "
        "48 8D 05 ?? ?? ?? ?? 48 89 43 40";

    out.idlerIdle = locate::FindOne(img, "CGameIdler::Idle", kIdlerIdle, error);
    out.addUpdateable = locate::FindOne(img, "CGameIdler::AddUpdateable", kAddUpdateable, error);
    out.allocate = locate::FindOne(img, "game operator new", kAllocate, error);
    out.okCtor = locate::FindOne(img, "CPopupMessageOK constructor", kOkCtor, error);
    if (!out.idlerIdle || !out.addUpdateable || !out.allocate || !out.okCtor)
        return false;

    // Cross-check CPopupMessageOK::CPopupMessageOK loads "ok_popup_window".
    const uint8_t* okStr = locate::RelTarget(out.okCtor + 0x40, out.okCtor + 0x44);
    if (!detail::InData(img, okStr, 16) || std::memcmp(okStr, "ok_popup_window", 16) != 0) {
        error = "CPopupMessageOK constructor does not reference ok_popup_window";
        return false;
    }

    auto okCallHits = locate::FindAll(out.okCtor, out.okCtor + 0xB0, locate::Parse(kOkDialogCall), 2);
    auto okVtHits = locate::FindAll(out.okCtor, out.okCtor + 0x120, locate::Parse(kVtableSet), 3);
    if (okCallHits.size() != 1 || okVtHits.size() != 2) {
        error = "CPopupMessageOK constructor layout did not match";
        return false;
    }
    const uint8_t* okCall = okCallHits[0];
    out.popupPriority = locate::Disp32(okCall + 4);
    out.popupLayer = locate::Disp32(okCall + 12);
    out.currentIdler = reinterpret_cast<void**>(locate::RelTarget(okCall + 27, okCall + 31));
    const uint8_t* gameDialogCtor = locate::RelTarget(okCall + 32, okCall + 36);
    if (!detail::InCode(img, gameDialogCtor, 1)) {
        error = "CGameDialog constructor target outside code";
        return false;
    }

    // Second vtable triple in CPopupMessageOK::CPopupMessageOK is CPopupMessageOK's own vtable.
    auto* okVtable = reinterpret_cast<uintptr_t*>(locate::RelTarget(okVtHits[1] + 3, okVtHits[1] + 7));
    out.okDestroySlot = okVtable;
    out.okDestroy = detail::SlotTarget(img, out.okDestroySlot);
    out.okAcceptSlot = okVtable + 0x110 / sizeof(uintptr_t);
    out.okAccept = detail::SlotTarget(img, out.okAcceptSlot);
    if (!out.okDestroy || !out.okAccept || !detail::ReadDeletingSize(img, out.okDestroy, out.okSize)) {
        error = "CPopupMessageOK vtable or deleting destructor did not match";
        return false;
    }

    // Locate CPopupMessageYesNo::CPopupMessageYesNo via its copy of "yes_no_popup_window".
    // In 4.5.x a sibling class may also copy "yes_no_popup_window", so require the exact
    // constructor shape (layer/priority stack args, CGameDialog call with g_CurrentIdler,
    // and two vtable triples: CPopupMessage then CPopupMessageYesNo).
    auto copyPat = locate::Parse(kYesNoCopy);
    auto prologuePat = locate::Parse("48 89 5C 24 10 48 89 6C 24 18");
    auto ynCallPat = locate::Parse(kYesNoDialogCall);
    auto vtPat = locate::Parse(kVtableSet);
    auto stackArgsPat = locate::Parse("8B 84 24 ?? 00 00 00 89 44 24 28 8B 84 24 ?? 00 00 00 89 44 24 20");
    auto skipOther = [&](const uint8_t* hit) {
        const uint8_t* str = locate::RelTarget(hit + 3, hit + 7);
        return !detail::InData(img, str, 20) || std::memcmp(str, "yes_no_popup_window", 20) != 0;
    };
    uint8_t* matchedYesNoCtor = nullptr;
    uintptr_t* matchedYesNoVtable = nullptr;
    for (const auto& section : img.code) {
        auto hits = locate::FindAll(section.begin, section.end, copyPat, 16, 0, skipOther);
        for (uint8_t* hit : hits) {
            if (hit < section.begin + 0x70)
                continue;
            auto proHits = locate::FindAll(hit - 0x70, hit, prologuePat, 2);
            if (proHits.size() != 1)
                continue;
            uint8_t* ctor = proHits[0];
            if (!detail::InCode(img, ctor, 0x130))
                continue;
            auto stackHits = locate::FindAll(ctor, ctor + 0xA0, stackArgsPat, 2);
            auto ynCallHits = locate::FindAll(ctor, ctor + 0xD0, ynCallPat, 2);
            auto ynVtHits = locate::FindAll(ctor, ctor + 0x130, vtPat, 3);
            if (stackHits.size() != 1 || ynCallHits.size() != 1 || ynVtHits.size() != 2)
                continue;
            auto* ynIdler = reinterpret_cast<void**>(locate::RelTarget(ynCallHits[0] + 11, ynCallHits[0] + 15));
            const uint8_t* ynDialogCtor = locate::RelTarget(ynCallHits[0] + 19, ynCallHits[0] + 23);
            if (ynIdler != out.currentIdler || ynDialogCtor != gameDialogCtor)
                continue;
            if (matchedYesNoCtor) {
                error = "multiple CPopupMessageYesNo constructors matched";
                return false;
            }
            matchedYesNoCtor = ctor;
            matchedYesNoVtable = reinterpret_cast<uintptr_t*>(locate::RelTarget(ynVtHits[1] + 3, ynVtHits[1] + 7));
        }
    }
    if (!matchedYesNoCtor || !matchedYesNoVtable) {
        error = "CPopupMessageYesNo constructor not found";
        return false;
    }
    out.yesNoCtor = matchedYesNoCtor;
    auto* ynVtable = matchedYesNoVtable;
    out.yesNoDestroySlot = ynVtable;
    out.yesNoDestroy = detail::SlotTarget(img, out.yesNoDestroySlot);
    out.yesNoAcceptSlot = ynVtable + 0x110 / sizeof(uintptr_t);
    out.yesNoAccept = detail::SlotTarget(img, out.yesNoAcceptSlot);
    out.yesNoDeclineSlot = ynVtable + 0x118 / sizeof(uintptr_t);
    out.yesNoDecline = detail::SlotTarget(img, out.yesNoDeclineSlot);
    if (!out.yesNoDestroy || !out.yesNoAccept || !out.yesNoDecline ||
        !detail::ReadDeletingSize(img, out.yesNoDestroy, out.yesNoSize)) {
        error = "CPopupMessageYesNo vtable or deleting destructor did not match";
        return false;
    }

    return true;
}

} // namespace updatedialog
