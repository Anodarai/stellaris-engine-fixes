// [gameplay] disable_empire_focus: where the daily focus pass asks whether a card is achieved.
//
// CCountryFocusManager's daily update (4.6.1 Steam 140a77770) walks the empire's active focus
// cards; for each one not yet completed it evaluates the card type's condition_for_achievement
// (the trigger at type+0x190, its virtual Evaluate at slot +0x18) and calls
// CCountryFocusCard::Complete when it holds. The rest of the update (dismissing completed cards,
// drawing new ones, deleting dismissed ones) does not depend on that answer being yes.
//
//   80 7F 20 00              cmp byte [rdi+20h],0          ; not completed yet
//   75 ??                    jnz next
//   48 8B 47 18              mov rax,[rdi+18h]             ; the card's type
//   48 8B 88 ?? ?? ?? ??     mov rcx,[rax+190h]            ; its condition_for_achievement
//   48 8B 01                 mov rax,[rcx]
//   48 8D 54 24 20           lea rdx,[rsp+20h]             ; the country scope
//   FF 50 18                 call [rax+18h]                ; Evaluate   <- xor eax,eax / nop
//   84 C0 74 ??              test al,al / jz
//   48 8D 54 24 20 48 8B CF  lea rdx,[rsp+20h] / mov rcx,rdi
//   E8 ?? ?? ?? ??           call CCountryFocusCard::Complete
//   80 7F 20 01              cmp byte [rdi+20h],1
//
// One match in every Windows build 4.5.2-4.6.1, Steam and GOG.
#pragma once

#include <string>

#include "../core/locate.h"

namespace empirefocus {

constexpr char kCardCheck[] =
    "80 7F 20 00 75 ?? 48 8B 47 18 48 8B 88 ?? ?? ?? ?? 48 8B 01 48 8D 54 24 20 FF 50 18 84 C0 74 ?? "
    "48 8D 54 24 20 48 8B CF E8 ?? ?? ?? ?? 80 7F 20 01";

constexpr size_t kEvaluateCall = 0x19;                        // the 3-byte call [rax+18h]
constexpr unsigned char kCallBytes[3] = {0xFF, 0x50, 0x18};   // what is there now
constexpr unsigned char kNeverBytes[3] = {0x31, 0xC0, 0x90};  // xor eax,eax / nop: "not achieved"

// The call that evaluates a card's condition_for_achievement in the daily focus update.
inline uint8_t* LocateCardCheck(const locate::Image& img, std::string& error) {
    uint8_t* p = locate::FindOne(img, "the empire focus card check", kCardCheck, error);
    return p ? p + kEvaluateCall : nullptr;
}

} // namespace empirefocus
