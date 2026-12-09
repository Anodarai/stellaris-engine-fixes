// Locates the fleet automation settings' functions and offsets in a stellaris.exe mapped as an image.
// Builds before 4.6.0 have no checked keys in the automation order: the feature is off there, and
// the test only checks that it says so.
#include "../src/automation/fleetautomation_patterns.h"
#include <cstdio>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: fleetautomation_native_test executable\n");
        return 1;
    }
    HMODULE module = LoadLibraryExA(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module)
        return 1;
    auto* base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(module) & ~uintptr_t(3));
    auto image = locate::Describe(base);
    std::string error;
    if (!fleetautomation::HasCheckedKeys(image)) {
        std::printf("no checked keys in the automation order (before 4.6.0): fleet automation settings off\n");
        return 0;
    }
    fleetautomation::Locations l;
    if (!fleetautomation::Locate(image, l, error)) {
        std::fprintf(stderr, "fleet automation: %s\n", error.c_str());
        return 1;
    }
    auto rva = [&](const void* p) { return static_cast<size_t>(static_cast<const uint8_t*>(p) - base); };
    std::printf("menu: science=%zx toggle=%zx special=%zx ctor=%zx label +%zx localize=%zx text=%zx dtor=%zx\n",
                rva(l.populateScience), rva(l.addToggle), rva(l.addSpecialProjects), rva(l.toggleCtor),
                l.toggleLabel, rva(l.localize), rva(l.changeText), rva(l.destroyString));
    std::printf("config: commit=%zx actions +%zx flags +%zx byte +%zx keys +%zx; order: flags +%zx keys +%zx\n",
                rva(l.commit), l.configActionCount, l.configFlags, l.configByte, l.configKeys, l.orderFlags,
                l.orderKeys);
    std::printf("button: potential=%zx slot=%zx base=%zx fleet +%zx; fleets: db=%zx id +%zx class +%zx owner +%zx; "
                "countries: db=%zx id +%zx\n",
                rva(l.isPotential), rva(l.isPotentialSlot), rva(l.orderButtonIsPotential), l.buttonFleet,
                rva(l.fleetDb), l.fleetId, l.fleetType, l.fleetOwner, rva(l.countryDb), l.countryId);
    std::printf("targets: automate=%zx science=%zx survey=%zx site=%zx site type +%zx key +%zx systems: db=%zx id "
                "+%zx owner +%zx distance=%zx star=%zx valid slot %zx new=%zx orbit %zx=%zx\n",
                rva(l.buildAutomateCall), rva(l.buildScienceCall), rva(l.surveyCall), rva(l.siteValidCall),
                l.siteType, l.typeKey, rva(l.systemDb), l.systemId, l.systemOwner, rva(l.calcDistance),
                rva(l.starPlanet), l.planetValidSlot, rva(l.gameNew), l.orbitSize, rva(l.orbitCtor));
    std::printf("anomalies: carrier +%zx slot %zx has=%zx anomaly +%zx level +%zx has level +%zx; power=%zx "
                "hostile=%zx presence +%zx planets +%zx\n",
                l.planetCarrier, l.hasAnomalySlot, rva(l.hasAnomaly), l.carrierAnomaly, l.anomalyLevel,
                l.anomalyHasLevel, rva(l.ow.militaryPower), rva(l.ow.isHostile), l.ow.presence, l.ow.planets);
    std::printf("military: country type +%zx system=%zx distance=%zx follow %zx new, +10=%x +18=%x vtbl=%zx coord=%zx "
                "null order=%zx possible slot %zx\n",
                l.countryType, rva(l.getSystem), rva(l.getDistance), l.followSize, l.followWord, l.followType,
                rva(l.followVtbl), rva(l.coordVtbl), rva(l.nullOrder), l.orderPossibleSlot);
    std::printf("armies: power=%zx colonies=%zx planet colony +%zx id +%zx strength=%zx ratio=%zx >> %u land=%zx "
                "vtbl=%zx size %zx\n",
                rva(l.armyPower), rva(l.colonyDb), l.planetColony, l.colonyId, rva(l.colonyStrength),
                rva(l.invadeRatio), l.invadeShift, rva(l.landCtor), rva(l.landVtbl), l.landSize);
    std::printf("groups: try=%zx automate vtbl=%zx sub +%zx abort %zx current +%zx add=%zx state=%zx design=%zx "
                "create=%zx addship=%zx copy=%zx name=%zx merge %zx type %x vtbl=%zx +%zx +%zx +%zx\n",
                rva(l.tryStart), rva(l.automateVtbl), l.subOrder, l.orderAbortSlot, l.fleetOrder, rva(l.addOrder),
                rva(l.gameState), rva(l.nullFleetDesign), rva(l.createFleet), rva(l.addShip), rva(l.copySplit),
                rva(l.createName), l.mergeSize, l.mergeType, rva(l.mergeVtbl), l.mergeTarget, l.mergeCountry, l.mergeByte);
    std::printf("        embark=%zx orbit=%zx armies=%zx id +%zx owner +%zx colony carrier +%zx armies +%zx/+%zx "
                "ships +%zx/+%zx db=%zx id +%zx power=%zx army +%zx land colony +%zx\n",
                rva(l.canEmbark), rva(l.moveToOrbit), rva(l.armyDb), l.armyId, l.armyOwner, l.colonyCarrier,
                l.colonyArmies, l.colonyArmyCount, l.fleetShips, l.fleetShipCount, rva(l.shipDb), l.shipId,
                rva(l.shipPower), l.shipArmy, l.landColony);
    fleetautomation::PanelLocations p;
    if (!fleetautomation::LocatePanel(image, l, p, error)) {
        std::fprintf(stderr, "fleet automation's options panel: %s\n", error.c_str());
        return 1;
    }
    std::printf("panel: item %zx new=%zx ctor=%zx window +%zx list +%zx items +%zx add %zx insert=%zx clear %zx head "
                "+%zx next +%zx dirty +%zx refresh %zx create=%zx children +%zx hide=%zx types +%zx\n",
                p.itemSize, rva(p.itemNew), rva(p.itemCtor), p.menuWindow, p.menuList, p.menuItems, p.listAddSlot,
                rva(p.insertItem), p.listClearSlot, p.listHead, p.nodeNext, p.itemDirty, p.listRefreshSlot,
                rva(p.createWindow), p.windowChildren, rva(p.stayHidden), p.guiTypes);
    std::printf("apply to all: collect=%zx default=%zx build=%zx config dtor=%zx\n", rva(p.collectKeys),
                rva(p.postDefault), rva(p.buildConfig), rva(p.configDtor));
    const bool panel = p.itemSize == 0x2f0 && p.menuWindow == 0x928 && p.menuItems == 0x950 && p.listAddSlot == 0x20 &&
                       p.listClearSlot == 0xd0 && p.listHead == 0x100 && p.nodeNext == 0x10 && p.itemDirty == 9 &&
                       p.listRefreshSlot == 0x100 && p.windowChildren == 0x870 && p.guiTypes == 0x110;
    if (!panel) {
        std::fprintf(stderr, "fleet automation's options panel: the layout differs from 4.6.1's\n");
        return 1;
    }
    // The layout checked in Ghidra on Steam 4.6.1 (re/fleet_automation.md); 4.6.0 has the same. 4.6.2
    // moved CCountry's fields by 0x40, renumbered tokens by one and HasAnomaly two vtable slots down.
    const bool v462 = !locate::FindInCode(image, fleetautomation::kWriteKeys462, 1).empty();
    const bool layout = l.countryType == (v462 ? 0x2f28u : 0x2ee8u) && l.followSize == 0x60 && l.followWord == 0x100 &&
                        l.followType == (v462 ? 0x33a2u : 0x33a1u) && l.orderPossibleSlot == 0xa0 && l.toggleLabel == 0x2b0 && l.configActionCount == 0x14 && l.configFlags == 0x30 &&
                        l.configKeys == 0x38 && l.orderFlags == 0x70 && l.orderKeys == 0x58 && l.buttonFleet == 0x10 &&
                        l.fleetId == 0x30 && l.fleetType == 0x1280 && l.fleetOwner == 0x448 && l.countryId == 0x20 &&
                        l.siteType == 0xe0 && l.typeKey == 0x10 && l.systemId == 0x8 && l.systemOwner == 0x1598 &&
                        l.planetValidSlot == 0x20 && l.orbitSize == 0x60 && l.planetCarrier == 0x20 &&
                        l.hasAnomalySlot == (v462 ? 0x1c0u : 0x1d0u) && l.carrierAnomaly == 0x560 && l.anomalyLevel == 0x98 &&
                        l.anomalyHasLevel == 0xa8 && l.planetColony == 0xe0 && l.colonyId == 0x10 &&
                        l.invadeShift == 15 && l.landSize == 0x50 && l.landColony == 0x28 && l.subOrder == 8 &&
                        l.orderAbortSlot == 0x50 && l.fleetOrder == 0x2c8 && l.mergeSize == 0x38 &&
                        l.mergeType == (v462 ? 0x350bu : 0x350au) && l.mergeTarget == 0x28 && l.mergeCountry == 0x2c && l.mergeByte == 0x30 &&
                        l.armyId == 0x10 && l.armyOwner == 0x16c && l.colonyCarrier == 0x10f8 && l.colonyArmies == 0xd0 &&
                        l.colonyArmyCount == 0xdc && l.fleetShips == 0x320 && l.fleetShipCount == 0x32c &&
                        l.shipId == 0x18 && l.shipArmy == 0xb28;
    if (!layout) {
        std::fprintf(stderr, "fleet automation: the layout differs from the one checked in Ghidra\n");
        return 1;
    }
    std::printf("OK\n");
    return 0;
}
