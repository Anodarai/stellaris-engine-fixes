#pragma once
#include "../gameplay/modifiercurve_patterns.h"

namespace modifiermerge {
struct Locations {
    modifiercurve::Locations layout;
    uint8_t* call = nullptr;
};

// Both category tests, the branch on scale == 1, the unscaled and scaled calls and the loop back.
// 4.5 uses r15d/r14b instead of r14d/r15b. Steam 4.6.1 unscaled call +2C9455.
inline bool Locate(const locate::Image& img, Locations& out, std::string& error) {
    auto& l = out.layout;
    if (!modifiercurve::Locate(img, l, error))
        return false;
    auto* loop = locate::FindOne(img, "AddModifierInternal entry loop",
                                 "48 63 47 08 48 69 C8 B0 00 00 00 48 8B 05 ?? ?? ?? ?? 8B 94 01 9C 00 00 00 "
                                 "41 85 ?? 74 26 41 85 D5 75 21 41 ?? 01 48 8B D7 48 8B CE 48 81 FB A0 86 01 00 "
                                 "75 07 E8 ?? ?? ?? ?? EB 08 4C 8B C3 E8 ?? ?? ?? ?? 48 83 C7 10 48 3B FD 75 B3",
                                 error);
    if (!loop)
        return false;
    auto* call = loop + 53;
    if (!((loop[27] == 0xd6 && loop[36] == 0xb7) || (loop[27] == 0xd7 && loop[36] == 0xb6)) ||
        locate::RelTarget(loop + 14, loop + 18) != reinterpret_cast<uint8_t*>(l.definitions) ||
        locate::RelTarget(call + 1, call + 5) != l.addEntry ||
        locate::RelTarget(call + 11, call + 15) != l.addEntryScaled || l.stride != 0xb0 || l.category != 0x9c ||
        l.mask != 0xac || l.types != 0x10 || l.count != 0x1c || l.entries != 0x38 || l.entryCount != 0x44) {
        error = "unexpected modifier merge loop, targets or layout";
        return false;
    }
    // Guard the used bit, wrapping addition and the append that writes a zero fourth word.
    auto* tail =
        locate::FindOne(img, "unscaled modifier append and add",
                        "48 8B 07 48 8D 4B 30 8B 51 14 4C 8D 4C 24 38 4C 8D 44 24 30 48 89 44 24 38 E8 ?? ?? ?? ?? "
                        "48 63 47 08 48 69 C8 B0 00 00 00 48 8B 05 ?? ?? ?? ?? 81 8C 01 A8 00 00 00 00 00 00 20 "
                        "48 8B 5C 24 40 48 83 C4 20 5F C3 48 8B 07 48 63 CA 48 C1 E1 04 48 03 4B 38 "
                        "48 8B 5C 24 40 48 01 01 48 83 C4 20 5F C3",
                        error);
    if (!tail)
        return false;
    auto* write = locate::FindOne(img, "modifier entry in-capacity append",
                                  "41 8B 08 48 8B D0 49 8B 01 45 33 FF 48 C1 E2 04 48 8B DF 49 03 56 08 48 C1 E3 04 "
                                  "89 4A 08 48 89 02 44 89 7A 0C 49 8B 4E 08 41 FF 46 14 4D 63 46 14",
                                  error);
    if (!write)
        return false;
    if (tail != l.addEntry + 0x71 || locate::RelTarget(tail + 26, tail + 30) + 0xfd != write ||
        locate::RelTarget(tail + 44, tail + 48) != reinterpret_cast<uint8_t*>(l.definitions)) {
        error = "unexpected AddModifierEntry append path";
        return false;
    }
    out.call = call;
    return true;
}
} // namespace modifiermerge
