// [gameplay] stockpile_decay: where the game caps a country's stockpiles, and the calls that read and
// set one resource.
//
// Every change to a country's stockpiles (CEconomyCountryModule::AddResource(s), RemoveResource(s),
// SetResource) reads the whole table, changes it, passes it to CEconomyCountryModule::CapTable
// (4.6.1 Steam 1408de6d0, 4.5.2 Steam 1407fefd0) and writes it back. CapTable(module, table) clamps
// each entry to [0, the resource's maximum for the module's country] where the resource is capped
// (4.5.2: CStrategicResource::IsResourceCapped; 4.6: a function without the value, then the compare).
// The table is {array*}, the array {int64* values, int capacity, int count}, indexed like the
// resource database's array.
//
// CEconomyCountryModule::SetResource(module, resource, value), 4.6.1 Steam 1408de5e0, from its body:
//   40 55 48 83 EC 60 48 8D 6C 24 20 48 89 5D 50 48 89 75 58 48 89 7D 60 49 8B D8 48 8B F2 48 8B F9
//   48 8B 05 ?? ?? ?? ??     mov rax,[CStrategicResourceDatabase::_pInstance]      (+0x20)
//   4C 63 48 ??              movsxd r9,[rax+64h]   the resource count (4.5: +14h)   (+0x27)
//   ...
//   48 63 56 ??              movsxd rdx,[rsi+8]    the resource's index (4.5: +18h) (+0xAF)
//   48 8B 45 00 48 8B 08 48 89 1C D1                values[index] = value
//   48 8D 55 00 48 8B CF E8 ?? ?? ?? ??             CapTable(module, &table)
//   48 8B 07 45 33 C0 48 8D 55 00 48 8B CF FF 90    the module's virtual write
//
// CCountry::GetResource(country, out, resource), 4.6.1 Steam 1407c2820, from +0xF: the economy
// module is country+2F00h (checked with its virtual IsValid, else the null module), then
// CEconomyCountryModule::GetResource(module, out, resource):
//   48 8B F9 49 8B F0 48 8B 89 ?? ?? ?? ?? 48 8B DA 48 8B 01 FF 90 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ??
//   84 C0 74 07 48 8B 8F ?? ?? ?? ?? 4C 8B C6 48 8B D3 E8 ?? ?? ?? ??
//
// Each matches once in every Windows build 4.5.2-4.6.1, Steam and GOG. Countries come from the
// country database [ai_fixes] finds (locate::LocateOpportunist).
#pragma once

#include <string>

#include "../core/locate.h"

namespace stockpiledecay {

constexpr char kSetResourceTail[] =
    "48 63 56 ?? 48 8B 45 00 48 8B 08 48 89 1C D1 48 8D 55 00 48 8B CF E8 ?? ?? ?? ?? "
    "48 8B 07 45 33 C0 48 8D 55 00 48 8B CF FF 90";
constexpr size_t kSetResourceTailAt = 0xAF; // from the function's start
constexpr char kSetResourceStart[] =
    "40 55 48 83 EC 60 48 8D 6C 24 20 48 89 5D 50 48 89 75 58 48 89 7D 60 49 8B D8 48 8B F2 48 8B F9 "
    "48 8B 05 ?? ?? ?? ?? 4C 63 48";
constexpr char kCapTableStart[] =
    "41 54 41 56 41 57 48 83 EC 30 48 8B 02 4C 8B ?? 4C 8B ?? 10 4C 63 ?? 0C 4D 85 ?? 0F 8E ?? ?? ?? ?? "
    "48 89 5C 24 ?? 48 89 6C 24 ?? 48 89 74 24 28 33 F6 48 89 7C 24 20 66 0F 1F 84 00 00 00 00 00 "
    "48 8B 05 ?? ?? ?? ?? 33 DB 49 8B ?? 48 8B 48";
// push r12/r14/r15, sub rsp,30h, mov rax,[rdx], mov r15|r14,rdx: whole instructions, no RIP use.
constexpr size_t kCapTableStolenBytes = 16;
constexpr char kCountryGetResource[] =
    "48 8B F9 49 8B F0 48 8B 89 ?? ?? ?? ?? 48 8B DA 48 8B 01 FF 90 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? "
    "84 C0 74 07 48 8B 8F ?? ?? ?? ?? 4C 8B C6 48 8B D3 E8 ?? ?? ?? ??";
constexpr char kModuleGetResourceStart[] = "40 55 48 83 EC 60 48 8D 6C 24 20";

struct Locations {
    uint8_t* setResource = nullptr;    // CEconomyCountryModule::SetResource(module, resource, value)
    uint8_t* capTable = nullptr;       // CEconomyCountryModule::CapTable(module, table)
    uint8_t* getResource = nullptr;    // CEconomyCountryModule::GetResource(module, int64* out, resource)
    uint8_t** resources = nullptr;     // &CStrategicResourceDatabase::_pInstance
    uint32_t resourceArray = 0;        // database: the resources' array {data, capacity, count}
    uint32_t resourceIndex = 0;        // CStrategicResource: int index into stockpile tables
    uint32_t countryModule = 0;        // CCountry: CEconomyCountryModule*
    uint32_t moduleValidSlot = 0;      // the module's vtable: bool IsValid()
};

inline bool Locate(const locate::Image& img, Locations& out, std::string& error) {
    using namespace locate;
    uint8_t* tail = FindOne(img, "CEconomyCountryModule::SetResource", kSetResourceTail, error);
    if (!tail)
        return false;
    uint8_t* set = tail - kSetResourceTailAt;
    if (!MatchAt(set, Parse(kSetResourceStart))) {
        error = "CEconomyCountryModule::SetResource: its start is not where expected";
        return false;
    }
    out.setResource = set;
    out.resources = reinterpret_cast<uint8_t**>(RelTarget(set + 0x23, set + 0x27));
    const uint32_t count = set[0x2A];
    out.resourceIndex = tail[3];
    out.capTable = RelTarget(tail + 23, tail + 27);
    if (!MatchAt(out.capTable, Parse(kCapTableStart)) ||
        RelTarget(out.capTable + 0x43, out.capTable + 0x47) != reinterpret_cast<uint8_t*>(out.resources) ||
        count < 0xC || out.capTable[0x4F] != count - 0xC) {
        error = "CEconomyCountryModule::CapTable: not where SetResource calls, or its resource array differs";
        return false;
    }
    out.resourceArray = count - 0xC;

    uint8_t* get = FindOne(img, "CCountry::GetResource", kCountryGetResource, error);
    if (!get)
        return false;
    out.countryModule = static_cast<uint32_t>(Disp32(get + 9));
    out.moduleValidSlot = static_cast<uint32_t>(Disp32(get + 0x15));
    out.getResource = RelTarget(get + 0x32, get + 0x36);
    if (static_cast<uint32_t>(Disp32(get + 0x27)) != out.countryModule || out.moduleValidSlot % 8 ||
        out.moduleValidSlot > 0x400 || !MatchAt(out.getResource, Parse(kModuleGetResourceStart))) {
        error = "CCountry::GetResource: its module or call don't agree";
        return false;
    }
    return true;
}

} // namespace stockpiledecay
