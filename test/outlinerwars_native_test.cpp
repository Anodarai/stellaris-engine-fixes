// Locates the outliner Wars group's functions and offsets in a stellaris.exe mapped as an image.
#include "../src/interface/outlinerwars/outlinerwars_patterns.h"
#include <cstdio>
int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: outlinerwars_native_test executable\n");
        return 1;
    }
    HMODULE module = LoadLibraryExA(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module)
        return 1;
    auto* base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(module) & ~uintptr_t(3));
    auto image = locate::Describe(base);
    outlinerwars::Locations l;
    std::string error;
    if (!outlinerwars::Locate(image, l, error)) {
        std::fprintf(stderr, "outliner wars: %s\n", error.c_str());
        return 1;
    }
    auto rva = [&](const void* p) { return static_cast<size_t>(static_cast<const uint8_t*>(p) - base); };
    std::printf("list: reload=%zx append=%zx type +%zx idler +%zx groups +%zx\n", rva(l.listReload),
                rva(l.appendGroup), l.listType, l.listIdler, l.listGroups);
    std::printf("group: ctor=%zx size %zx vtbl=%zx type +%zx idler +%zx new=%zx\n", rva(l.groupCtor), l.groupSize,
                rva(l.groupVtbl), l.groupType, l.groupIdler, rva(l.gameNew));
    std::printf("member: ctor=%zx size %zx vtbl=%zx idler +%zx boxes +%zx +%zx +%zx +%zx +%zx text=%zx\n",
                rva(l.memberCtor), l.memberSize, rva(l.memberVtbl), l.memberIdler, l.nameBox, l.systemBox, l.icon,
                l.upgradeIcon, l.progressBar, rva(l.changeString));
    std::printf("camera: select=%zx object=%zx system=%zx; player: state=%zx observed=%zx allow=%zx\n",
                rva(l.select), rva(l.focusObject), rva(l.focusSystem), rva(l.gameState), rva(l.accessLocalObserved),
                rva(l.allowGetPlayer));
    std::printf("wars: db=%zx id +%zx name +%zx sides +%zx/+%zx (%zx, +%zx) exhaustion +%zx/+%zx battles +%zx (%zx) "
                "country id +%zx wars +%zx/+%zx hostile=%zx\n",
                rva(l.warDb), l.warId, l.warName, l.warAttackers, l.warDefenders, l.participantStride,
                l.participantCountry, l.warExhaustion[0], l.warExhaustion[1], l.warBattles, l.battleStride,
                l.countryId, l.countryWars, l.countryWarCount, rva(l.isHostile));
    std::printf("systems: db=%zx id +%zx spatial +%zx owner +%zx presence +%zx incoming +%zx claims +%zx planets "
                "+%zx starbases +%zx name=%zx\n",
                rva(l.systemDb), l.systemId, l.systemSpatial, l.systemOwner, l.presence, l.incoming, l.claims,
                l.planets, l.starbases, rva(l.systemName));
    std::printf("starbases: db=%zx id +%zx occupier=%zx; planets: db=%zx id +%zx carrier +%zx slots %zx/%zx "
                "name=%zx bombarded=%zx invaded=%zx\n",
                rva(l.starbaseDb), l.starbaseId, rva(l.getOccupier), rva(l.planetDb), l.planetId, l.planetCarrier,
                l.carrierOwnerSlot, l.carrierControllerSlot, rva(l.planetName), rva(l.bombarded), rva(l.invaded));
    std::printf("fleets: db=%zx id +%zx owner +%zx selectable +%zx spatial +%zx combat=%zx power=%zx name=%zx\n",
                rva(l.fleetDb), l.fleetId, l.fleetOwner, l.fleetSelectable, l.fleetSpatial, rva(l.hasCombat),
                rva(l.militaryPower), rva(l.fleetName));
    // The layout checked in Ghidra on Steam 4.6.1 (re/outliner_wars.md); the earlier builds' differ
    // only in what the patterns read, so check the fields that the code above doesn't cross-check.
    const bool layout = l.groupIdler == 0x88 && l.memberIdler == 0x88 && l.nameBox == 0x1d0 &&
                        l.progressBar == 0x1f0 && l.warName == 0x28 && l.systemSpatial == 0x28 &&
                        l.systemId == 0x8 && l.fleetSelectable == 0x18 && l.fleetSpatial == 0x38 &&
                        l.carrierOwnerSlot + 8 == l.carrierControllerSlot && l.planetBombardment != 0;
    outlinerwars::SettingsLocations s;
    if (!outlinerwars::LocateSettings(image, s, l.groupType, error)) {
        std::fprintf(stderr, "outliner wars options: %s\n", error.c_str());
        return 1;
    }
    std::printf("options: init=%zx map=%zx custom=%zx t2e=%zx e2t=%zx title=%zx calls %zx %zx %zx %zx %zx %zx "
                "include=%zx wars token %x\n",
                rva(s.initPostRead), rva(s.tabMap), rva(s.customGroups), rva(s.tokenToEnum), rva(s.enumToToken),
                rva(s.groupString), rva(s.readCalls[0]), rva(s.readCalls[1]), rva(s.writeCalls[0]),
                rva(s.writeCalls[1]), rva(s.titleCalls[0]), rva(s.titleCalls[1]), rva(l.includeGroup), s.warsToken);
    // The megastructure group's title is COutlinerGroup::GetTitle, so our group's title goes through
    // the redirected GetOutlinerGroupString call.
    if (image.base + (l.groupVtbl[outlinerwars::kGroupGetTitle] - image.pointerBase) != s.groupTitle) {
        std::fprintf(stderr, "outliner wars options: the megastructure group has its own GetTitle\n");
        return 1;
    }
    outlinerwars::WindowLocations w;
    if (!outlinerwars::LocateEntryWindow(image, l, w, error)) {
        std::fprintf(stderr, "outliner wars entry window: %s\n", error.c_str());
        return 1;
    }
    std::printf("entry window: call=%zx gui types +%zx idler gui +%zx member window +%zx\n",
                rva(w.memberBaseCall), w.guiTypes, w.idlerGui, w.memberWindow);
    outlinerwars::WarWindowLocations ww;
    if (!outlinerwars::LocateWarWindow(image, l, ww, error)) {
        std::fprintf(stderr, "outliner wars war window: %s\n", error.c_str());
        return 1;
    }
    std::printf("war window: idler=%zx close=%zx show=%zx overview +%zx check +%zx/%zx\n",
                rva(reinterpret_cast<uint8_t*>(ww.idler)), rva(ww.closeTopBar), rva(ww.showForWar), ww.overview,
                ww.warCheck, ww.warCheckSlot);
    if (!layout) {
        std::fprintf(stderr, "outliner wars: layout differs from the checked one\n");
        return 1;
    }
    std::printf("ok\n");
    return 0;
}
