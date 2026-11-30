// Locates the ship design library's designer functions in a stellaris.exe mapped as an image.
#include "../src/interface/ship_design/shipdesignlibrary_patterns.h"
#include <cstdio>
int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: shipdesignlibrary_native_test executable\n");
        return 1;
    }
    HMODULE module = LoadLibraryExA(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module)
        return 1;
    auto* base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(module) & ~uintptr_t(3));
    auto image = locate::Describe(base);
    shipdesignlibrary::Locations l;
    std::string error;
    if (!shipdesignlibrary::Locate(image, l, error)) {
        std::fprintf(stderr, "ship design library: %s\n", error.c_str());
        return 1;
    }
    auto rva = [&](const void* p) { return static_cast<size_t>(static_cast<const uint8_t*>(p) - base); };
    std::printf("ctor=%zx dtor=%zx growth=%zx load=%zx role=%zx allowed=%zx canBuild=%zx stage=%zx\n",
                rva(l.designCtor), rva(l.designDtor), rva(l.createGrowthStages), rva(l.loadDesign), rva(l.rolePicker),
                rva(l.allowed), rva(l.canBuild), rva(l.growthStage));
    std::printf("sectionSet=%zx resources=%zx recalc=%zx setSection=%zx popup=%zx prereqs=%zx\n",
                rva(l.sectionSetComponent), rva(l.updateResources), rva(l.recalc), rva(l.setSection), rva(l.popupOk),
                rva(l.sectionPrereqs));
    std::printf("idler=%zx shipSizes=%zx templates=%zx\n", rva(l.idler), rva(l.shipSizes), rva(l.templates));
    // The three globals are 8-byte slots in a data section (.data is uninitialized in the file and
    // still mapped, so check the whole image instead of initialized sections only).
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const size_t imageSize = nt->OptionalHeader.SizeOfImage;
    for (auto* g : {l.idler, l.shipSizes, l.templates}) {
        const auto at = rva(g);
        bool code = false;
        for (const auto& s : image.code)
            code |= reinterpret_cast<uint8_t*>(g) >= s.begin && reinterpret_cast<uint8_t*>(g) < s.end;
        if (at == 0 || at + 8 > imageSize || code || at % 8 != 0) {
            std::fprintf(stderr, "global %zx is not a data slot\n", at);
            return 1;
        }
    }
    if (l.idler == l.shipSizes || l.shipSizes == l.templates) {
        std::fprintf(stderr, "globals coincide\n");
        return 1;
    }
    // The layout read from the code: the GOG 4.5.2 PDB's in every 4.5.x build; in 4.6.0 the values
    // checked by aligning paired 4.5.4/4.6.0 functions (re/ship_design_library.md, "4.6.0").
    const auto& y = l.layout;
    std::printf("layout: component key %zx, section key %zx slots %zx/%zx sizes %zx/%zx all %zx fits %zx/%zx\n",
                y.componentKey, y.sectionKey, y.sectionSlots, y.sectionSlotCount, y.sectionSizes, y.sectionSizeCount,
                y.sectionAllSizes, y.sectionFits, y.sectionFitCount);
    std::printf("layout: ship size slots %zx/%zx required %zx/%zx db %zx/%zx, set key %zx components %zx/%zx, "
                "templates %zx %zx %zx %zx %zx\n",
                y.shipSizeSlots, y.shipSizeSlotCount, y.shipSizeRequiredSets, y.shipSizeRequiredSetCount,
                y.shipSizeDbData, y.shipSizeDbCount, y.setKey, y.setComponents, y.setComponentCount,
                y.templatesSections, y.templatesSets, y.templatesComponentArrays[0], y.templatesComponentArrays[1],
                y.templatesComponentArrays[2]);
    const bool v46 = y.shipSizeSlots == 0xa38;
    const bool layout =
        v46 ? y.componentKey == 0x10 && y.sectionKey == 0x10 && y.sectionSlots == 0x1c0 &&
                  y.sectionSlotCount == 0x1cc && y.sectionSizes == 0x230 && y.sectionSizeCount == 0x23c &&
                  y.sectionAllSizes == 0x240 && y.sectionFits == 0x250 && y.sectionFitCount == 0x25c &&
                  y.shipSizeSlotCount == 0xa44 && y.shipSizeRequiredSets == 0xa90 &&
                  y.shipSizeRequiredSetCount == 0xa9c && y.shipSizeDbData == 0x58 && y.shipSizeDbCount == 0x64 &&
                  y.setKey == 0x10 && y.setComponents == 0x100 && y.setComponentCount == 0x10c &&
                  y.templatesSections == 0x18 && y.templatesSets == 0x30 && y.templatesComponentArrays[0] == 0x48 &&
                  y.templatesComponentArrays[1] == 0x60 && y.templatesComponentArrays[2] == 0x78
            : y.componentKey == shipdesignlibrary::kComponentKey && y.sectionKey == shipdesignlibrary::kSectionKey &&
                  y.sectionSlots == shipdesignlibrary::kSectionSlots &&
                  y.sectionFitCount == shipdesignlibrary::kSectionFitCount &&
                  y.shipSizeSlots == shipdesignlibrary::kShipSizeSlots &&
                  y.shipSizeRequiredSets == shipdesignlibrary::kShipSizeRequiredSets &&
                  y.shipSizeDbData == shipdesignlibrary::kShipSizeDbData &&
                  y.setKey == shipdesignlibrary::kSetKey && y.setComponents == shipdesignlibrary::kSetComponents &&
                  y.templatesSections == 0 && y.templatesSets == shipdesignlibrary::kTemplatesSets &&
                  y.templatesComponentArrays[2] == shipdesignlibrary::kTemplatesComponentArrays[2];
    if (!layout) {
        std::fprintf(stderr, "ship design layout differs from the checked one\n");
        return 1;
    }
    std::puts("ship design library locations found");
    return 0;
}
