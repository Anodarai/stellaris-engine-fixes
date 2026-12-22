// Patterns and locator for [speed] fast_design_values (4.6.0+): the call of
// CBaseDesignImplementation::RecalcSpecialValues in CShip::RecalcAllCachedValues, and the reads in
// RecalcSpecialValues that designvalues.h's key and stamp rely on. See designvalues.h.
#pragma once
#include "../core/locate.h"
#include "designvalues.h"

namespace designvals {

struct Locations {
    uint8_t* site = nullptr;     // the call (E8) in CShip::RecalcAllCachedValues
    uint8_t* recalc = nullptr;   // CBaseDesignImplementation::RecalcSpecialValues
    uint8_t** app = nullptr;     // pApplicationInstance
    uint32_t frame = 0;          // its current frame counter
    Layout layout;
};

// RecalcAllCachedValues: movzx r12d,dl; lea rdi,[rcx+impl]; mov rsi,rcx; test dl,dl; jz +8;
// mov rcx,rdi; call RecalcSpecialValues. Steam 4.6.2 +DD9083 (all Windows builds 4.5.2-4.6.2).
constexpr char kSite[] = "44 0F B6 E2 48 8D B9 ?? ?? ?? ?? 48 8B F1 84 D2 74 08 48 8B CF E8";
constexpr size_t kSiteImpl = 7, kSiteCall = 0x15;

// In RecalcSpecialValues, each with its offsets as bytes, so a match confirms the layout:
// the growth stage (+0x52C) and its record (array +0x20, count +0x2C, 0x110 bytes), then the hull +8.
constexpr char kStage[] =
    "49 63 86 2C 05 00 00 85 C0 78 ?? 3B 43 2C 7D ?? 4C 69 E0 10 01 00 00 4C 03 63 20";
// The sections (+0x18, count +0x24) and each section's template (+0x40).
constexpr char kSections[] = "49 8B 5C 24 18 48 89 9D ?? ?? ?? ?? 49 63 44 24 24";
constexpr char kSectionTemplate[] = "48 8B 03 48 8B 50 40 48 81 C2";
// A section's components (+0x50, count +0x5C, 32 bytes each), the template at +0x10.
constexpr char kComponents[] = "4C 8B 68 50 48 63 78 5C 48 C1 E7 05";
constexpr char kComponentTemplate[] = "4D 8B 65 10 49 8B D4";
// The extra components (+0x30, count +0x3C); 4.6.0 and later only.
constexpr char kExtras[] = "4D 8B 6C 24 30 49 63 44 24 3C";
// The end: this->_LastUpdateFrame (+8) = pApplicationInstance->frame.
constexpr char kStamp[] = "48 8B 05 ?? ?? ?? ?? 48 8B 88 ?? ?? ?? ?? 49 89 4E 08";
constexpr size_t kRecalcSpan = 0x1400; // RecalcSpecialValues is 0xD9C bytes in 4.6.2

inline bool Locate(const locate::Image& img, Locations& out, std::string& error) {
    auto* site = locate::FindOne(img, "RecalcAllCachedValues' design call", kSite, error);
    if (!site)
        return false;
    uint8_t* call = site + kSiteCall;
    uint8_t* recalc = locate::RelTarget(call + 1, call + 5);
    const uint32_t impl = static_cast<uint32_t>(locate::Disp32(site + kSiteImpl));
    if (impl == 0 || impl > 0x4000) {
        error = "implementation offset out of range";
        return false;
    }
    struct Check {
        const char* what;
        const char* pattern;
    };
    const Check checks[] = {{"growth stage read", kStage},         {"section list read", kSections},
                            {"section template read", kSectionTemplate}, {"component list read", kComponents},
                            {"component template read", kComponentTemplate}, {"extra components read", kExtras}};
    for (const Check& c : checks)
        if (!locate::FindWithin(recalc, kRecalcSpan, c.what, c.pattern, error))
            return false;
    auto* stamp = locate::FindWithin(recalc, kRecalcSpan, "frame stamp", kStamp, error);
    if (!stamp)
        return false;
    out.site = call;
    out.recalc = recalc;
    out.app = reinterpret_cast<uint8_t**>(locate::RelTarget(stamp + 3, stamp + 7));
    out.frame = static_cast<uint32_t>(locate::Disp32(stamp + 10));
    out.layout = Layout{};
    out.layout.implOffset = impl;
    return true;
}

} // namespace designvals
