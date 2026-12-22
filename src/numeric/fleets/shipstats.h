#pragma once
#include "../numericbig.h"
#include "shipreuse.h"
#include "../../performance/shipmodifier.h"
#include "../../core/locate.h"
#include "shipstats_patterns.h"
#include "stathelpers_patterns.h"
namespace shipstats {
using numeric::Integer;
inline numeric::FastPath numericModifiers;
inline bool useAvx2 = false;
using SizeFn = uint8_t*(__fastcall*)(uint8_t*);
using SpecialFn = int(__fastcall*)(uint8_t*, int);
using TerritoryFn = uint32_t(__fastcall*)(uint8_t*);
using MaximumFn = int64_t*(__fastcall*)(int64_t*, uint8_t*, uint8_t*, uint8_t*, void*);
template <class T> T Read(const uint8_t* p, size_t offset) {
    return *reinterpret_cast<const T*>(p + offset);
}
struct Locations {
    uint8_t* functions[4]{};
    uint8_t* combined = nullptr;
    uint8_t* single = nullptr;
    SizeFn size = nullptr;
    SpecialFn special = nullptr;
    TerritoryFn territory = nullptr;
    uint8_t** modifierTypes = nullptr;
    const int* dynamic[3]{};
    const int64_t* growth[4]{};
    MaximumFn originals[3]{};
};
constexpr size_t kStolen[] = {14, 15, 15};
struct StatLayout {
    int flat[3], territory[3], bio[3], hullTier;
    size_t bioFlags, growth;
};
constexpr StatLayout kLegacyStats{{0x1e, 0x2e, 0x24}, {0x1ca, 0x1c8, 0x1c6}, {0x1ed, 0x201, 0x1ff}, 0x1ef,
                                  0xc8, 0x670};
constexpr StatLayout kBorealisStats{{0x20, 0x30, 0x26}, {0x1d6, 0x1d4, 0x1d2}, {0x1f9, 0x20d, 0x20b}, 0x1fb,
                                    0x100, 0x6a8};
inline Integer ScalarModifier(const Locations& l, uint8_t* modifiers, int id) {
    int count = Read<int>(modifiers, 0x1c);
    if (count < 0)
        throw std::runtime_error("invalid modifier count");
    auto ids = Read<int*>(modifiers, 0x10);
    auto values = Read<uint8_t*>(modifiers, 0x38);
    for (int i = 0; i < count; ++i)
        if (ids[i] == id) {
            int64_t value = Read<int64_t>(values, size_t(i) * 16);
            if (Read<uint32_t>(*l.modifierTypes, size_t(id) * 0xb0 + 0xa8) & 32)
                value = (std::max)(int64_t(0), (std::min)(int64_t(100000), value));
            return Integer(value);
        }
    return Integer();
}
// The numeric fixes need an exact sum even when it exceeds int64 and cancels
// against another term later. Share the search with fast_ship_modifiers only.
template <bool Pair>
inline Integer Lookup(const Locations& l, uint8_t* modifiers, int id, uint8_t* size) {
    const bool fast = numericModifiers.Active();
    const bool check = fast && numericModifiers.verify;
    Integer reference;
    if (!fast || check)
        reference = ScalarModifier(l, modifiers, id);
    // This is a read-only type mapping. Call it once, also in verification mode.
    const int specific = Pair ? l.special(size, id) : id;
    if constexpr (Pair) {
        if (!fast || check)
            reference += ScalarModifier(l, modifiers, specific);
    }
    if (!fast)
        return reference;

    const int count = Read<int>(modifiers, 0x1c);
    if (count < 0)
        throw std::runtime_error("invalid modifier count");
    const auto* ids = Read<const int32_t*>(modifiers, 0x10);
    const auto found = useAvx2 ? shipmod::FindAvx2<Pair>(ids, count, id, specific)
                               : shipmod::FindSse2<Pair>(ids, count, id, specific);
    auto value = [&](int type, int index) {
        const auto* values = Read<const uint8_t*>(modifiers, 0x38);
        const int64_t raw = Read<int64_t>(values, size_t(index) * 16);
        const bool clamp = (Read<uint32_t>(*l.modifierTypes, size_t(type) * 0xb0 + 0xa8) & 32) != 0;
        return Integer(shipmod::Clamped(raw, clamp));
    };
    Integer result = found.first < 0 ? Integer() : value(id, found.first);
    if constexpr (Pair) {
        if (found.second >= 0)
            result += value(specific, found.second);
    }
    if (check) {
        numericModifiers.Compared(result == reference);
        return reference;
    }
    return result;
}
inline Integer Modifier(const Locations& l, uint8_t* modifiers, int id) {
    return Lookup<false>(l, modifiers, id, nullptr);
}
inline Integer Combined(const Locations& l, uint8_t* size, uint8_t* modifiers, int id) {
    return Lookup<true>(l, modifiers, id, size);
}
inline bool IsFleet(uint8_t* fleet) {
    using Fn = bool(__fastcall*)(uint8_t*);
    auto object = fleet + 0x18;
    return reinterpret_cast<Fn>(Read<uint8_t*>(Read<uint8_t*>(object, 0), 0x20))(object);
}
inline Integer Maximum(const Locations& l, int kind, uint8_t* design, uint8_t* modifiers, uint8_t* fleet) {
    const size_t baseFields[] = {0x10, 0x130, 0x70};
    const auto& layout = l.single ? kBorealisStats : kLegacyStats;
    auto amount = Integer(Read<int64_t>(design, baseFields[kind]));
    auto size = l.size(design);
    amount += Combined(l, size, modifiers, layout.flat[kind]);
    auto multiplier =
        Combined(l, size, modifiers, layout.flat[kind] + 1) + Modifier(l, modifiers, l.dynamic[kind][design[0x468]]);
    if (IsFleet(fleet) && l.territory(fleet) < 2) {
        if (kind == 0) {
            amount += Modifier(l, modifiers, layout.territory[0]);
            multiplier += Modifier(l, modifiers, layout.territory[0] + 1);
        } else {
            int flat = layout.territory[kind];
            amount += Combined(l, size, modifiers, flat);
            multiplier += Combined(l, size, modifiers, flat + 1);
        }
    }
    auto bioSize = kind == 2 ? l.size(design) : size;
    if (Read<uint32_t>(bioSize, layout.bioFlags) & 0x4000) {
        if (kind == 0) {
            amount += Modifier(l, modifiers, layout.bio[0]);
            auto growth = Read<int64_t>(l.size(design), layout.growth);
            int tier = growth <= *l.growth[0]   ? 0
                       : growth <= *l.growth[1] ? 1
                       : growth <= *l.growth[2] ? 2
                       : growth <= *l.growth[3] ? 3
                                                : 4;
            multiplier += Modifier(l, modifiers, layout.bio[0] + 1) + Modifier(l, modifiers, layout.hullTier + tier);
        } else if (kind == 1) {
            auto growth = Read<int64_t>(l.size(design), layout.growth);
            amount += Modifier(l, modifiers, layout.bio[1]);
            multiplier += Modifier(l, modifiers, layout.bio[1] + 1);
            amount += Integer(growth) * Modifier(l, modifiers, layout.bio[1] + 2) / Integer(100000);
        } else {
            amount += Modifier(l, modifiers, layout.bio[2]);
            multiplier += Modifier(l, modifiers, layout.bio[2] + 1);
        }
    }
    multiplier += Integer(100000);
    if (multiplier.Negative())
        multiplier = Integer();
    return shipreuse::Scale(amount, multiplier);
}
inline uint8_t* Relative(uint8_t* p, size_t offset) {
    return locate::RelTarget(p + offset, p + offset + 4);
}
inline bool Locate(const locate::Image& image, Locations& l, std::string& error) {
    using namespace numericpatterns;
    auto legacy = locate::FindInCode(image, kShipMaxHull, 2);
    auto current = locate::FindInCode(image, kShipMaxHull460, 2);
    if (legacy.size() + current.size() != 1) {
        error = legacy.empty() && current.empty() ? "ship maximum hull: not found" : "ship maximum hull: ambiguous";
        return false;
    }
    bool is460 = !current.empty();
    l.functions[0] = is460 ? current.front() : legacy.front();
    const char* patterns[] = {is460 ? kShipMaxArmor460 : kShipMaxArmor, is460 ? kShipMaxShield460 : kShipMaxShield};
    for (int i = 1; i < 3; ++i) {
        l.functions[i] = locate::FindOne(image, "ship stat producer", patterns[i - 1], error);
        if (!l.functions[i])
            return false;
    }
    l.combined = locate::FindOne(image, "combined ship modifier", kCombinedShipModifier, error);
    if (!l.combined)
        return false;
    struct Operands {
        size_t size[3], combined[3], territory[3], dynamic[3], modifier[3], growth[4];
    };
    constexpr Operands oldOps{{0x344, 0x34d, 0x343}, {0x363, 0x368, 0x35e}, {0x5a2, 0x4b9, 0x599},
                              {0x544, 0x458, 0x536}, {0x421, 0x5a1, 0x472}, {0x74e, 0x7b3, 0x7c4, 0x7d8}};
    constexpr Operands currentOps{{0x34a, 0x35c, 0x34c}, {0x365, 0x377, 0x367}, {0x4f0, 0x4af, 0x4f1},
                                  {0x4b0, 0x46f, 0x4b1}, {0x4cd, 0x48c, 0x4ce}, {0x584, 0x594, 0x5a4, 0x5b6}};
    const auto& ops = is460 ? currentOps : oldOps;
    auto hull = l.functions[0];
    l.size = reinterpret_cast<SizeFn>(Relative(hull, ops.size[0]));
    l.territory = reinterpret_cast<TerritoryFn>(Relative(hull, ops.territory[0]));
    l.modifierTypes = reinterpret_cast<uint8_t**>(Relative(l.combined, 0x27));
    l.special = reinterpret_cast<SpecialFn>(Relative(l.combined, 0x5a));
    if (is460) {
        l.single = locate::FindOne(image, "single ship modifier", kSingleShipModifier460, error);
        if (!l.single)
            return false;
        if (Relative(l.single, 0x51) != reinterpret_cast<uint8_t*>(l.modifierTypes)) {
            error = "ship modifier lookup tables disagree";
            return false;
        }
    }
    auto modifierTarget = is460 ? l.single : reinterpret_cast<uint8_t*>(l.modifierTypes);
    for (int i = 0; i < 3; ++i) {
        auto p = l.functions[i];
        l.dynamic[i] = reinterpret_cast<int*>(Relative(p, ops.dynamic[i]));
        if (Relative(p, ops.size[i]) != reinterpret_cast<uint8_t*>(l.size) ||
            Relative(p, ops.combined[i]) != l.combined ||
            Relative(p, ops.territory[i]) != reinterpret_cast<uint8_t*>(l.territory) ||
            Relative(p, ops.modifier[i]) != modifierTarget) {
            error = "ship stat producer callee/global disagreement";
            return false;
        }
    }
    for (int i = 0; i < 4; ++i)
        l.growth[i] = reinterpret_cast<int64_t*>(Relative(hull, ops.growth[i]));
    return true;
}
} // namespace shipstats
