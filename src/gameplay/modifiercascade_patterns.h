// Patterns and locators for [gameplay] modifier_cascade_gate:
//   - CModifierNodeBase::InvalidateChildren (hooked at +8 after `test edx,edx; jz ret`, 15 stolen)
//   - CModifierNodeBase::Update (called directly to rebuild held nodes)
//   - CModifierNodeManager::AddInvalid (hooked, 14 stolen)
//   - The three gated call sites: CCountry::InvalidateModifier, CCountry::InvalidateRelayNetworkModifier,
//     and CCountryRelayNetworkManager::UpdateRelayNetwork.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "../core/locate.h"

namespace locate {

struct ModifierCascadeLocations {
    uint8_t* invalidateChildren = nullptr; // CModifierNodeBase::InvalidateChildren (+0)
    uint8_t* invalidateHookAt = nullptr;   // +8 (after `test edx, edx; jz ret`, 15 stolen bytes)
    uint8_t* nodeUpdate = nullptr;         // CModifierNodeBase::Update(node)
    uint8_t* addInvalid = nullptr;         // CModifierNodeManager::AddInvalid(mgr, id, cat) (14 stolen bytes)
    uint8_t* gateReturn[3]{};              // return addresses of the 3 gated InvalidateChildren calls
    size_t relayNodeOffset = 0;
};

constexpr size_t kInvChildHookOffset = 8;
constexpr size_t kInvChildStolenBytes = 15; // 48 8B C4 (3) + 48 89 58 08 (4) + 48 89 70 18 (4) + 48 89 78 20 (4)
constexpr size_t kAddInvalidStolenBytes = 14; // 48 89 5C 24 08 (5) + 89 54 24 10 (4) + 57 (1) + 48 83 EC 40 (4)

constexpr char kCascadeInvChild[] =
    "85 D2 0F 84 ?? ?? ?? ?? 48 8B C4 48 89 58 08 48 89 70 18 48 89 78 20 89 50 10 55 41 54 41 55 41 56 41 57 "
    "48 8D 68 A1 48 81 EC 90 00 00 00";

constexpr char kCascadeNodeUpdate[] =
    "48 89 5C 24 08 57 48 83 EC 30 48 8B D9 83 79 08 FF 74 ?? 0F B6 81 08 01 00 00 90 84 C0 74 ?? "
    "48 8D B9 10 01 00 00";

constexpr char kCascadeAddInvalid[] =
    "48 89 5C 24 08 89 54 24 10 57 48 83 EC 40 48 8B F9 41 8B D8 48 83 C1 30 E8 ?? ?? ?? ?? "
    "4C 8D 04 9B 4C 8D 4C 24 58 4A 8D 0C C0";

// Site 3 (CCountryRelayNetworkManager::UpdateRelayNetwork):
// +24: E8 <CCountry::InvalidateModifier> (Site 1), +31: disp32 relayNodeOffset, +59: E8 <InvalidateChildren> (return +64)
constexpr char kCascadeSite3[] =
    "48 8B 03 48 8D 54 24 20 48 8B CB FF 50 10 90 48 8B CF E8 ?? ?? ?? ?? 48 8B CF E8 ?? ?? ?? ?? "
    "48 8D 9F ?? ?? 00 00 83 7B 08 FF 74 2E B8 01 00 00 00 86 83 08 01 00 00 BA FF FF FF FF 48 8B CB E8 ?? ?? ?? ??";

// Site 1 (CCountry::InvalidateModifier): +55 E8 <InvalidateChildren> (return +60)
constexpr char kCascadeSite1[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 48 8D 99 ?? ?? 00 00 48 8B F1 "
    "83 7B 08 FF 74 2E B8 01 00 00 00 BA FF FF FF FF 86 83 08 01 00 00 48 8B CB E8 ?? ?? ?? ??";

// Site 2 (CCountry::InvalidateRelayNetworkModifier): +9 disp32 relayNodeOffset, +38 E8 <InvalidateChildren> (return +43)
constexpr char kCascadeSite2[] =
    "40 53 48 83 EC 20 48 8D 99 ?? ?? 00 00 83 7B 08 FF 74 33 B8 01 00 00 00 BA FF FF FF FF "
    "86 83 08 01 00 00 48 8B CB E8 ?? ?? ?? ?? 48 8B 03 8B 53 08 48 8B 0D ?? ?? ?? ?? 44 8B 40 08 "
    "48 83 C4 20 5B E9";

inline bool LocateModifierCascade(const Image& img, ModifierCascadeLocations& out, std::string& error) {
    uint8_t* inv = FindOne(img, "CModifierNodeBase::InvalidateChildren", kCascadeInvChild, error);
    if (!inv)
        return false;
    uint8_t* upd = FindOne(img, "CModifierNodeBase::Update", kCascadeNodeUpdate, error);
    if (!upd)
        return false;
    uint8_t* add = FindOne(img, "CModifierNodeManager::AddInvalid", kCascadeAddInvalid, error);
    if (!add)
        return false;
    uint8_t* s3 = FindOne(img, "UpdateRelayNetwork cascade site", kCascadeSite3, error);
    if (!s3)
        return false;

    if (RelTarget(s3 + 64, s3 + 68) != inv) {
        error = "modifier cascade: Site 3 does not call InvalidateChildren";
        return false;
    }
    uint8_t* s1 = RelTarget(s3 + 27, s3 + 31);
    if (!MatchAt(s1, Parse(kCascadeSite1)) || RelTarget(s1 + 56, s1 + 60) != inv) {
        error = "modifier cascade: Site 1 (CCountry::InvalidateModifier) mismatch";
        return false;
    }
    const size_t relayOff = static_cast<size_t>(Disp32(s3 + 34));

    auto s2Hits = FindInCode(img, kCascadeSite2, 32);
    uint8_t* s2 = nullptr;
    for (uint8_t* h : s2Hits) {
        if (static_cast<size_t>(Disp32(h + 9)) == relayOff && RelTarget(h + 39, h + 43) == inv) {
            if (s2) {
                error = "modifier cascade: Site 2 matched more than once";
                return false;
            }
            s2 = h;
        }
    }
    if (!s2) {
        error = "modifier cascade: Site 2 (InvalidateRelayNetworkModifier) not found";
        return false;
    }

    out.invalidateChildren = inv;
    out.invalidateHookAt = inv + kInvChildHookOffset;
    out.nodeUpdate = upd;
    out.addInvalid = add;
    out.gateReturn[0] = s1 + 60;
    out.gateReturn[1] = s2 + 43;
    out.gateReturn[2] = s3 + 68;
    out.relayNodeOffset = relayOff;
    return true;
}

} // namespace locate
