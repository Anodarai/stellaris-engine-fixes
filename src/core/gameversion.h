#pragma once

#include <windows.h>

#include "sha256.h"

namespace gameversion {

struct Build {
    const char* label;
    char hash[65];
};

constexpr Build kBuilds[] = {
#define SEF_GAME_BUILD(label, hash) {label, hash},
#include "supported_game_builds.inc"
#undef SEF_GAME_BUILD
};

struct Result {
    const Build* build;
    char hash[65];
    DWORD error;
};

inline Result Read(const wchar_t* exe) {
    Result result{};
    HANDLE file = CreateFileW(exe, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        result.error = GetLastError();
        return result;
    }

    LARGE_INTEGER size{};
    HANDLE mapping = GetFileSizeEx(file, &size)
                         ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr)
                         : nullptr;
    const auto* bytes = mapping ? static_cast<const uint8_t*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)) : nullptr;
    if (bytes) {
        // Disk I/O errors in mapped pages otherwise escape as an in-page exception.
        __try {
            sha256::HexDigest(bytes, static_cast<size_t>(size.QuadPart), result.hash);
        } __except (GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
            result.error = ERROR_READ_FAULT;
        }
        UnmapViewOfFile(bytes);
    } else {
        result.error = GetLastError();
    }
    if (mapping)
        CloseHandle(mapping);
    CloseHandle(file);
    if (result.error)
        return result;

    for (const Build& build : kBuilds) {
        if (lstrcmpA(result.hash, build.hash) == 0) {
            result.build = &build;
            break;
        }
    }
    return result;
}

inline Result g_hostBuild{};

} // namespace gameversion
