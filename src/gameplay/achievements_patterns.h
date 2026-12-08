// [achievements] allow_modded: where the game decides at start-up that its files are unmodified.
//
// The game's start-up (CGameApplication::InitGame; 4.6.1 Steam 1401dc090) calculates the checksum
// of the game files, compares it with the vanilla one built into the exe, and keeps the answer as
// CAchievementsManager::_bGameOK (+0x82; the GOG 4.5.2 PDB names it). Every check of whether an
// achievement can be earned reads that flag, next to _bSaveGameOK, _CheatedOnSave and _bMultiplayer.
// The checksum string itself, which multiplayer compares, stays where it is.
//
//   48 8D 0D ?? ?? ?? ??     lea rcx,["b0951e47..."]         ; the vanilla checksum, 32 hex digits
//   E8 ?? ?? ?? ??           call strcmp                     ; with the game's own checksum
//   8B F0                    mov esi,eax                     ; kept for FillCrashReporterChecksumInfo
//   85 C0                    test eax,eax
//   41 0F 94 C6              setz r14b                       ; <- mov r14b,1 / nop
//   E8 ?? ?? ?? ??           call CAchievementsManager::AccessInstance
//   ...
//   45 88 B7 82 00 00 00     mov [r15+82h],r14b              ; _bGameOK
//
// r14 is loaded afresh before it is read again, so the patch changes only the flag. One match in
// every Windows build 4.5.2-4.6.1, Steam and GOG, each with the store 69 bytes after the match and
// its own version's checksum string.
#pragma once

#include <string>

#include "../core/locate.h"

namespace achievements {

constexpr char kChecksumCompare[] = "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B F0 85 C0 41 0F 94 C6 E8";

constexpr size_t kSetz = 0x10;                                       // setz r14b
constexpr unsigned char kSetzBytes[4] = {0x41, 0x0F, 0x94, 0xC6};    // what is there now
constexpr unsigned char kAlwaysBytes[4] = {0x41, 0xB6, 0x01, 0x90};  // mov r14b,1 / nop: "unmodified"
constexpr size_t kStore = 0x45;                                      // mov [r15+82h],r14b
constexpr unsigned char kStoreBytes[7] = {0x45, 0x88, 0xB7, 0x82, 0x00, 0x00, 0x00};

inline bool IsHexDigit(uint8_t c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }

// The setz that keeps "the files are unmodified" for the achievement manager, cross-checked by the
// vanilla checksum string it compares with and the store into _bGameOK that follows.
inline uint8_t* LocateChecksumFlag(const locate::Image& img, std::string& error) {
    uint8_t* p = locate::FindOne(img, "the achievement checksum compare", kChecksumCompare, error);
    if (!p)
        return nullptr;
    const uint8_t* text = locate::RelTarget(p + 3, p + 7);
    bool inData = false;
    for (const auto& s : img.data)
        inData = inData || (text >= s.begin && text + 33 <= s.end);
    bool hex = inData;
    for (int i = 0; hex && i < 32; ++i)
        hex = IsHexDigit(text[i]);
    if (!hex || text[32] != 0) {
        error = "the achievement checksum compare does not compare with a 32-digit checksum";
        return nullptr;
    }
    if (memcmp(p + kStore, kStoreBytes, sizeof(kStoreBytes)) != 0) {
        error = "the achievement checksum compare is not followed by the store into _bGameOK";
        return nullptr;
    }
    return p + kSetz;
}

} // namespace achievements
