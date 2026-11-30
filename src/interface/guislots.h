#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include "../core/locate.h"

// Virtual slots of CGuiObject (and so of every button, box and window) that the interface features
// call. 4.6.0 inserted one virtual just before +0x1e8: every slot from there up moved by 8, the ones
// below did not [V, CButtonStandard's vftable slot by slot, 4.5.4 against 4.6.0]. The shift is read
// from the game's own call of SetTooltipHandler in CAlertManager::AddAlert (GOG 4.5.2 PDB), so no
// build is named here. Slot names are the GOG 4.5.2 PDB's (tools/pdbvtable.py CButtonStandard).
namespace guislots {
inline constexpr size_t kSetTooltipHandler = 0x220; // CGuiObject::SetTooltipHandler(handler)
inline constexpr size_t kGetTooltipHandler = 0x228; // CGuiObject::GetTooltipHandler()
inline constexpr size_t kMoveTo = 0x2b0;            // CButtonStandard::MoveTo(CPoint<int>)
inline constexpr size_t kGetSize = 0x328;           // CButtonStandard::GetSize(CPoint<int>* out)
inline constexpr size_t kSetAlpha = 0x330;          // CButtonStandard::SetAlpha
inline constexpr size_t kSetScale = 0x340;          // CButtonStandard::SetScale(float)
inline constexpr size_t kFirstMoved = 0x1e8;

// AddAlert: the alert icon's tooltip handler (`[icon+0x38]->SetTooltipHandler(alert+0x38)`), then
// Show (+0x70) on the same object. The slot is the disp32 at +13.
inline constexpr char kTooltipCall[] =
    "48 83 C1 38 48 8B 01 49 8D 56 38 FF 90 ?? 02 00 00 4B 8B 8C 37 ?? ?? 00 00 48 83 C1 38 48 8B 01 FF 50 70";
inline constexpr size_t kTooltipCallSlot = 13;

// Set once by Locate, before any hook that calls Slot() is installed; main thread only.
inline size_t g_shift = 0;
inline bool g_located = false;

inline bool Locate(const locate::Image& image, std::string& error) {
    if (g_located)
        return true;
    auto* p = locate::FindOne(image, "CGuiObject::SetTooltipHandler call", kTooltipCall, error);
    if (!p)
        return false;
    const int32_t slot = locate::Disp32(p + kTooltipCallSlot);
    if (slot != int32_t(kSetTooltipHandler) && slot != int32_t(kSetTooltipHandler + 8)) {
        error = "unexpected CGuiObject::SetTooltipHandler slot";
        return false;
    }
    g_shift = size_t(slot) - kSetTooltipHandler;
    g_located = true;
    return true;
}

// A slot from the constants above (4.5.x numbering), in the running build's numbering.
inline size_t Slot(size_t slot) { return slot >= kFirstMoved ? slot + g_shift : slot; }
} // namespace guislots
