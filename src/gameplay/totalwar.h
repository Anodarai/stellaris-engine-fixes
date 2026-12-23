// [bugfixes] total_war_shared_occupation: which occupied planets of a system change hands (no game
// access; totalwar_test). See re/total_war_occupation.md.
//
// In a total war a side takes a system it has occupied whole. The game settles that when the
// enemy's starbase is taken; a planet whose starbase is not (or no longer) the enemy's is
// never looked at again. Such planets of one enemy go to a single conqueror once every planet the
// enemy owns in the system is held by the conqueror or somebody fighting beside it: the starbase's
// owner if it is in that war too, as when the game settles it, else the planet's occupier.
#pragma once

#include <cstdint>
#include <vector>

namespace totalwar {

constexpr uint32_t kNone = 0xFFFFFFFF;

struct Planet {
    uint32_t owner = kNone;
    uint32_t controller = kNone;
};

struct Transfer {
    uint32_t enemy = kNone;
    uint32_t conqueror = kNone;
};

// `atTotalWar(a, b)`: a and b are on opposite sides of a war that a wages as a total war.
// `together(a, b)`: a and b fight on one side.
template <class AtTotalWar, class Together>
std::vector<Transfer> Transfers(const std::vector<Planet>& planets, uint32_t starbaseOwner, AtTotalWar atTotalWar,
                                Together together) {
    std::vector<Transfer> out;
    std::vector<uint32_t> seen;
    for (const Planet& p : planets) {
        const uint32_t enemy = p.owner;
        if (enemy == kNone || p.controller == kNone || p.controller == enemy)
            continue;
        if (enemy == starbaseOwner)
            continue; // the enemy's starbase stands or is occupied: the game settles this system
        bool done = false;
        for (uint32_t s : seen)
            done |= s == enemy;
        if (done)
            continue;
        seen.push_back(enemy);
        const auto beside = [&](uint32_t a, uint32_t b) { return a == b || together(a, b); };
        uint32_t conqueror = p.controller;
        if (starbaseOwner != kNone && beside(starbaseOwner, p.controller) && atTotalWar(starbaseOwner, enemy))
            conqueror = starbaseOwner;
        else if (!atTotalWar(conqueror, enemy))
            continue;
        bool whole = true;
        for (const Planet& other : planets) {
            if (other.owner == enemy)
                whole &= other.controller != kNone && other.controller != enemy && beside(conqueror, other.controller);
        }
        if (whole)
            out.push_back({enemy, conqueror});
    }
    return out;
}

} // namespace totalwar
