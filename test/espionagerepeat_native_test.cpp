// Locates the repeating espionage operations' functions and globals in a stellaris.exe mapped as an image.
#include "../src/interface/espionage/espionagerepeat_patterns.h"
#include <cstdio>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: espionagerepeat_native_test executable\n");
        return 1;
    }
    HMODULE module = LoadLibraryExA(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module)
        return 1;
    auto* base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(module) & ~uintptr_t(3));
    auto image = locate::Describe(base);
    espionagerepeat::Locations l;
    std::string error;
    if (!espionagerepeat::Locate(image, l, error)) {
        std::fprintf(stderr, "espionage repeat: %s\n", error.c_str());
        return 1;
    }
    auto rva = [&](const void* p) { return static_cast<size_t>(static_cast<const uint8_t*>(p) - base); };
    std::printf("create=%zx abort=%zx observed=%zx ctor=%zx valid=%zx alloc=%zx post=%zx\n", rva(l.createOp),
                rva(l.abortOp), rva(l.accessLocalObserved), rva(l.cmdCtor), rva(l.cmdIsValid), rva(l.allocate),
                rva(l.postCommand));
    std::printf("gameState=%zx opDb=%zx spyNetDb=%zx opTypeDb=%zx array=%zx/%zx checkState=%zx\n", rva(l.gameState),
                rva(l.opDatabase), rva(l.spyNetworkDatabase), rva(l.opTypeDatabase), l.opTypeDbArrayData,
                l.opTypeDbArrayCount, l.checkBoxState);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const size_t imageSize = nt->OptionalHeader.SizeOfImage;
    for (auto* g : {l.gameState, l.opDatabase, l.spyNetworkDatabase, l.opTypeDatabase}) {
        const auto at = rva(g);
        bool code = false;
        for (const auto& s : image.code)
            code |= reinterpret_cast<uint8_t*>(g) >= s.begin && reinterpret_cast<uint8_t*>(g) < s.end;
        if (at == 0 || at + 8 > imageSize || code || at % 8 != 0) {
            std::fprintf(stderr, "global %zx is not a data slot\n", at);
            return 1;
        }
    }
    if (l.opDatabase == l.spyNetworkDatabase || l.opDatabase == l.opTypeDatabase ||
        l.spyNetworkDatabase == l.opTypeDatabase) {
        std::fprintf(stderr, "database globals coincide\n");
        return 1;
    }
    std::puts("espionage repeat native: PASS");
    return 0;
}
