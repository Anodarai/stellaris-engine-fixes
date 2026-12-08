#pragma once

#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <memory>
#include <new>
#include <string>
#include <vector>

enum class LogLevel { Error, Warn, Info, Debug, Stats };
using LogFn = void (*)(LogLevel level, const char* component, const char* fmt, ...);

inline const char* LogLevelName(LogLevel level) {
    switch (level) {
    case LogLevel::Error:
        return "ERROR";
    case LogLevel::Warn:
        return "WARN";
    case LogLevel::Info:
        return "INFO";
    case LogLevel::Debug:
        return "DEBUG";
    case LogLevel::Stats:
        return "STATS";
    }
    return "ERROR";
}

// Moves the previous launch's log, if there is one, into `folder` (made if missing, as is its
// parent), named after the time it was last written to (UTC). Returns 0, or the Windows error that
// left the log where it was.
inline DWORD KeepOldLog(const std::wstring& log, const std::wstring& folder) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(log.c_str(), GetFileExInfoStandard, &data)) {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND ? 0 : error;
    }
    SYSTEMTIME t;
    if (!FileTimeToSystemTime(&data.ftLastWriteTime, &t))
        return GetLastError();
    CreateDirectoryW(folder.substr(0, folder.find_last_of(L'\\')).c_str(), nullptr);
    CreateDirectoryW(folder.c_str(), nullptr);
    wchar_t name[64];
    swprintf_s(name, L"\\stellaris-engine-fixes_%04u-%02u-%02u_%02u-%02u-%02u", unsigned(t.wYear), unsigned(t.wMonth),
               unsigned(t.wDay), unsigned(t.wHour), unsigned(t.wMinute), unsigned(t.wSecond));
    const std::wstring stem = folder + name;
    // A second log of the same second gets _2, _3, ...
    for (int i = 1; i < 100; ++i) {
        const std::wstring target = stem + (i > 1 ? L"_" + std::to_wstring(i) : std::wstring()) + L".log";
        if (MoveFileW(log.c_str(), target.c_str()))
            return 0;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            break;
    }
    return GetLastError();
}

// Deletes the oldest logs KeepOldLog put into `folder` until `limit` are left; 0 or less keeps all.
inline void PruneOldLogs(const std::wstring& folder, int limit) {
    if (limit <= 0)
        return;
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW((folder + L"\\stellaris-engine-fixes_*.log").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
        return;
    std::vector<std::wstring> names;
    do
        names.push_back(found.cFileName);
    while (FindNextFileW(search, &found));
    FindClose(search);
    std::sort(names.begin(), names.end()); // the time in the name: oldest first
    for (size_t i = 0; i + limit < names.size(); ++i)
        DeleteFileW((folder + L"\\" + names[i]).c_str());
}

// The caller serializes records and flushes them for live readers.
inline void WriteLogRecord(FILE* file, const SYSTEMTIME& t, LogLevel level, const char* component, const char* fmt,
                           va_list args) {
    char local[1024];
    va_list copy;
    va_copy(copy, args);
    int length = vsnprintf(local, sizeof(local), fmt, copy);
    va_end(copy);

    const char* message = local;
    std::unique_ptr<char[]> extended;
    if (length >= static_cast<int>(sizeof(local))) {
        size_t capacity = static_cast<size_t>(length) + 1;
        extended.reset(new (std::nothrow) char[capacity]);
        if (extended) {
            message = extended.get();
            length = vsnprintf(extended.get(), capacity, fmt, args);
            if (length >= 0 && static_cast<size_t>(length) >= capacity)
                length = -1;
        } else {
            length = -1;
        }
    }
    if (length < 0) {
        static constexpr char fallback[] = "[could not format log message]";
        message = fallback;
        length = sizeof(fallback) - 1;
    }

    fprintf(file, "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ %-5s %s | ", unsigned(t.wYear), unsigned(t.wMonth),
            unsigned(t.wDay), unsigned(t.wHour), unsigned(t.wMinute), unsigned(t.wSecond), unsigned(t.wMilliseconds),
            LogLevelName(level), component);
    const char* run = message;
    const char* end = message + length;
    for (const char* p = run; p != end; ++p) {
        unsigned char byte = static_cast<unsigned char>(*p);
        if (byte >= ' ' && byte != 0x7f && byte != '\\')
            continue;
        fwrite(run, 1, p - run, file);
        switch (byte) {
        case '\\':
            fputs("\\\\", file);
            break;
        case '\r':
            fputs("\\r", file);
            break;
        case '\n':
            fputs("\\n", file);
            break;
        case '\t':
            fputs("\\t", file);
            break;
        default:
            fprintf(file, "\\x%02X", unsigned(byte));
            break;
        }
        run = p + 1;
    }
    fwrite(run, 1, end - run, file);
    fputc('\n', file);
}
