// Patterns and locators for [speed] fast_modifier_clone (4.6.0+): CPdxModifier's deep Clone, the two
// calls of it in AddModifierInternal that make a parent record's copy, and the refcounted modifier's
// Clone (an atomic increment) and DeleteClone. See modifierclone.h and re/modifier_clone.md.
#pragma once
#include "../core/locate.h"

namespace modclone {
struct Locations {
    uint8_t* clone = nullptr;    // CPdxModifier::Clone, the deep copy (Steam 4.6.2 +2D87C0)
    uint8_t* returns[2] = {};    // return addresses of AddModifierInternal's two calls of it
    uint8_t* bump = nullptr;     // CPdxRefCountedModifier<CModifier>::Clone (vtable +0x50)
    uint8_t* release = nullptr;  // CPdxRefCountedModifier<CModifier>::DeleteClone (vtable +0x58)
};

constexpr size_t kCloneStolenBytes = 15; // mov [rsp+10h],rbx; mov [rsp+18h],rsi; push rdi; sub rsp,30h
constexpr uint32_t kBumpSlot = 0x50, kReleaseSlot = 0x58;

// The whole deep Clone: a pooled CPdxRefCountedModifier (refcount +0xB8 = 1, next free +0xC0), then
// the entry copy at scale 100000 and the parent record copy (+0x88). Steam 4.6.2 +2D87C0.
constexpr char kClone[] =
    "48 89 5C 24 10 48 89 74 24 18 57 48 83 EC 30 48 8B 1A 48 8B FA 48 8B F1 48 85 DB 74 2A "
    "48 8B 83 C0 00 00 00 48 89 02 48 85 C0 75 04 48 89 42 08 C7 83 B8 00 00 00 01 00 00 00 "
    "48 C7 83 C0 00 00 00 00 00 00 00 EB 61 48 8B 4A 10 48 85 C9 74 1D 48 8B 19 48 85 DB 74 15 "
    "48 8B 83 C0 00 00 00 48 89 01 48 85 C0 75 C9 48 89 41 08 EB C3 BA 40 00 00 00 B9 00 01 00 00 "
    "E8 ?? ?? ?? ?? 48 89 44 24 40 48 8B D8 48 85 C0 74 1D 41 B8 00 01 00 00 33 D2 48 8B C8 "
    "E8 ?? ?? ?? ?? 48 8B CB E8 ?? ?? ?? ?? 48 8B D8 EB 02 33 DB 41 B8 A0 86 01 00 48 8B D6 48 8B CB "
    "E8 ?? ?? ?? ?? 48 8D 96 88 00 00 00 4C 8B C7 48 8D 8B 88 00 00 00 E8 ?? ?? ?? ?? "
    "48 8B 74 24 50 48 8B C3 48 8B 5C 24 48 48 83 C4 30 5F C3";
constexpr size_t kCloneCopyCall = 0xB4, kCloneRecordsCall = 0xCA;

// The entry copy reads +0xB0, +0xA8, +0xA0 (cloned when it differs), +0xAC, the type count +0x1C and
// the entry count +0x44 (at copy +0x13), then each 16-byte entry from +0x38 (at copy +0xE0).
constexpr char kCopyHead[] =
    "0F B6 82 B0 00 00 00 4C 8B F9 88 81 B0 00 00 00 49 8B D8 8B 82 A8 00 00 00 48 8B F2 89 81 A8 00 00 00 "
    "48 8B 8A A0 00 00 00 49 3B 8F A0 00 00 00 74 1C 48 8B 01 FF 50 08 49 8B 8F A0 00 00 00 48 8B F8 "
    "48 8B 11 FF 12 49 89 BF A0 00 00 00 8B 86 AC 00 00 00 49 8D 4F 08 41 89 87 AC 00 00 00 45 33 E4 "
    "45 89 67 1C 8B 56 1C E8 ?? ?? ?? ?? 45 89 67 44 49 8D 4F 30 48 63 7E 44";
constexpr char kCopyEntries[] = "48 8B 46 38 42 0F 10 34 20";
constexpr size_t kCopyHeadAt = 0x13, kCopyEntriesAt = 0xE0;

// The record copy: 32-byte records at +8 count +0x14 of the parents array; flag +0x1C, name +0x10
// (cloned through its vtable +8), category +0x18, modifier +0 (cloned through +0x50), multiplier +8.
constexpr char kRecordCopy[] =
    "48 89 5C 24 08 48 89 6C 24 18 56 57 41 56 48 83 EC 50 49 8B E8 48 8B FA 48 8B F1 8B 52 14 85 D2 "
    "0F 84 B2 00 00 00 E8 ?? ?? ?? ?? 48 8B 5F 08 48 63 7F 14 48 C1 E7 05 48 03 FB 48 3B DF 0F 84 95 00 00 00 "
    "4C 8D 35 ?? ?? ?? ?? 66 0F 1F 44 00 00 0F B6 43 1C 88 44 24 78 48 8B 4B 10 48 8B 01 FF 50 08 "
    "48 89 44 24 40 8B 43 18 89 84 24 88 00 00 00 48 8B 0B 48 8B 43 08 48 89 44 24 48 48 8B 01 48 8B D5 "
    "FF 50 50 48 8D 4C 24 78";
constexpr size_t kRecordsInsertCall = 0xB5; // the parent record InsertAtEmplace

// AddModifierInternal's two parent-record paths (with and without a name): clone the source through
// its vtable +0x50 with the caller's allocator, then InsertAtEmplace into the records (+0x88).
// Steam 4.6.2 +2CA172 and +2CA1E6.
constexpr char kSite[] =
    "48 89 5C 24 50 49 8B 04 24 48 8B 94 24 B0 00 00 00 49 8B CC FF 50 50 48 8D 8C 24 A8 00 00 00 "
    "48 89 4C 24 30 48 8D 4C 24 48 48 89 4C 24 28 48 8D 4C 24 40 48 89 4C 24 20 4C 8D 4C 24 50 "
    "4C 8B C0 8B 96 9C 00 00 00 48 8D 8E 88 00 00 00 E8";
constexpr size_t kSiteReturn = 0x17, kSiteInsertCall = 0x4D, kSiteDistance = 0x74;

// CPdxRefCountedModifier<CModifier>::Clone: lock xadd [rcx+0xB8], 1; return rcx.
constexpr char kBump[] = "B8 01 00 00 00 F0 0F C1 81 B8 00 00 00 48 8B C1 C3";
// DeleteClone: decrement; at zero append to the allocator's free list (+0xC0 links), drop the records,
// zero the type and entry counts.
constexpr char kRelease[] =
    "40 53 48 83 EC 20 48 8B D9 B8 FF FF FF FF F0 0F C1 81 B8 00 00 00 83 F8 01 75 2E 48 83 3A 00 74 0D "
    "48 8B 42 08 48 89 88 C0 00 00 00 EB 03 48 89 1A 48 81 C1 88 00 00 00 48 89 5A 08 E8 ?? ?? ?? ?? "
    "33 C0 89 43 1C 89 43 44 48 83 C4 20 5B C3";

inline bool CodeAt(const locate::Image& img, const uint8_t* p, const char* text) {
    auto pat = locate::Parse(text);
    for (const auto& s : img.code)
        if (p >= s.begin && p < s.end && static_cast<size_t>(s.end - p) >= pat.size())
            return locate::MatchAt(p, pat);
    return false;
}

inline bool Locate(const locate::Image& img, Locations& out, std::string& error) {
    auto* clone = locate::FindOne(img, "CPdxModifier::Clone", kClone, error);
    if (!clone)
        return false;
    auto* copy = locate::RelTarget(clone + kCloneCopyCall + 1, clone + kCloneCopyCall + 5);
    auto* records = locate::RelTarget(clone + kCloneRecordsCall + 1, clone + kCloneRecordsCall + 5);
    if (!CodeAt(img, copy + kCopyHeadAt, kCopyHead) || !CodeAt(img, copy + kCopyEntriesAt, kCopyEntries) ||
        !CodeAt(img, records, kRecordCopy)) {
        error = "CPdxModifier::Clone's entry or record copy reads a different layout";
        return false;
    }
    auto* insert = locate::RelTarget(records + kRecordsInsertCall + 1, records + kRecordsInsertCall + 5);
    auto sites = locate::FindInCode(img, kSite, 3);
    if (sites.size() != 2 || sites[1] - sites[0] != static_cast<ptrdiff_t>(kSiteDistance)) {
        error = "AddModifierInternal's two parent-record clone calls not found";
        return false;
    }
    for (auto* s : sites)
        if (locate::RelTarget(s + kSiteInsertCall + 1, s + kSiteInsertCall + 5) != insert) {
            error = "AddModifierInternal's clone calls insert somewhere else than the record copy";
            return false;
        }
    auto* bump = locate::FindOne(img, "CPdxRefCountedModifier::Clone", kBump, error);
    if (!bump)
        return false;
    auto* release = locate::FindOne(img, "CPdxRefCountedModifier::DeleteClone", kRelease, error);
    if (!release)
        return false;
    out.clone = clone;
    out.returns[0] = sites[0] + kSiteReturn;
    out.returns[1] = sites[1] + kSiteReturn;
    out.bump = bump;
    out.release = release;
    return true;
}
} // namespace modclone
