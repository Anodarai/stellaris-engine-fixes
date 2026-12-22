// Weapon and strike-craft damage producers, retaining native decimal division rounding.
#pragma once
#include "../numericbig.h"
#include "shipreuse.h"
#include "../numericpatch.h"
#include "components_patterns.h"
#include "mean_patterns.h"
namespace componentmath {
using numeric::Integer;
template <class T> T Read(const uint8_t* p, size_t offset) {
    return *reinterpret_cast<const T*>(p + offset);
}
inline Integer Mul(const Integer& a, const Integer& b) {
    return a * b / Integer(100000);
}
inline Integer Divide(const Integer& value, const Integer& denominator) {
    if (denominator.Zero())
        return Integer(0xffffffffLL);
    if (value.Abs() < Integer(92233720368548LL))
        return value * Integer(100000) / denominator;
    if (denominator.Abs() < Integer(10000000000LL)) {
        auto whole = value / Integer(100000) * Integer(100000);
        return whole / denominator * Integer(100000) + (value % Integer(100000)) * Integer(100000) / denominator +
               (whole % denominator) * Integer(100000) / denominator;
    }
    return value / (denominator / Integer(100000));
}
inline Integer Mean(const uint8_t* p) {
    return Integer(Read<int64_t>(p, 0)) + Integer(Read<int64_t>(p, 8)) / Integer(2);
}
struct Locations {
    uint8_t* functions[2]{};
    uint8_t* modifier = nullptr;
    uint8_t* mean = nullptr;
    numericpatch::Block blocks[2];
    size_t fieldShift = 0;
    // Defines at 558,560,568,570,578,580,588,590,598,5a0 in the reviewed build.
    const int64_t* defines[10]{};
};
// The snapshot is both the cache key and the only input to the arithmetic.
// Unused fields stay zero. All offsets are in the same layout as the locators.
struct Inputs {
    int64_t strike, weighted;
    int64_t damage[2], interval, cooldown[2], scale;
    int64_t terms[6], weightScale, reduction, category;
    int64_t defines[10];
};
inline Inputs Capture(const Locations& l, const uint8_t* component, bool strike, bool weighted) {
    auto field = [&](size_t offset) { return component + (offset - l.fieldShift); };
    auto value = [&](size_t offset) { return Read<int64_t>(field(offset), 0); };
    Inputs in{};
    in.strike = strike;
    in.weighted = weighted;
    std::memcpy(in.damage, field(strike ? 0x1250 : 0x1218), sizeof in.damage);
    in.interval = value(strike ? 0x11e8 : 0x11e0);
    if (strike) {
        in.scale = Read<int>(field(0x11c8), 0);
    } else {
        std::memcpy(in.cooldown, field(0x11d0), sizeof in.cooldown);
        in.scale = value(0x11f8);
    }
    if (weighted) {
        constexpr size_t offsets[2][6] = {
            {0x1248, 0x1250, 0x11e8, 0x1230, 0x1240, 0x1238},
            {0x1280, 0x11f0, 0x1260, 0x1268, 0x1278, 0x1270}};
        for (size_t i = 0; i < 6; ++i)
            in.terms[i] = value(offsets[strike][i]);
        if (!strike)
            in.weightScale = value(0x1258);
        in.reduction = value(strike ? 0x1210 : 0x1200);
        in.category = *field(strike ? 0x11e0 : 0x1330);
        for (size_t i = 0; i < 10; ++i)
            in.defines[i] = *l.defines[i];
    }
    return in;
}
inline Integer Calculate(const Inputs& in) {
    auto mean = [](const int64_t* range) { return Integer(range[0]) + Integer(range[1]) / Integer(2); };
    auto term = [&](size_t i) { return Integer(in.terms[i]); };
    auto factor = [&](size_t i) { return Integer(in.defines[i]); };
    Integer result;
    if (in.strike) {
        result = mean(in.damage) * Integer(in.scale);
        auto denominator = Integer(in.interval);
        if (!denominator.Positive())
            denominator = Integer(100000);
        result = Divide(result, denominator);
    } else {
        auto denominator = (Integer(in.interval) + mean(in.cooldown)) / Integer(10);
        if (denominator < Integer(100))
            denominator = Integer(100);
        result = Mul(Divide(mean(in.damage), denominator), Integer(in.scale));
    }
    if (!in.weighted)
        return result;
    Integer weights;
    if (in.strike) {
        weights = Integer(100000) + Mul(term(0), factor(9)) + Divide(term(1), factor(3)) +
                  Mul(term(2) - Integer(100000), factor(6)) + Mul(term(3) - Integer(100000), factor(5)) +
                  Mul(term(4), factor(8)) + Mul(term(5) - Integer(100000), factor(7));
    } else {
        weights = Integer(200000) + Mul(term(0), factor(9)) + Mul(term(1), factor(4)) +
                  Divide(term(2), factor(3)) + Mul(term(3) - Integer(100000), factor(5)) +
                  Mul(term(4), factor(8)) + Mul(term(5) - Integer(100000), factor(7));
        weights = Mul(weights, Integer(in.weightScale));
    }
    result = Mul(result, weights);
    result = Mul(result, Integer(100000) + Mul(Integer(100000) - Integer(in.reduction), factor(2)));
    if (in.category == 1 || in.category == 2)
        result = Mul(result, factor(in.category - 1));
    return result;
}
inline Integer Damage(const Locations& l, const uint8_t* component, bool strike, bool weighted) {
    return shipreuse::Formula(shipreuse::component, Capture(l, component, strike, weighted), Calculate);
}
inline uint8_t* Relative(uint8_t* p, size_t offset) {
    return locate::RelTarget(p + offset, p + offset + 4);
}
template <bool Strike> bool Hook(numericpatch::Context& c, const void* data) {
    try {
        auto& l = *static_cast<const Locations*>(data);
        auto value = Damage(l, reinterpret_cast<uint8_t*>(c.rcx), Strike, (c.r8 & 255) != 0).Clamp();
        *reinterpret_cast<int64_t*>(c.rdx) = value;
        c.rax = c.rdx;
        return true;
    } catch (...) {
        return false;
    }
}
inline bool Locate(const locate::Image& image, Locations& l, std::string& error) {
    using namespace numericpatterns;
    auto old = locate::FindInCode(image, kWeaponDamage, 2);
    auto now = locate::FindInCode(image, kWeaponDamage460, 2);
    if (old.size() + now.size() != 1) {
        error = old.empty() && now.empty() ? "weapon average damage: not found" : "weapon average damage: ambiguous";
        return false;
    }
    bool is460 = !now.empty();
    l.functions[0] = is460 ? now.front() : old.front();
    l.fieldShift = is460 ? 0x58 : 0;
    l.functions[1] = locate::FindOne(image, "strike craft average damage",
                                    is460 ? kStrikeCraftDamage460 : kStrikeCraftDamage, error);
    l.modifier = locate::FindOne(image, "component modifier sum", is460 ? kComponentModifier460 : kComponentModifier,
                                 error);
    l.mean = locate::FindOne(image, "component range mean", kComponentRangeMean, error);
    if (!l.functions[0] || !l.functions[1] || !l.modifier || !l.mean)
        return false;
    const size_t weaponOffsets[] = {0x8a4, 0x8e2, 0x794, 0x4f0, 0x5d0, 0x465, 0, 0x348, 0x3da, 0x1a9};
    const size_t strikeOffsets[] = {0x6e5, 0x723, 0x5d5, 0x428, 0, 0x2ed, 0x37f, 0x1d0, 0x262, 0x12c};
    for (size_t i = 0; i < 10; ++i) {
        auto a = weaponOffsets[i] ? Relative(l.functions[0], weaponOffsets[i]) : nullptr;
        auto b = strikeOffsets[i] ? Relative(l.functions[1], strikeOffsets[i]) : nullptr;
        if (a && b && a != b) {
            error = "component damage defines disagree";
            return false;
        }
        l.defines[i] = reinterpret_cast<int64_t*>(a ? a : b);
    }
    if (Relative(l.functions[0], 0x3a) != l.mean || Relative(l.functions[1], 0x22) != l.mean) {
        error = "component mean cross-check failed";
        return false;
    }
    for (int i = 0; i < 2; ++i) {
        auto& b = l.blocks[i];
        b.at = l.functions[i];
        b.stolen = b.span = 5;
        b.returns = true;
        b.handler = i ? Hook<true> : Hook<false>;
        b.data = &l;
    }
    return true;
}
} // namespace componentmath
