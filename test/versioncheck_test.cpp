#include "../src/core/gameversion.h"

#include <cstdio>
#include <cstring>

bool CheckDigest(const char* text, const char* expected) {
    char digest[65];
    sha256::HexDigest(reinterpret_cast<const uint8_t*>(text), std::strlen(text), digest);
    if (std::strcmp(digest, expected) == 0)
        return true;
    std::printf("wrong SHA-256: %s, wanted %s\n", digest, expected);
    return false;
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 2) {
        auto result = gameversion::Read(argv[1]);
        if (!result.build) {
            std::printf("no compatible build, SHA-256: %s, Windows error: %lu\n", result.hash, result.error);
            return 1;
        }
        std::printf("%s: %s\n", result.build->label, result.hash);
        return 0;
    }
    bool ok = CheckDigest("", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    ok &= CheckDigest("abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    ok &= CheckDigest("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
                      "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    // A readable executable with a foreign hash and a failed file read both fail closed.
    auto foreign = gameversion::Read(argv[0]);
    ok &= !foreign.build && !foreign.error && foreign.hash[0] != '\0';
    auto missing = gameversion::Read(L"versioncheck_test_nonexistent.exe");
    ok &= !missing.build && missing.error;
    return ok ? 0 : 1;
}
