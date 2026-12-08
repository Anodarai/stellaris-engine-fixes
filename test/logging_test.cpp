#include "../src/core/logging.h"

#include <string>

static bool Write(const std::wstring& path) {
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"w") != 0 || !file)
        return false;
    fclose(file);
    return true;
}

static bool KeepsOldLogs() {
    wchar_t temp[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, temp))
        return false;
    const std::wstring root = temp + std::wstring(L"sef_logging_test_") + std::to_wstring(GetCurrentProcessId());
    const std::wstring log = root + L"\\test.log", folder = root + L"\\sefdata\\logs";
    CreateDirectoryW(root.c_str(), nullptr);
    bool ok = KeepOldLog(log, folder) == 0; // no previous log
    // Two logs last written in the same second are both kept.
    const SYSTEMTIME written{2026, 11, 0, 11, 18, 30, 5, 0};
    FILETIME time;
    SystemTimeToFileTime(&written, &time);
    for (int i = 0; i < 2; ++i) {
        ok = ok && Write(log);
        HANDLE file = CreateFileW(log.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        ok = ok && file != INVALID_HANDLE_VALUE && SetFileTime(file, nullptr, nullptr, &time);
        CloseHandle(file);
        ok = ok && KeepOldLog(log, folder) == 0 && GetFileAttributesW(log.c_str()) == INVALID_FILE_ATTRIBUTES;
    }
    const std::wstring stem = folder + L"\\stellaris-engine-fixes_2026-11-11_18-30-05";
    // No limit keeps both; a limit of 1 deletes the older and leaves other files alone.
    const std::wstring other = folder + L"\\notes.log";
    ok = ok && Write(other);
    PruneOldLogs(folder, 0);
    ok = ok && GetFileAttributesW((stem + L".log").c_str()) != INVALID_FILE_ATTRIBUTES;
    PruneOldLogs(folder, 1);
    ok = ok && GetFileAttributesW((stem + L".log").c_str()) == INVALID_FILE_ATTRIBUTES;
    ok = DeleteFileW((stem + L"_2.log").c_str()) && ok;
    ok = DeleteFileW(other.c_str()) && ok;
    RemoveDirectoryW(folder.c_str());
    RemoveDirectoryW((root + L"\\sefdata").c_str());
    RemoveDirectoryW(root.c_str());
    return ok;
}

static void Record(FILE* file, LogLevel level, const char* fmt, ...) {
    const SYSTEMTIME timestamp{2026, 11, 0, 11, 18, 30, 0, 123};
    va_list args;
    va_start(args, fmt);
    WriteLogRecord(file, timestamp, level, "test", fmt, args);
    va_end(args);
}

int main() {
    FILE* file = nullptr;
    if (tmpfile_s(&file) != 0 || !file) {
        fprintf(stderr, "Could not open a temporary log\n");
        return 1;
    }

    const std::string longMessage(2048, 'x');
    Record(file, LogLevel::Error, "mod\\name\r\nbad\t%s%c%c", " | field", 0x11, 0);
    Record(file, LogLevel::Warn, "%s", longMessage.c_str());
    Record(file, LogLevel::Info, "ready");
    Record(file, LogLevel::Debug, "name=caf\xc3\xa9");
    Record(file, LogLevel::Stats, "calls=%d avg_us=%.1f", 12, 5.5);
    rewind(file);
    std::string output;
    char buffer[4096];
    while (size_t size = fread(buffer, 1, sizeof(buffer), file))
        output.append(buffer, size);
    fclose(file);

    const std::string expected = "2026-11-11T18:30:00.123Z ERROR test | mod\\\\name\\r\\nbad\\t | field\\x11\\x00\n"
                                 "2026-11-11T18:30:00.123Z WARN  test | " +
                                 longMessage +
                                 "\n"
                                 "2026-11-11T18:30:00.123Z INFO  test | ready\n"
                                 "2026-11-11T18:30:00.123Z DEBUG test | name=caf\xc3\xa9\n"
                                 "2026-11-11T18:30:00.123Z STATS test | calls=12 avg_us=5.5\n";
    if (output != expected) {
        fprintf(stderr, "Unexpected log output:\n%s", output.c_str());
        return 1;
    }
    if (!KeepsOldLogs()) {
        fprintf(stderr, "Old logs were not kept\n");
        return 1;
    }
    puts("Log record format and old logs passed");
}
