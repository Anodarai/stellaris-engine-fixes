// Locates spawn_system's functions and data (src/galaxy/spawnsystem_patterns.h) in a stellaris.exe
// mapped as an image, and checks that every hooked prologue is the one the hook moves.
#include "../src/galaxy/spawnsystem_patterns.h"
#include <cstdio>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: spawnsystem_native_test executable\n");
        return 1;
    }
    HMODULE module = LoadLibraryExA(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module)
        return 1;
    auto* base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(module) & ~uintptr_t(3));
    auto image = locate::Describe(base);
    spawnsystem::Locations l;
    std::string error;
    if (!spawnsystem::Locate(image, l, error)) {
        std::fprintf(stderr, "spawn_system: %s\n", error.c_str());
        return 1;
    }
    auto rva = [&](const void* p) { return static_cast<size_t>(static_cast<const uint8_t*>(p) - base); };
    std::printf("execute=%zx find=%zx spawn=%zx init=%zx generate=%zx arrays=%zx pixel=%zx distances=%zx length=%zx\n",
                rva(l.execute), rva(l.findPosition), rva(l.spawn), rva(l.initSystem), rva(l.generateMap),
                rva(l.databaseArrays), rva(l.pixelTable), rva(l.distances), rva(l.lengthSquared));
    std::printf("state=%zx db=%zx null=%zx systems=+0x%zx flags=+0x%zx id=+0x%zx position=+0x%zx slot +0x%zx "
                "lanes=+0x%zx count=+0x%zx to=+0x%zx size=0x%zx\n",
                rva(l.gameState), rva(l.systemDb), rva(l.nullSystem), l.stateSystems, l.stateFlags, l.objectId,
                l.positionBase, l.positionSlot, l.lanes, l.laneCount, l.laneTo, l.laneSize);

    // Every hooked function is distinct, and the three globals are distinct 8-byte data slots.
    const uint8_t* hooked[] = {l.execute,     l.findPosition,   l.spawn,      l.initSystem,
                               l.generateMap, l.databaseArrays, l.pixelTable, l.distances};
    for (size_t i = 0; i < std::size(hooked); ++i) {
        for (size_t j = i + 1; j < std::size(hooked); ++j) {
            if (hooked[i] == hooked[j]) {
                std::fprintf(stderr, "hooked functions %zu and %zu coincide\n", i, j);
                return 1;
            }
        }
    }
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const size_t imageSize = nt->OptionalHeader.SizeOfImage;
    for (auto* g : {l.gameState, l.systemDb, l.nullSystem}) {
        const auto at = rva(g);
        bool code = false;
        for (const auto& s : image.code)
            code |= reinterpret_cast<uint8_t*>(g) >= s.begin && reinterpret_cast<uint8_t*>(g) < s.end;
        if (at == 0 || at + 8 > imageSize || code || at % 8 != 0) {
            std::fprintf(stderr, "global %zx is not a data slot\n", at);
            return 1;
        }
    }
    if (l.gameState == l.systemDb || l.systemDb == l.nullSystem || l.gameState == l.nullSystem) {
        std::fprintf(stderr, "globals coincide\n");
        return 1;
    }
    // The layout the runtime reads: CPdxArray count 12 bytes after its data, 32-byte lanes.
    if (l.laneCount != l.lanes + 0xC || l.laneSize != 0x20 || l.objectId != 8) {
        std::fprintf(stderr, "unexpected galactic object layout\n");
        return 1;
    }

    // fast_hyperlane_distances: the A* and the table layout it is answered through.
    spawnsystem::DistanceLocations d;
    if (!spawnsystem::LocateDistances(image, l, d, error)) {
        std::fprintf(stderr, "fast_hyperlane_distances: %s\n", error.c_str());
        return 1;
    }
    std::printf("find_path=%zx table data=+0x%zx rows=+0x%zx lane length=+0x%zx\n", rva(d.findPath), d.tableData,
                d.tableRows, d.laneLength);
    for (const uint8_t* h : hooked) {
        if (h == d.findPath) {
            std::fprintf(stderr, "the A* coincides with another hooked function\n");
            return 1;
        }
    }
    // CTriangularLookupTable: two CPdxArrays (data at +8, 0x18 bytes each); 64-bit lane lengths.
    if (d.tableData != 8 || d.tableRows != 0x20 || d.laneLength != 0x10) {
        std::fprintf(stderr, "unexpected distance table or lane layout\n");
        return 1;
    }
    std::puts("spawn_system locations found");
    return 0;
}
