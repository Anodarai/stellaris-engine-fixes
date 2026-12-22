#pragma once

#include "locate.h"

namespace crashreport {

// GenerateCrashReportThreaded, after the dump, metadata and user files have been written:
// if (reporter->_Settings._bLaunchCrashReporter) LaunchCrashReporterApp(reporter, &crashDir);
inline uint8_t* LocateLaunch(const locate::Image& img, std::string& error) {
    constexpr char gate[] =
        "48 8B 1D ?? ?? ?? ?? 41 80 BF 1D 04 00 00 00 74 0D 48 8D 55 A0 48 8B CB "
        "E8 ?? ?? ?? ?? 90 48 83 7D C8 10";
    // The target resolves the second argument as a CString. Offset 0x10 is its inline buffer
    // or pointer and offset 0x28 is its capacity.
    constexpr char launcher[] =
        "48 89 5C 24 18 48 89 4C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 50 FE FF FF "
        "48 81 EC B0 02 00 00 45 33 FF 41 8B FF 44 89 BD F8 01 00 00 "
        "48 83 C2 10 48 83 7A 18 10 72 03 48 8B 12";
    uint8_t* match = locate::FindOne(img, "the crash reporter launch gate", gate, error);
    if (!match)
        return nullptr;
    uint8_t* call = match + 24;
    uint8_t* target = locate::RelTarget(call + 1, call + 5);
    const auto prologue = locate::Parse(launcher);
    for (const auto& section : img.code) {
        if (target >= section.begin && target < section.end &&
            static_cast<size_t>(section.end - target) >= prologue.size() && locate::MatchAt(target, prologue))
            return call;
    }
    error = "the crash reporter launch gate does not call the expected CString launcher";
    return nullptr;
}

} // namespace crashreport
