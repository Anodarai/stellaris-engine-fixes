// Patterns and locators for save-file acceleration (fast_save_format and fast_save_writer).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "../core/locate.h"
#include "speed_patterns.h"

namespace locate {

// --- Fast save format (fast_save_format) ----------------------------------------------------

struct SaveFormatLocations {
    uint8_t* sprintfFn = nullptr;  // CRT sprintf thunk (hooked, 15 stolen bytes)
    uint8_t* snprintfFn = nullptr; // CRT snprintf thunk (hooked, 17 stolen bytes)
    uint8_t* printfOptions = nullptr;
    uint8_t* vsprintfCore = nullptr;
};

constexpr size_t kSprintfStolenBytes = 15;
constexpr size_t kSnprintfStolenBytes = 17;

// sprintf(char* buf, const char* fmt, ...):
// +32: E8 <__local_stdio_printf_options>, +75: E8 <__stdio_common_vsprintf>
constexpr char kCrtSprintf[] =
    "48 89 54 24 10 4C 89 44 24 18 4C 89 4C 24 20 53 56 57 48 83 EC 30 48 8B DA 48 8D 74 24 60 48 8B F9 "
    "E8 ?? ?? ?? ?? 4C 8B CB 48 89 74 24 28 48 C7 C3 FF FF FF FF 48 C7 44 24 20 00 00 00 00 "
    "4C 8B C3 48 8B D7 48 8B 08 48 83 C9 01 E8 ?? ?? ?? ?? 85 C0 0F 48 C3";

// snprintf(char* buf, size_t n, const char* fmt, ...):
// +54: E8 <__local_stdio_printf_options>, +88: E8 <__stdio_common_vsprintf>
constexpr char kCrtSnprintf[] =
    "4C 89 44 24 18 4C 89 4C 24 20 53 56 57 48 83 EC 30 48 8D 7C 24 68 49 8B D8 48 C7 C6 FF FF FF FF "
    "48 85 D2 74 14 4C 8B CB 48 89 7C 24 20 4C 8B C6 E8 ?? ?? ?? ?? 3B C6 75 2C "
    "E8 ?? ?? ?? ?? 48 89 7C 24 28 4C 8B CB 45 33 C0 48 C7 44 24 20 00 00 00 00 33 D2 48 8B 08 48 83 C9 02 "
    "E8 ?? ?? ?? ?? 85 C0 0F 48 C6";

inline bool LocateSaveFormat(const Image& img, SaveFormatLocations& out, std::string& error) {
    uint8_t* sp = FindOne(img, "CRT sprintf", kCrtSprintf, error);
    if (!sp)
        return false;
    uint8_t* snp = FindOne(img, "CRT snprintf", kCrtSnprintf, error);
    if (!snp)
        return false;
    uint8_t* opt1 = RelTarget(sp + 34, sp + 38);
    uint8_t* core1 = RelTarget(sp + 76, sp + 80);
    uint8_t* opt2 = RelTarget(snp + 58, snp + 62);
    uint8_t* core2 = RelTarget(snp + 92, snp + 96);
    if (opt1 != opt2 || core1 != core2) {
        error = "CRT sprintf/snprintf: printf options or core target mismatch";
        return false;
    }
    out.sprintfFn = sp;
    out.snprintfFn = snp;
    out.printfOptions = opt1;
    out.vsprintfCore = core1;
    return true;
}

// --- Fast save writer (fast_save_writer) ----------------------------------------------------

struct SaveWriterLocations {
    uint8_t* writeData = nullptr;    // CMemoryFile::WriteData(this, data, n) (hooked, 15 stolen)
    uint8_t* writeCStr = nullptr;    // CFile::Write(const char*) (vtable check)
    uint8_t* getSize = nullptr;      // CMemoryFile::GetSize() (vtable check)
    uint8_t* writeToken = nullptr;   // CWriter::WriteTokenText(this, id) (hooked, 15 stolen)
    uint8_t* writeIndent = nullptr;  // CWriter::WriteIndent(this) (hooked, 15 stolen)
    uint8_t* writeCString = nullptr; // CWriter::WriteCString(this, const CString*) (hooked, 15 stolen)
    uint8_t* writeString = nullptr;  // CWriter::WriteString(this, const char*, no_eol, unquoted) (hooked, 15 stolen)
    uint8_t* lexerInstance = nullptr;
    uint8_t* lexerRebuild = nullptr;
    size_t fileBlob = 0;      // CMemoryFile: CBlob*
    size_t filePos = 0;       // CMemoryFile: int32 write position
    size_t blobData = 0;      // CBlob: char* data
    size_t blobSize = 0;      // CBlob: int32 size
    size_t writerDepth = 0;   // CWriter: int32 depth
    size_t writerFile = 0;    // CWriter: CFile*
    size_t writerBinary = 0;  // CWriter: bool binary
    size_t lexerEntries = 0;  // CStaticLexer: CString* entries
    size_t lexerBuilt = 0;    // CStaticLexer: int32 built count
    size_t lexerWanted = 0;   // CStaticLexer: int32 wanted count
    int slotWriteCStr = 0;    // CFile vtable slot for Write(const char*)
    int slotWriteData = 0;    // CFile vtable slot for WriteData
    int slotGetSize = 0;      // CFile vtable slot for GetSize
    int tokenIndent = 0;      // indent token id (0x11)
    int tokenEol = 0x10;      // end-of-line token id
    int tokenFixedPoint = 0x167;
};

constexpr size_t kWriterHookStolenBytes = 15;

// CMemoryFile::WriteData:
// +18 disp32 fileBlob, +44 disp32 slotGetSize*8, +51 disp32 filePos, +84 disp8 blobData
constexpr char kMemFileWriteData[] =
    "48 89 5C 24 10 48 89 6C 24 18 57 48 83 EC 20 48 83 B9 ?? ?? ?? ?? 00 48 8B EA 41 8B F8 48 8B D9 74 ?? "
    "48 8B 01 48 89 74 24 30 FF 90 ?? ?? ?? ?? 48 63 8B ?? ?? ?? ?? 8D 34 39 3B C6 0F 4C F0 2B F1 85 F6 7E 16 "
    "48 8B 83 ?? ?? ?? ?? 48 8B D5 44 8B C6 48 03 48 ??";

// CFile::Write(const char*): strlen then tail-jump [rax + slotWriteData*8] (+29)
constexpr char kFileWriteCStr[] =
    "48 8B 01 49 C7 C0 FF FF FF FF 66 0F 1F 44 00 00 49 FF C0 42 80 3C 02 00 75 F6 48 FF 60 ??";

// CMemoryFile::GetSize(): +3 disp32 fileBlob, +14 disp8 blobSize
constexpr char kMemFileGetSize[] =
    "48 8B 81 80 00 00 00 48 85 C0 74 04 8B 40 14 C3 8B 81 90 00 00 00 C3";

// CWriter::WriteTokenText (4.5.3–4.6.1): +39 call lexerInstance, +47 built, +55 wanted, +62 call rebuild
constexpr char kWriterWriteToken453[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 55 41 56 41 57 48 81 EC 40 01 00 00 "
    "48 63 FA 4C 8B F9 E8 ?? ?? ?? ?? 48 8B D8 8B 40 ?? 3B F8 7C 0D 3B 83 ?? ?? ?? ?? 74 05 E8 ?? ?? ?? ??";

// CWriter::WriteTokenText (4.5.2): +39 call lexerInstance, +48 wanted, +55 built, +59 call rebuild
constexpr char kWriterWriteToken452[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 55 41 56 41 57 48 81 EC 40 01 00 00 "
    "48 63 F2 4C 8B F9 E8 ?? ?? ?? ?? 48 8B D8 44 8B 80 ?? ?? ?? ?? 44 39 40 ?? 74 05 E8 ?? ?? ?? ??";

// CWriter::WriteIndent (4.5.3–4.6.1): +38 binary, +48 depth, +58 call lexer, +67 built, +70 tokenIndent
constexpr char kWriterWriteIndent453[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 55 41 56 41 57 48 81 EC 40 01 00 00 "
    "48 8B F9 80 79 ?? 00 0F 85 ?? ?? ?? ?? 8B 69 ?? 85 ED 0F 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B D8 "
    "8B 40 ?? 83 F8 ?? 7F 0D";

// CWriter::WriteIndent (4.5.2): +38 binary, +48 depth, +58 call lexer, +67 wanted, +73 built
constexpr char kWriterWriteIndent452[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 55 41 56 41 57 48 81 EC 40 01 00 00 "
    "48 8B F9 80 79 ?? 00 0F 85 ?? ?? ?? ?? 8B 69 ?? 85 ED 0F 8E ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B D8 "
    "8B 90 ?? ?? ?? ?? 39 50 ?? 74 05 E8 ?? ?? ?? ??";

// CWriter::WriteCString(this, const CString*)
constexpr char kWriterWriteCString[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 54 41 56 48 81 EC 40 01 00 00 4C 8B F1 0F 57 C0 "
    "0F 11 44 24 28 48 C7 44 24 38 00 01 00 00 4C 8D 25 ?? ?? ?? ?? 4C 89 64 24 28 48 8D 74 24 40 "
    "48 89 74 24 30 8B 6A 20 48 8D 7A 10 48 83 7F 18 10";

// CWriter::WriteString(this, const char*, no_eol, unquoted): +39 binary, +60 file, +73 slotWriteCStr*8
constexpr char kWriterWriteString[] =
    "48 89 5C 24 10 44 88 44 24 18 55 56 57 41 54 41 55 41 56 41 57 48 8B EC 48 83 EC 70 45 0F B6 F0 "
    "48 8B DA 4C 8B E9 80 79 ?? 00 75 05 45 84 C9 74 0A E8 ?? ?? ?? ?? E9 ?? ?? ?? ?? 48 8B 49 ?? "
    "48 8B 01 48 8D 15 ?? ?? ?? ?? FF 50 ??";

inline bool LocateSaveWriter(const Image& img, SaveWriterLocations& out, std::string& error) {
    LexerLocations lexer;
    if (!LocateLexer(img, lexer, error))
        return false;
    out.lexerInstance = lexer.instance;
    out.lexerRebuild = lexer.rebuild;
    out.lexerEntries = lexer.data;
    out.lexerBuilt = lexer.count;
    out.lexerWanted = lexer.wanted;

    uint8_t* wd = FindOne(img, "CMemoryFile::WriteData", kMemFileWriteData, error);
    if (!wd)
        return false;
    uint8_t* wc = FindOne(img, "CFile::WriteCStr", kFileWriteCStr, error);
    if (!wc)
        return false;
    uint8_t* gs = FindOne(img, "CMemoryFile::GetSize", kMemFileGetSize, error);
    if (!gs)
        return false;
    uint8_t* wt = FindOneOf(img, "CWriter::WriteTokenText", kWriterWriteToken453, kWriterWriteToken452, error);
    if (!wt)
        return false;
    uint8_t* wi = FindOneOf(img, "CWriter::WriteIndent", kWriterWriteIndent453, kWriterWriteIndent452, error);
    if (!wi)
        return false;
    uint8_t* wcs = FindOne(img, "CWriter::WriteCString", kWriterWriteCString, error);
    if (!wcs)
        return false;
    uint8_t* ws = FindOne(img, "CWriter::WriteString", kWriterWriteString, error);
    if (!ws)
        return false;

    out.writeData = wd;
    out.writeCStr = wc;
    out.getSize = gs;
    out.writeToken = wt;
    out.writeIndent = wi;
    out.writeCString = wcs;
    out.writeString = ws;

    out.fileBlob = static_cast<size_t>(Disp32(wd + 18));
    out.slotGetSize = Disp32(wd + 44) / 8;
    out.filePos = static_cast<size_t>(Disp32(wd + 51));
    out.blobData = wd[85];
    out.blobSize = gs[14];
    out.slotWriteData = wc[29] / 8;
    out.writerBinary = wi[38];
    out.writerDepth = wi[48];
    out.writerFile = ws[62];
    out.slotWriteCStr = ws[75] / 8;
    out.tokenIndent = 0x11;
    out.tokenEol = 0x10;
    out.tokenFixedPoint = 0x167;

    // Cross-checks: lexer calls, binary field agreement, and blob field agreement.
    if (RelTarget(wt + 40, wt + 44) != out.lexerInstance || RelTarget(wi + 58, wi + 62) != out.lexerInstance) {
        error = "save writer: CStaticLexer instance call mismatch";
        return false;
    }
    if (ws[40] != out.writerBinary || static_cast<size_t>(Disp32(wd + 72)) != out.fileBlob ||
        static_cast<size_t>(Disp32(gs + 3)) != out.fileBlob) {
        error = "save writer: struct offsets do not agree";
        return false;
    }
    return true;
}

} // namespace locate
