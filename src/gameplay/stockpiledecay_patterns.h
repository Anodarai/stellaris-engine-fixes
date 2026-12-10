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
#include <vector>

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

// Selling the decayed excess (4.6.2+): the surplus policy's Sell option. Once a month, at the end of
// the budget pass (4.6.2 Steam loop at 1417d7ba4), the game calls a seller for every valid country
// when the market is valid:
//   48 8B 05 rel            mov rax,[game state]                          (+0)
//   4C 8B B0 disp32         mov r14,[rax+950h]   the market               (+7)
//   49 8D 4E 08 48 8B 01 FF 50 08 84 C0 74 ??     market+8: virtual IsValid (+14)
//   ... the country lookup through the country database (rel at +50, id offset byte at +94) ...
//   48 8D 4B 18 48 8B 01 FF 50 08 84 C0 74 ??     country+18h: virtual IsValid (+104)
//   48 8B D3 49 8B CE E8 rel                      seller(market, country)  (+118)
// The seller (4.6.2 Steam 140a0e2e0) returns unless the country has the policy's flag; then, for
// each resource other than the market currency (NEconomy.MARKET_RESOURCE, "trade") that the market
// trades, it sells capped_surplus (a CFixedResourceTable at country+2898h, read at +0x93 and +0xE2)
// in whole units: it pays the market currency (AddResource, limited to the room under its cap),
// moves the price and records the trade and last_month_surplus_sales.
// It takes nothing from the stockpile: the game's cap already removed what it sells.
constexpr char kSurplusSaleLoop[] =
    "48 8B 05 ?? ?? ?? ?? 4C 8B B0 ?? ?? ?? ?? 49 8D 4E ?? 48 8B 01 FF 50 ?? 84 C0 74 ?? "
    "49 8B 7F 08 49 63 47 14 48 8D 34 87 48 3B FE 74 ?? 8B 07 4C 8B 05 ?? ?? ?? ?? 4D 85 C0 74 ?? "
    "8B C8 81 E1 FF FF FF 00 41 3B 48 20 73 ?? 8B D1 48 03 D2 49 8B 48 18 48 8B 5C D1 08 48 85 DB 74 ?? "
    "39 43 ?? 74 ?? 48 8B 1D ?? ?? ?? ?? 48 8D 4B ?? 48 8B 01 FF 50 ?? 84 C0 74 ?? 48 8B D3 49 8B CE E8";
constexpr char kSurplusSeller[] =
    "48 89 4C 24 08 55 57 41 56 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 48 63 82 ?? ?? ?? ?? 45 33 C0 "
    "4C 8B F2 48 8B F9 85 C0 0F 8E ?? ?? ?? ?? 44 8B 0D ?? ?? ?? ?? 4C 8B D0 49 8B 86 ?? ?? ?? ?? 33 D2 "
    "44 39 08 74 ?? 41 FF C0 48 FF C2 48 83 C0 04 49 3B D2 7C ?? 48 81 C4 ?? ?? ?? ?? 41 5E 5F 5D C3 "
    "41 83 F8 FF 0F 84 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 8D 15 ?? ?? ?? ?? 4C 89 BC 24 ?? ?? ?? ?? "
    "E8 ?? ?? ?? ?? 49 8B D6 48 8B C8 4C 8B F8 E8 ?? ?? ?? ?? 49 8B 8E ?? ?? ?? ?? 88 45 ?? 48 63 41 0C";
constexpr char kSurplusSellerReread[] = "49 8B 86 ?? ?? ?? ?? 48 8B 08 49 8B C2 4A F7 2C E1";
constexpr size_t kSurplusSellerRereadAt = 0xE2;

struct SaleLocations {
    uint8_t* seller = nullptr;       // seller(market, country)
    uint8_t** gameState = nullptr;   // the game state global
    uint8_t** countryDb = nullptr;   // the country database global (cross-check)
    uint32_t market = 0;             // game state: CMarket*
    uint32_t marketValid = 0;        // market: the sub-object with IsValid
    uint32_t marketValidSlot = 0;
    uint32_t countryValid = 0;       // country: the sub-object with IsValid
    uint32_t countryValidSlot = 0;
    uint32_t countryId = 0;          // country: id (cross-check)
    uint32_t surplus = 0;            // country: capped_surplus, a {array*}
};

// False when this build has no Sell option (before 4.6.2) or the code is not as expected; `error`
// says which.
inline bool LocateSale(const locate::Image& img, SaleLocations& out, std::string& error) {
    using namespace locate;
    std::vector<uint8_t*> hits = FindInCode(img, kSurplusSaleLoop, 2);
    if (hits.size() != 1) {
        error = hits.empty() ? "no surplus seller in this build" : "the surplus sale loop matches twice";
        return false;
    }
    uint8_t* s = hits[0];
    out.gameState = reinterpret_cast<uint8_t**>(RelTarget(s + 3, s + 7));
    out.market = static_cast<uint32_t>(Disp32(s + 10));
    out.marketValid = s[17];
    out.marketValidSlot = s[23];
    out.countryDb = reinterpret_cast<uint8_t**>(RelTarget(s + 50, s + 54));
    out.countryId = s[94];
    out.countryValid = s[107];
    out.countryValidSlot = s[113];
    out.seller = RelTarget(s + 125, s + 129);
    if (!MatchAt(out.seller, Parse(kSurplusSeller)) ||
        !MatchAt(out.seller + kSurplusSellerRereadAt, Parse(kSurplusSellerReread)) ||
        Disp32(out.seller + 0x96) != Disp32(out.seller + kSurplusSellerRereadAt + 3) || out.market > 0x10000 ||
        out.marketValidSlot % 8 || out.countryValidSlot % 8) {
        error = "the surplus seller is not as expected";
        return false;
    }
    out.surplus = static_cast<uint32_t>(Disp32(out.seller + 0x96));
    return true;
}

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
