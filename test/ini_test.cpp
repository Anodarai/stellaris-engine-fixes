#include "../src/core/ini.h"

#include <cstdio>
#include <string>

namespace {
int g_failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        printf("FAIL: %s\n", what);
    }
}

void TestBasicParsing() {
    ini::File f;
    f.Parse("\xEF\xBB\xBF"
            "; leading comment\r\n"
            "# hash comment\r\n"
            "orphan = 1\r\n"
            "\r\n"
            "[Speed]\r\n"
            "  batch_ticks = 1  \r\n"
            "in_tick_frame_ms=33\r\n"
            "bad_int = nope\r\n"
            "neg_int = -1\r\n"
            "hex_int = 0x10\r\n"
            "leading_zero = 010\r\n"
            "batch_ticks = 0\r\n"
            "\r\n"
            "[headless]\r\n"
            "affinity = \"0-5\"\r\n"
            "device = 'warp'\r\n"
            "empty_val =\r\n"
            "\r\n"
            "[speed]\r\n"
            "extra_key = 7\r\n");

    Check(f.Loaded() && f.Exists(), "loaded and exists");
    Check(f.GetInt("speed", "batch_ticks", 99) == 1, "case-insensitive section and first duplicate wins");
    Check(f.GetInt("SPEED", "BATCH_TICKS", 99) == 1, "case-insensitive key");
    Check(f.GetInt("speed", "in_tick_frame_ms", 0) == 33, "decimal int");
    Check(f.GetInt("speed", "bad_int", 42) == 0, "non-numeric present value parses as 0");
    Check(f.GetInt("speed", "neg_int", 0) == -1, "negative int");
    Check(f.GetInt("speed", "hex_int", 0) == 16, "0x hex int");
    Check(f.GetInt("speed", "leading_zero", 0) == 10, "leading zero stays base 10");
    Check(f.GetInt("speed", "missing", 77) == 77, "missing key returns fallback");
    Check(f.GetInt("missing_section", "k", 55) == 55, "missing section returns fallback");
    Check(f.GetInt("speed", "extra_key", 5) == 5, "repeated section is skipped, as Windows does");
    Check(f.GetString("headless", "affinity", "x") == "0-5", "double-quoted string stripped");
    Check(f.GetString("headless", "device", "x") == "warp", "single-quoted string stripped");
    Check(f.GetString("headless", "empty_val", "fallback") == "", "empty value overrides fallback");
    Check(f.GetString("headless", "missing", "fallback") == "fallback", "missing string returns fallback");
    Check(f.GetInt("headless", "empty_val", 5) == 0, "empty int value parses as 0");

    const ini::Section* sec = f.FindSection("speed");
    Check(sec != nullptr && sec->entries.size() == 7, "the first section's entries, duplicates kept");
    if (sec && sec->entries.size() == 7) {
        Check(sec->entries[0].key == "batch_ticks" && sec->entries[0].rawValue == "1", "first duplicate entry");
        Check(sec->entries[6].key == "batch_ticks" && sec->entries[6].rawValue == "0", "second duplicate entry");
    }
}

void TestFileIo() {
    wchar_t dir[MAX_PATH], path[MAX_PATH];
    Check(GetTempPathW(MAX_PATH, dir) != 0, "temp dir");
    Check(GetTempFileNameW(dir, L"sef", 0, path) != 0, "temp file");
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(h != INVALID_HANDLE_VALUE, "open temp file");
    if (h != INVALID_HANDLE_VALUE) {
        const char data[] = "[updates]\ncheck_on_startup=0\n[fleet_automation]\ndangerous_dig_sites=a, b\n";
        DWORD written = 0;
        WriteFile(h, data, sizeof(data) - 1, &written, nullptr);
        CloseHandle(h);
    }
    ini::File f;
    Check(f.LoadFromFile(path), "LoadFromFile succeeds");
    Check(f.GetInt("updates", "check_on_startup", 1) == 0, "file int");
    Check(f.GetString("fleet_automation", "dangerous_dig_sites", "") == "a, b", "file string");

    // UTF-16LE with a BOM, as Notepad's "Unicode" saves it; GetPrivateProfileInt reads these too.
    h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(h != INVALID_HANDLE_VALUE, "open temp file for UTF-16");
    if (h != INVALID_HANDLE_VALUE) {
        const wchar_t data[] = L"\xFEFF[updates]\r\ncheck_on_startup=0\r\n[headless]\r\ndevice=w\x00E4rp\r\n";
        DWORD written = 0;
        WriteFile(h, data, sizeof(data) - sizeof(wchar_t), &written, nullptr);
        CloseHandle(h);
    }
    Check(f.LoadFromFile(path), "UTF-16 LoadFromFile succeeds");
    Check(f.GetInt("updates", "check_on_startup", 1) == 0, "UTF-16 file int");
    Check(f.GetString("headless", "device", "") == "w\xC3\xA4rp", "UTF-16 file string as UTF-8");
    DeleteFileW(path);

    Check(!f.LoadFromFile(path), "missing file returns false");
    Check(f.Loaded() && !f.Exists(), "missing file marked loaded, not exists");
    Check(f.GetInt("updates", "check_on_startup", 1) == 1, "missing file falls back");
}
} // namespace

int main() {
    TestBasicParsing();
    TestFileIo();
    printf("ini_test: %d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
