// Ship damage is one calculation: do not narrow between modifiers, component
// adjustments and the damaged-hull penalty, where large signed terms can cancel.
#pragma once
#include "shipstats.h"
#include "componentmath.h"
#include "damagehelpers_patterns.h"
namespace shipdamage {
using numeric::Integer;
using shipstats::Read;
using componentmath::Mul;
using PtrFn = uint8_t*(__fastcall*)(uint8_t*);
using PairFn = bool(__fastcall*)(uint8_t*, uint8_t*);
using BoolFn = bool(__fastcall*)(uint8_t*);
using MainFn = int64_t*(__fastcall*)(int64_t*, uint8_t*, uint8_t*, uint8_t*, bool, void*);
using AdjustFn = int64_t*(__fastcall*)(uint8_t*, int64_t*, uint8_t*, bool, void*);
using PenaltyFn = int64_t*(__fastcall*)(int64_t*, uint8_t*, int);
constexpr size_t kStolen[] = {15, 15, 18};
struct ModifierIds {
    int initial, initialBio, initialAlternate, final, finalFlat, federation, finalBio, finalAlternate, home,
        inside, outside, special;
};
constexpr ModifierIds kCygnusIds{0x3a, 0x206, 0x20a, 0x40, 0x6a, 0x168, 0x205, 0x20b, 0x41, 0x1d2, 0x1d3,
                                 0x230};
constexpr ModifierIds kBorealisIds{0x3c, 0x214, 0x218, 0x43, 0x6d, 0x170, 0x213, 0x219, 0x44, 0x1de, 0x1df,
                                   0x23f};
struct Locations {
    shipstats::Locations stats;
    componentmath::Locations components;
    uint8_t* functions[3]{};
    uint8_t* originals[3]{};
    PtrFn owner = nullptr, federation = nullptr, system = nullptr, systemOwner = nullptr;
    PairFn member = nullptr, home = nullptr;
    BoolFn specialTerritory = nullptr;
    uint8_t** fleetDb = nullptr;
    uint8_t** nullFleet = nullptr;
    uint8_t** state = nullptr;
    const int* dynamic = nullptr;
    size_t fleetId = 0; // CFleet's own id, from the inlined lookup's `cmp [rdi+id],eax`
    size_t shipSize = 0x458, shipFleet = 0x998, ownerFederation = 0x1c38, ownerHome = 0x2e98;
    size_t categoryCount = 0x89c, categoryData = 0x890, componentKind = 0x1e1, componentValid = 0x40;
    size_t maximumHull = 0xef8, currentHull = 0xa40, stateModifiers = 0x290, nestedModifiers = 0;
    uint8_t designSizeSentinel = 14;
};
inline const ModifierIds& Ids(const Locations& l) {
    return l.stats.single ? kBorealisIds : kCygnusIds;
}
template <class F> F Virtual(uint8_t* object, size_t slot) {
    return reinterpret_cast<F>(Read<uint8_t*>(Read<uint8_t*>(object, 0), slot));
}
inline bool Valid(uint8_t* object, size_t slot) {
    return Virtual<BoolFn>(object, slot)(object);
}
inline uint8_t* Record(uint8_t* design) {
    auto definition = Virtual<PtrFn>(design, 0x10)(design);
    int index = Read<int>(design, 0x52c);
    if (index < 0 || index >= Read<int>(definition, 0x2c))
        index = 0;
    return Read<uint8_t*>(definition, 0x20) + size_t(index) * 0x110;
}
template <class F> void EachComponent(uint8_t* record, F visit) {
    int count = Read<int>(record, 0x24);
    if (count < 0)
        throw std::runtime_error("invalid design sections");
    auto sections = Read<uint8_t**>(record, 0x18);
    for (int i = 0; i < count; ++i) {
        auto section = sections[i];
        int n = Read<int>(section, 0x5c);
        if (n < 0)
            throw std::runtime_error("invalid section components");
        auto data = Read<uint8_t*>(section, 0x50);
        for (int j = 0; j < n; ++j)
            visit(Read<uint8_t*>(data, size_t(j) * 0x20 + 0x10));
    }
}
inline Integer ComponentModifier(const Locations& l, uint8_t* component, uint8_t* mods, int mode) {
    int count = Read<int>(component, l.categoryCount);
    if (count < 0)
        throw std::runtime_error("invalid component categories");
    auto data = Read<uint8_t*>(component, l.categoryData);
    Integer sum;
    for (int i = 0; i < count; ++i)
        sum += shipstats::Modifier(l.stats, mods, Read<int>(data, size_t(i) * 0x48 + 0x38 + mode * 4));
    return sum;
}
inline Integer Adjustments(const Locations& l, uint8_t* design, uint8_t* mods, bool weighted) {
    size_t count = 0;
    auto eligible = [&](uint8_t* c) { return Valid(c, l.componentValid) && (c[l.componentKind] & 0xfd) == 0; };
    // Keep the native two traversals and swap-last deduplication order. Only the
    // arithmetic and storage sizes change; virtual eligibility calls still occur twice.
    EachComponent(Record(design), [&](uint8_t* c) {
        if (eligible(c))
            ++count;
    });
    std::vector<uint8_t*> components;
    components.reserve(count);
    EachComponent(Record(design), [&](uint8_t* c) {
        if (eligible(c))
            components.push_back(c);
    });
    std::vector<int64_t> counts;
    counts.reserve(components.size());
    for (size_t i = 0; i < components.size(); ++i) {
        int64_t n = 1;
        for (size_t j = i + 1; j < components.size();)
            if (components[j] == components[i]) {
                components[j] = components.back();
                components.pop_back();
                ++n;
            } else
                ++j;
        counts.push_back(n);
    }
    Integer result;
    for (size_t i = 0; i < components.size(); ++i) {
        auto c = components[i];
        auto base = componentmath::Damage(l.components, c, c[l.componentKind] == 2, weighted);
        const auto first = ComponentModifier(l, c, mods, 0);
        const auto second = ComponentModifier(l, c, mods, 1);
        const bool skip = shipreuse::neutral.Active() && first.Zero() && second.Zero();
        if (skip && !shipreuse::neutral.verify)
            continue;
        auto changed = Mul(base, Integer(100000) + first);
        changed = Mul(changed, Integer(100000) + second);
        auto delta = (changed - base) * Integer(counts[i]);
        if (skip)
            shipreuse::neutral.Compared(delta.Zero());
        result += delta;
    }
    return result;
}
inline Integer Penalty(const Locations& l, uint8_t* ship, int id) {
    auto maximum = Integer(Read<int64_t>(ship, l.maximumHull));
    auto current = Integer((std::max)(int64_t(0), Read<int64_t>(ship, l.currentHull)));
    auto modifiers = Read<uint8_t*>(*l.state, l.stateModifiers) + l.nestedModifiers;
    auto value = shipstats::Modifier(l.stats, modifiers, id);
    if (maximum.Positive())
        value = Mul(value, componentmath::Divide(maximum - current, Mul(maximum, Integer(99000))));
    return value;
}
inline uint8_t* Fleet(const Locations& l, uint32_t id) {
    return game::ResolveRefOr(*l.fleetDb, id, l.fleetId, *l.nullFleet);
}
inline uint8_t* System(const Locations& l, uint8_t* ship) {
    auto object = ship + 0x20;
    // The virtual call returns an object pointer. The lookup reads its reference ID at +0x20.
    return l.system(Virtual<PtrFn>(object, 8)(object));
}
inline Integer Damage(const Locations& l, uint8_t* design, uint8_t* mods, uint8_t* ship, bool weighted) {
    const auto& ids = Ids(l);
    auto bioFlags = l.stats.single ? shipstats::kBorealisStats.bioFlags : shipstats::kLegacyStats.bioFlags;
    auto size = l.stats.size(ship + l.shipSize);
    auto combined = [&](int id) { return shipstats::Combined(l.stats, size, mods, id); };
    auto modifier = [&](int id) { return shipstats::Modifier(l.stats, mods, id); };
    auto factor = Integer(100000) + combined(ids.initial);
    auto flags = Read<uint32_t>(size, bioFlags);
    if (flags & 0x4000)
        factor += modifier(ids.initialBio);
    if (flags & 0x10000)
        factor += modifier(ids.initialAlternate);
    if (design[0x468] != l.designSizeSentinel)
        factor += modifier(l.dynamic[design[0x468]]);
    auto result = Mul(Integer(Read<int64_t>(design, weighted ? 0x380 : 0xd0)), factor);
    factor = Integer(100000) + combined(ids.final) + modifier(ids.finalFlat);
    auto owner = l.owner(ship);
    auto federation = l.federation(owner + l.ownerFederation);
    if (Valid(federation, 8)) {
        auto systemOwner = l.systemOwner(System(l, ship));
        if (Valid(systemOwner + 0x18, 8) &&
            (systemOwner == owner || l.member(l.federation(owner + l.ownerFederation), systemOwner)))
            factor += combined(ids.federation);
    }
    if (Read<uint32_t>(l.stats.size(design), bioFlags) & 0x4000)
        factor += modifier(ids.finalBio);
    if (Read<uint32_t>(l.stats.size(design), bioFlags) & 0x10000)
        factor += modifier(ids.finalAlternate);
    if (Valid(ship, 0x20)) {
        owner = l.owner(ship);
        if (l.home(owner + l.ownerHome, System(l, ship)))
            factor += combined(ids.home);
        auto fleet = Fleet(l, Read<uint32_t>(ship, l.shipFleet));
        if (Valid(fleet + 0x18, 0x20)) {
            factor += combined(l.stats.territory(fleet) < 2 ? ids.inside : ids.outside);
            if (l.specialTerritory(fleet))
                factor += combined(ids.special);
        }
    }
    result = Mul(result, factor) + Adjustments(l, design, mods, weighted);
    if (Valid(ship, 0x20))
        result = Mul(result, Integer(100000) + Penalty(l, ship, ids.final));
    return result;
}
inline bool Locate(const locate::Image& image, Locations& l, std::string& error) {
    if (!shipstats::Locate(image, l.stats, error) || !componentmath::Locate(image, l.components, error))
        return false;
    using namespace numericpatterns;
    const bool is460 = l.stats.single != nullptr;
    const char* const patterns[] = {is460 ? kShipAverageDamage460 : kShipAverageDamage,
                                    is460 ? kComponentAdjustments460 : kComponentAdjustments,
                                    is460 ? kDamagePenalty460 : kDamagePenalty};
    const char* const names[] = {"ship average damage", "ship component adjustments", "ship damaged hull penalty"};
    for (size_t i = 0; i < 3; ++i) {
        l.functions[i] = locate::FindOne(image, names[i], patterns[i], error);
        if (!l.functions[i])
            return false;
    }
    auto p = l.functions[0];
    auto adjustment = l.functions[1];
    auto penalty = l.functions[2];
    auto rel = [&](size_t offset) { return shipstats::Relative(p, offset); };
    l.owner = reinterpret_cast<PtrFn>(rel(is460 ? 0x787 : 0x912));
    l.federation = reinterpret_cast<PtrFn>(rel(is460 ? 0x7a3 : 0x92e));
    l.system = reinterpret_cast<PtrFn>(rel(is460 ? 0x7c6 : 0x951));
    l.systemOwner = reinterpret_cast<PtrFn>(rel(is460 ? 0x7ce : 0x959));
    l.member = reinterpret_cast<PairFn>(rel(is460 ? 0x803 : 0x98e));
    l.home = reinterpret_cast<PairFn>(rel(is460 ? 0x9e7 : 0xaf2));
    l.specialTerritory = reinterpret_cast<BoolFn>(rel(is460 ? 0xb9e : 0xe04));
    l.fleetDb = reinterpret_cast<uint8_t**>(rel(is460 ? 0xa6d : 0xb78));
    l.nullFleet = reinterpret_cast<uint8_t**>(rel(is460 ? 0xa9f : 0xbaa));
    l.fleetId = p[is460 ? 0xa99 : 0xba4];
    l.dynamic = reinterpret_cast<int*>(rel(is460 ? 0x550 : 0x68a));
    l.state = reinterpret_cast<uint8_t**>(shipstats::Relative(penalty, is460 ? 0x2f : 0x2c));
    auto modifierTarget = is460 ? l.stats.single : reinterpret_cast<uint8_t*>(l.stats.modifierTypes);
    if (rel(is460 ? 0xcde : 0xf48) != adjustment || rel(is460 ? 0xd0c : 0xf75) != penalty ||
        shipstats::Relative(penalty, is460 ? 0x3f : 0xcd) != modifierTarget) {
        error = "ship damage helper cross-check failed";
        return false;
    }
    if (is460) {
        if (!l.components.fieldShift || rel(0x389) != reinterpret_cast<uint8_t*>(l.stats.size) ||
            rel(0x3a4) != l.stats.combined || rel(0xab9) != reinterpret_cast<uint8_t*>(l.stats.territory) ||
            shipstats::Relative(adjustment, 0x339) != l.components.functions[1] ||
            shipstats::Relative(adjustment, 0x34c) != l.components.functions[0] ||
            shipstats::Relative(adjustment, 0x39a) != l.components.modifier ||
            shipstats::Relative(l.components.modifier, 0xa6) != reinterpret_cast<uint8_t*>(l.stats.modifierTypes)) {
            error = "ship damage producer cross-check failed";
            return false;
        }
        l.shipSize = Read<uint32_t>(p, 0x384);
        l.shipFleet = Read<uint32_t>(p, 0xa66);
        l.ownerFederation = Read<uint32_t>(p, 0x794);
        l.ownerHome = Read<uint32_t>(p, 0x9e2);
        l.componentKind = Read<uint32_t>(adjustment, 0xb3);
        l.componentValid = adjustment[0xac];
        l.categoryCount = Read<uint32_t>(l.components.modifier, 0x15);
        l.categoryData = Read<uint32_t>(l.components.modifier, 0x63);
        l.currentHull = Read<uint32_t>(penalty, 0x12);
        l.maximumHull = Read<uint32_t>(penalty, 0x1c);
        l.stateModifiers = Read<uint32_t>(penalty, 0x36);
        l.nestedModifiers = penalty[0x3d];
        l.designSizeSentinel = 15;
    }
    return true;
}
} // namespace shipdamage
