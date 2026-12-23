// [bugfixes] total_war_shared_occupation: the game's own hand-over of an occupied system's planets.
//
// CGalacticObject::CheckForFullOccupation(system, conqueror, owner) (4.6.1 Steam 140977610) runs when
// a planet or starbase changes controller. In a total war it calls ForEachCedeablePlanet(system,
// owner, std::function) with a lambda {conqueror, threat, 7} that sets each planet's owner; from
// 4.6.2 on that part is a function of its own, which CStarbase::ValidateOccupation calls as well.
// Every pattern has one match in every Windows build 4.5.2-4.6.2, except the lambda's two forms.
#pragma once

#include <string>

#include "../core/locate.h"

namespace totalwar {

// CGalacticObject::ForEachCedeablePlanet: the system's planet ids (data +16, count +26), the planet database (+51).
constexpr char kCedePlanets[] =
    "48 89 6C 24 18 56 57 41 56 48 83 EC 20 48 8B B9 ?? ?? 00 00 49 8B E8 48 63 81 ?? ?? 00 00 4C 8B F2 "
    "48 8D 34 87 48 3B FE 74 ?? 48 89 5C 24 48 90 48 8B 15 ?? ?? ?? ?? 8B 1F";
// ... the planet's id (+2), its carrier part (+15, +19) whose slot 58h gives the owner; the country's id (+31).
constexpr char kCedeOwner[] =
    "39 58 ?? 74 07 48 8B 05 ?? ?? ?? ?? 48 8D 48 ?? 48 8B 40 ?? 48 8D 54 24 58 FF 50 58 41 8B 4E ?? 39 08 "
    "75 ?? 48 8B 4D 38";

// CGalacticObject::ShouldDisplayOccupation: the country's validity part (+18, +22), the country
// database (+45), the system's cached owner, which is its starbase's (+57).
constexpr char kDisplay[] =
    "4C 89 44 24 18 56 57 41 56 41 57 48 83 EC 58 49 8B 41 ?? 49 8D 79 ?? 48 8B F1 4D 8B F1 48 8B CF 4C 8B FA "
    "FF 50 08 84 C0 75 40 48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? 44 8B 86 ?? ?? 00 00";
// ... mov rax,[rbx]; lea rdx,[rsp+24h]; mov rcx,rbx; call [rax+60h]: the planet's controller.
constexpr char kController[] = "48 8B 03 48 8D 54 24 24 48 8B CB FF 50 60";
// ... call CCountry::IsInWarTogetherWith(occupier, controller) (+10).
constexpr char kTogether[] =
    "48 8B 15 ?? ?? ?? ?? 48 8B CE E8 ?? ?? ?? ?? 84 C0 75 03 40 B5 01 48 83 C7 04 49 3B FC";

// CheckForFullOccupation: the occupier must be the new controller; call CCountry::GetWarWith (+19);
// the war's validity part (+30).
constexpr char kWarWith[] =
    "48 39 B5 38 04 00 00 0F 85 ?? ?? ?? ?? 49 8B D6 48 8B CE E8 ?? ?? ?? ?? 4C 8B F8 48 8D 48 ??";
// ... call CWar::IsTotalWar(war, country) (+6); the attackers' count (+27) and data (+43).
constexpr char kTotalWar[] =
    "48 8B D6 49 8B CF E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 8B 46 ?? 33 FF 49 63 8F ?? ?? 00 00 85 C9 7E ?? "
    "4C 8B C1 8B D7 49 8B 8F ?? ?? 00 00 48 83 C1 08";
// ... the side's war goal: attackers' (+1), defenders' (+6); its type's threat multiplier (+23).
constexpr char kThreat[] = "BB ?? ?? 00 00 B8 ?? ?? 00 00 83 FF FF 0F 44 D8 4A 8B 1C 3B 48 8B 9B ?? ?? 00 00";
// The lambda's flags (7) and vtable: in CheckForFullOccupation, or in 4.6.2's own function.
constexpr char kLambda[] = "48 89 5C 24 38 C6 44 24 40 07 48 8D 05 ?? ?? ?? ?? 48 89 44 24 48";
constexpr char kLambda462[] = "4C 89 44 24 20 4C 89 4C 24 28 C6 44 24 30 07 48 8D 05 ?? ?? ?? ?? 48 89 44 24 38";

// A lookup of a system by id, for the database (+9; 4.6.0+: +20). As in galaxy/spawnsystem_patterns.h.
constexpr char kSystemLookup[] =
    "44 8B 01 41 8B C8 48 8B 05 ?? ?? ?? ?? 81 E1 FF FF FF 00 3B 48 20 73 ?? 8B D1 48 8B 48 18 48 03 D2 "
    "4C 8B 7C D1 08 4D 85 FF 74 ?? 45 39 47 ?? 74 ?? 4C 8B 3D ?? ?? ?? ?? 4C 89 BC 24 ?? ?? ?? ?? 4C 3B FE";
constexpr char kSystemLookup460[] =
    "48 83 3D ?? ?? ?? ?? 00 74 ?? 45 8B 04 24 41 8B C8 48 8B 05 ?? ?? ?? ?? 81 E1 FF FF FF 00 3B 48 20 "
    "73 ?? 8B D1 48 8B 48 18 48 03 D2 48 8B 6C D1 08 48 85 ED 74 ?? 44 39 45 ??";

constexpr uint32_t kOwnerSlot = 0x58, kControllerSlot = 0x60, kValidSlot = 8; // fixed by the patterns
constexpr uint32_t kSideStride = 0x18, kSideCountry = 8;
constexpr unsigned char kSetOwnerFlags = 7;

struct Locations {
    uint8_t* cedePlanets = nullptr; // ForEachCedeablePlanet(system, country, std::function<void(TPdxRef<CPlanet>)>*)
    uint8_t* getWarWith = nullptr;  // CCountry::GetWarWith(country, other) -> CWar* (maybe invalid)
    uint8_t* isTotalWar = nullptr;  // CWar::IsTotalWar(war, country)
    uint8_t* together = nullptr;    // CCountry::IsInWarTogetherWith(country, other)
    uint8_t* lambdaVtbl = nullptr;
    uint8_t** systemDb = nullptr;
    uint8_t** planetDb = nullptr;
    uint8_t** countryDb = nullptr;
    uint32_t systemId = 0, systemPlanets = 0, systemPlanetCount = 0, systemOwner = 0; // 0x8, 0x558, 0x564, 0x1598
    uint32_t planetId = 0, planetCarrier = 0, countryId = 0, countryValid = 0;        // 0x18, 0x20, 0x20, 0x18
    uint32_t warValid = 0, attackers = 0, attackerCount = 0;                          // 0x18, 0x88, 0x94
    uint32_t attackerGoal = 0, defenderGoal = 0, threat = 0;                          // 0xd8, 0xf8, 0x588
};

inline bool Locate(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    const auto u32 = [](const uint8_t* p) { return static_cast<uint32_t>(Disp32(p)); };
    const auto global = [](uint8_t* p) { return reinterpret_cast<uint8_t**>(RelTarget(p, p + 4)); };
    uint8_t* cede = FindOne(img, "CGalacticObject::ForEachCedeablePlanet", kCedePlanets, error);
    uint8_t* owner = cede ? FindWithin(cede, 0xA0, "its owner check", kCedeOwner, error) : nullptr;
    uint8_t* display = owner ? FindOne(img, "CGalacticObject::ShouldDisplayOccupation", kDisplay, error) : nullptr;
    uint8_t* controller = display ? FindWithin(display, 0x220, "its controller check", kController, error) : nullptr;
    uint8_t* together = controller ? FindWithin(display, 0x320, "its allies check", kTogether, error) : nullptr;
    uint8_t* war = together ? FindOne(img, "CheckForFullOccupation's war", kWarWith, error) : nullptr;
    uint8_t* total = war ? FindWithin(war, 0x60, "CheckForFullOccupation's total war check", kTotalWar, error) : nullptr;
    uint8_t* threat = total ? FindWithin(total, 0x80, "CheckForFullOccupation's threat", kThreat, error) : nullptr;
    if (!threat)
        return false;
    std::string ignored;
    uint8_t* lambda = FindOne(img, "", kLambda, ignored);
    uint8_t* vtblOperand = lambda ? lambda + 13 : nullptr;
    if (!lambda && (lambda = FindOne(img, "the planet hand-over's lambda", kLambda462, error)) != nullptr)
        vtblOperand = lambda + 18;
    if (!vtblOperand)
        return false;
    // The hand-over goes through the iterator found above.
    bool callsCede = false;
    for (uint8_t* p = lambda; p < lambda + 0x60; ++p)
        callsCede |= *p == 0xE8 && RelTarget(p + 1, p + 5) == cede;
    if (!callsCede) {
        error = "the planet hand-over's lambda is not passed to ForEachCedeablePlanet";
        return false;
    }
    uint8_t* lookup = FindOne(img, "", kSystemLookup460, ignored);
    const bool later = lookup != nullptr;
    if (!lookup && !(lookup = FindOne(img, "the system lookup", kSystemLookup, error)))
        return false;
    l.cedePlanets = cede;
    l.getWarWith = RelTarget(war + 20, war + 24);
    l.isTotalWar = RelTarget(total + 7, total + 11);
    l.together = RelTarget(together + 11, together + 15);
    l.lambdaVtbl = RelTarget(vtblOperand, vtblOperand + 4);
    l.systemDb = global(lookup + (later ? 20 : 9));
    l.systemId = lookup[later ? 57 : 46];
    l.planetDb = global(cede + 51);
    l.countryDb = global(display + 45);
    l.systemPlanets = u32(cede + 16);
    l.systemPlanetCount = u32(cede + 26);
    l.systemOwner = u32(display + 57);
    l.planetId = owner[2];
    l.planetCarrier = owner[15];
    l.countryId = owner[31];
    l.countryValid = display[18];
    l.warValid = war[30];
    l.attackerCount = u32(total + 27);
    l.attackers = u32(total + 43);
    l.attackerGoal = u32(threat + 1);
    l.defenderGoal = u32(threat + 6);
    l.threat = u32(threat + 23);
    if (l.systemPlanetCount != l.systemPlanets + 12 || l.attackerCount != l.attackers + 12 ||
        owner[19] != l.planetCarrier || display[22] != l.countryValid || total[21] != l.countryId) {
        error = "total war occupation: the system, war or country layout is not as expected";
        return false;
    }
    return true;
}

} // namespace totalwar
