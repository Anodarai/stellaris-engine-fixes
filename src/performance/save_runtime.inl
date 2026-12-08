// [speed] save-file acceleration: fast_save_format (plain integer/fixed-point formatting in place
// of CRT printf) and fast_save_writer (direct CBlob appends, token table writes, single-run indents,
// unescaped quoted strings). Both produce byte-identical saves. Included by dllmain.cpp.

// ---- Fast save format (fast_save_format) ----

using StdioCommonVsprintfFn = int(__fastcall*)(uint64_t options, char* buf, size_t count, const char* fmt, void* locale,
                                               va_list va);
using StdioPrintfOptionsFn = uint64_t*(__fastcall*)();

constexpr uint64_t kSaveSprintfOption = 1;
constexpr uint64_t kSaveSnprintfOption = 2;

StdioCommonVsprintfFn g_saveVsprintfCore = nullptr;
StdioPrintfOptionsFn g_savePrintfOptions = nullptr;
std::atomic<bool> g_saveFmtOk[saveformat::kCount]{};
bool g_saveFmtInstalled = false;
devstats::Counter g_saveFmtFast{0}, g_saveFmtSlow{0};

int SaveFormatRuntimeCall(uint64_t option, char* buf, size_t n, const char* fmt, ...);

// The self-test calls the game's CRT printf, which needs the CRT started: DllMain runs before that
// (the call faulted there on 4.6.1). So it runs on the first sprintf/snprintf call instead; until it
// has finished every format takes the runtime path. 0 untested, 1 testing, 2 done.
std::atomic<int> g_saveFmtTestState{0};

void SaveFormatTestOnce() {
    if (g_saveFmtTestState.load(std::memory_order_acquire) == 2)
        return;
    int expected = 0;
    if (!g_saveFmtTestState.compare_exchange_strong(expected, 1, std::memory_order_acq_rel))
        return; // another thread is testing; this call takes the runtime path
    bool ok[saveformat::kCount]{};
    const int passed =
        saveformat::SelfTest(&SaveFormatRuntimeCall, kSaveSprintfOption, kSaveSnprintfOption, ok);
    for (int i = 0; i < saveformat::kCount; ++i)
        g_saveFmtOk[i].store(ok[i], std::memory_order_relaxed);
    g_saveFmtTestState.store(2, std::memory_order_release);
    if (passed == 0)
        Log(LogLevel::Error, "save_format", "0 of %d fast formats matched runtime; all use the runtime",
            saveformat::kCount);
    else
        Log(LogLevel::Info, "save_format", "%d of %d formats verified", passed, saveformat::kCount);
}

int __cdecl SaveSprintfHook(char* buf, const char* fmt, ...) {
    SaveFormatTestOnce();
    va_list va;
    va_start(va, fmt);
    int r;
    const int which = saveformat::Which(fmt);
    if (which >= 0 && g_saveFmtOk[which] && saveformat::StringFits(which, va)) {
        r = saveformat::Fast(which, buf, va);
        buf[r] = '\0';
        g_saveFmtFast.fetch_add(1, std::memory_order_relaxed);
    } else {
        r = g_saveVsprintfCore(*g_savePrintfOptions() | kSaveSprintfOption, buf, static_cast<size_t>(-1), fmt, nullptr,
                               va);
        if (r < 0)
            r = -1;
        g_saveFmtSlow.fetch_add(1, std::memory_order_relaxed);
    }
    va_end(va);
    return r;
}

int __cdecl SaveSnprintfHook(char* buf, size_t n, const char* fmt, ...) {
    SaveFormatTestOnce();
    va_list va;
    va_start(va, fmt);
    int r;
    const int which = saveformat::Which(fmt);
    if (which >= 0 && g_saveFmtOk[which] && saveformat::StringFits(which, va)) {
        char tmp[saveformat::kLocal];
        r = saveformat::Fast(which, tmp, va);
        if (n) {
            const size_t keep = static_cast<size_t>(r) < n ? static_cast<size_t>(r) : n - 1;
            memcpy(buf, tmp, keep);
            buf[keep] = '\0';
        }
        g_saveFmtFast.fetch_add(1, std::memory_order_relaxed);
    } else {
        r = g_saveVsprintfCore(*g_savePrintfOptions() | kSaveSnprintfOption, buf, n, fmt, nullptr, va);
        if (r < 0)
            r = -1;
        g_saveFmtSlow.fetch_add(1, std::memory_order_relaxed);
    }
    va_end(va);
    return r;
}

int SaveFormatRuntimeCall(uint64_t option, char* buf, size_t n, const char* fmt, ...) {
    va_list va;
    va_start(va, fmt);
    const int r = g_saveVsprintfCore(*g_savePrintfOptions() | option, buf, n, fmt, nullptr, va);
    va_end(va);
    return r;
}

void InstallSaveFormat(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "fast_save_format", true)) {
        Log(LogLevel::Info, "save_format", "off (fast_save_format=0)");
        return;
    }
    locate::SaveFormatLocations loc;
    std::string error;
    if (!locate::LocateSaveFormat(img, loc, error)) {
        Log(LogLevel::Error, "save_format", "%s; off", error.c_str());
        return;
    }
    g_saveVsprintfCore = reinterpret_cast<StdioCommonVsprintfFn>(loc.vsprintfCore);
    g_savePrintfOptions = reinterpret_cast<StdioPrintfOptionsFn>(loc.printfOptions);
    // No self-test here: see SaveFormatTestOnce.
    if (!InstallJumpHook(loc.sprintfFn, locate::kSprintfStolenBytes, reinterpret_cast<void*>(&SaveSprintfHook)) ||
        !InstallJumpHook(loc.snprintfFn, locate::kSnprintfStolenBytes, reinterpret_cast<void*>(&SaveSnprintfHook))) {
        Log(LogLevel::Error, "save_format", "failed to hook sprintf/snprintf; off");
        return;
    }
    g_saveFmtInstalled = true;
    Log(LogLevel::Info, "save_format", "hooks installed; %d formats self-tested on the first call", saveformat::kCount);
}

#ifdef SEF_DEV_STATS
void LogSaveFormatStats() {
    if (!g_saveFmtInstalled)
        return;
    Log(LogLevel::Stats, "save_format", "fast=%llu runtime=%llu", g_saveFmtFast.load(), g_saveFmtSlow.load());
}
#endif

// ---- Fast save writer (fast_save_writer) ----

using MemFileWriteDataFn = void(__fastcall*)(void* self, const void* data, int n);
using WriterWriteTokenFn = void(__fastcall*)(void* w, int id);
using WriterWriteIndentFn = void(__fastcall*)(void* w);
using WriterWriteCStringFn = void(__fastcall*)(void* w, const game::String* s);
using WriterWriteStringFn = void(__fastcall*)(void* w, const char* s, bool noEol, bool unquoted);

locate::SaveWriterLocations g_saveWriter;
MemFileWriteDataFn g_origWriteData = nullptr;
WriterWriteTokenFn g_origWriteToken = nullptr;
WriterWriteIndentFn g_origWriteIndent = nullptr;
WriterWriteCStringFn g_origWriteCString = nullptr;
WriterWriteStringFn g_origWriteString = nullptr;
bool g_saveWriterInstalled = false;

struct SaveWriterCounters {
    uint64_t appends = 0, tokens = 0, indents = 0, labels = 0, strings = 0;
};
constexpr int kSaveWriterMaxThreads = 256;
SaveWriterCounters g_swPool[kSaveWriterMaxThreads];
SaveWriterCounters g_swOverflow;
std::atomic<int> g_swThreads{0};
thread_local SaveWriterCounters* t_swCounters = nullptr;

inline SaveWriterCounters& SwCounts() {
    SaveWriterCounters* c = t_swCounters;
    if (!c) {
        const int i = g_swThreads.fetch_add(1, std::memory_order_relaxed);
        c = i < kSaveWriterMaxThreads ? &g_swPool[i] : &g_swOverflow;
        t_swCounters = c;
    }
    return *c;
}

struct GameBlob {
    void* vt;
    char* data;
    int32_t capacity;
    int32_t size;
};

inline void** SwVTable(const void* obj) {
    return *reinterpret_cast<void** const*>(obj);
}
inline bool SwBinary(const void* w) {
    return *(static_cast<const uint8_t*>(w) + g_saveWriter.writerBinary) != 0;
}
inline void* SwFile(const void* w) {
    return *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(w) + g_saveWriter.writerFile);
}
inline int SwDepth(const void* w) {
    return *reinterpret_cast<const int32_t*>(static_cast<const uint8_t*>(w) + g_saveWriter.writerDepth);
}
inline bool SwPlainFile(const void* file) {
    return file && SwVTable(file)[g_saveWriter.slotWriteCStr] == g_saveWriter.writeCStr;
}
inline void SwFileWrite(void* file, const void* data, int n) {
    reinterpret_cast<MemFileWriteDataFn>(SwVTable(file)[g_saveWriter.slotWriteData])(file, data, n);
}

inline const game::String* SwToken(int id) {
    uint8_t* lexer = reinterpret_cast<game::LexerInstanceFn>(g_saveWriter.lexerInstance)();
    if (At<int32_t>(lexer, g_saveWriter.lexerBuilt) != At<int32_t>(lexer, g_saveWriter.lexerWanted))
        reinterpret_cast<game::RebuildLookupFn>(g_saveWriter.lexerRebuild)();
    return At<const game::String*>(lexer, g_saveWriter.lexerEntries) + id;
}

inline void SwSmallCopy(char* dst, const char* src, int n) {
    if (n > 16) {
        memcpy(dst, src, static_cast<size_t>(n));
    } else if (n >= 8) {
        uint64_t a, b;
        memcpy(&a, src, 8);
        memcpy(&b, src + n - 8, 8);
        memcpy(dst, &a, 8);
        memcpy(dst + n - 8, &b, 8);
    } else if (n >= 4) {
        uint32_t a, b;
        memcpy(&a, src, 4);
        memcpy(&b, src + n - 4, 4);
        memcpy(dst, &a, 4);
        memcpy(dst + n - 4, &b, 4);
    } else {
        dst[0] = src[0];
        dst[n - 1] = src[n - 1];
        if (n == 3)
            dst[1] = src[1];
    }
}

void __fastcall SaveWriteDataHook(void* self, const void* data, int n) {
    if (SwVTable(self)[g_saveWriter.slotGetSize] == g_saveWriter.getSize) {
        auto* blob = *reinterpret_cast<GameBlob**>(static_cast<uint8_t*>(self) + g_saveWriter.fileBlob);
        if (blob) {
            auto* posPtr = reinterpret_cast<int32_t*>(static_cast<uint8_t*>(self) + g_saveWriter.filePos);
            const int32_t pos = *posPtr;
            if (n > 0 && pos == blob->size && n <= blob->capacity - blob->size) {
                SwSmallCopy(blob->data + pos, static_cast<const char*>(data), n);
                blob->size = pos + n;
                *posPtr = pos + n;
#ifdef SEF_DEV_STATS
                SwCounts().appends++;
#endif
                return;
            }
        }
    }
    g_origWriteData(self, data, n);
}

void __fastcall SaveWriteTokenHook(void* w, int id) {
    if (!SwBinary(w) && id != g_saveWriter.tokenFixedPoint) {
        void* file = SwFile(w);
        if (SwPlainFile(file)) {
            const game::String* t = SwToken(id);
            SwFileWrite(file, t->data(), static_cast<int>(t->size));
#ifdef SEF_DEV_STATS
            SwCounts().tokens++;
#endif
            return;
        }
    }
    g_origWriteToken(w, id);
}

constexpr int kSwIndentRun = 4096;
char g_swIndentBuf[kSwIndentRun];
std::atomic<char> g_swIndentChar{0};
std::mutex g_swIndentMutex;

void __fastcall SaveWriteIndentHook(void* w) {
    if (!SwBinary(w)) {
        void* file = SwFile(w);
        if (SwPlainFile(file)) {
            const int depth = SwDepth(w);
            if (depth <= 0)
                return;
            const game::String* t = SwToken(g_saveWriter.tokenIndent);
            const char* s = t->data();
            const int len = static_cast<int>(t->size);
            if (len == 1 && depth <= kSwIndentRun && s[0] != 0) {
                char have = g_swIndentChar.load(std::memory_order_acquire);
                if (have == 0) {
                    std::lock_guard<std::mutex> lock(g_swIndentMutex);
                    if (g_swIndentChar.load(std::memory_order_relaxed) == 0) {
                        memset(g_swIndentBuf, s[0], sizeof(g_swIndentBuf));
                        g_swIndentChar.store(s[0], std::memory_order_release);
                    }
                    have = g_swIndentChar.load(std::memory_order_acquire);
                }
                if (have == s[0]) {
                    SwFileWrite(file, g_swIndentBuf, depth);
#ifdef SEF_DEV_STATS
                    SwCounts().indents++;
#endif
                    return;
                }
            }
            for (int i = 0; i < depth; ++i)
                SwFileWrite(file, s, len);
#ifdef SEF_DEV_STATS
            SwCounts().indents++;
#endif
            return;
        }
    }
    g_origWriteIndent(w);
}

void __fastcall SaveWriteCStringHook(void* w, const game::String* s) {
    if (!SwBinary(w) && s) {
        void* file = SwFile(w);
        if (SwPlainFile(file)) {
            const char* p = s->data();
            SwFileWrite(file, p, static_cast<int>(strnlen(p, s->size)));
#ifdef SEF_DEV_STATS
            SwCounts().labels++;
#endif
            return;
        }
    }
    g_origWriteCString(w, s);
}

void __fastcall SaveWriteStringHook(void* w, const char* s, bool noEol, bool unquoted) {
    if (!SwBinary(w) && s) {
        void* file = SwFile(w);
        if (SwPlainFile(file)) {
            if (unquoted) {
                SwFileWrite(file, s, static_cast<int>(strlen(s)));
            } else {
                const char* p = s;
                while (*p && *p != '"' && *p != '\\')
                    ++p;
                if (*p) {
                    g_origWriteString(w, s, noEol, unquoted);
                    return;
                }
                const size_t n = static_cast<size_t>(p - s);
                constexpr size_t kQuoted = 1024;
                if (n + 2 <= kQuoted) {
                    char buf[kQuoted];
                    buf[0] = '"';
                    memcpy(buf + 1, s, n);
                    buf[n + 1] = '"';
                    SwFileWrite(file, buf, static_cast<int>(n + 2));
                } else {
                    SwFileWrite(file, "\"", 1);
                    SwFileWrite(file, s, static_cast<int>(n));
                    SwFileWrite(file, "\"", 1);
                }
            }
            if (!noEol)
                SaveWriteTokenHook(w, g_saveWriter.tokenEol);
#ifdef SEF_DEV_STATS
            SwCounts().strings++;
#endif
            return;
        }
    }
    g_origWriteString(w, s, noEol, unquoted);
}

void InstallSaveWriter(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "fast_save_writer", true)) {
        Log(LogLevel::Info, "save_writer", "off (fast_save_writer=0)");
        return;
    }
    std::string error;
    if (!locate::LocateSaveWriter(img, g_saveWriter, error)) {
        Log(LogLevel::Error, "save_writer", "%s; off", error.c_str());
        return;
    }
    if (g_saveWriter.blobData != offsetof(GameBlob, data) || g_saveWriter.blobSize != offsetof(GameBlob, size)) {
        Log(LogLevel::Error, "save_writer", "unexpected CBlob layout (data +0x%zx, size +0x%zx); off",
            g_saveWriter.blobData, g_saveWriter.blobSize);
        return;
    }
    auto t0 = InstallJumpHook(g_saveWriter.writeData, locate::kWriterHookStolenBytes,
                              reinterpret_cast<void*>(&SaveWriteDataHook));
    auto t1 = InstallJumpHook(g_saveWriter.writeToken, locate::kWriterHookStolenBytes,
                              reinterpret_cast<void*>(&SaveWriteTokenHook));
    auto t2 = InstallJumpHook(g_saveWriter.writeIndent, locate::kWriterHookStolenBytes,
                              reinterpret_cast<void*>(&SaveWriteIndentHook));
    auto t3 = InstallJumpHook(g_saveWriter.writeCString, locate::kWriterHookStolenBytes,
                              reinterpret_cast<void*>(&SaveWriteCStringHook));
    auto t4 = InstallJumpHook(g_saveWriter.writeString, locate::kWriterHookStolenBytes,
                              reinterpret_cast<void*>(&SaveWriteStringHook));
    if (!t0 || !t1 || !t2 || !t3 || !t4) {
        Log(LogLevel::Error, "save_writer", "failed to install one or more writer hooks; partial/off");
        return;
    }
    g_origWriteData = reinterpret_cast<MemFileWriteDataFn>(t0);
    g_origWriteToken = reinterpret_cast<WriterWriteTokenFn>(t1);
    g_origWriteIndent = reinterpret_cast<WriterWriteIndentFn>(t2);
    g_origWriteCString = reinterpret_cast<WriterWriteCStringFn>(t3);
    g_origWriteString = reinterpret_cast<WriterWriteStringFn>(t4);
    g_saveWriterInstalled = true;
    Log(LogLevel::Info, "save_writer", "hooks installed (WriteData +%llX, WriteToken +%llX, WriteString +%llX)",
        Rva(g_saveWriter.writeData), Rva(g_saveWriter.writeToken), Rva(g_saveWriter.writeString));
}

#ifdef SEF_DEV_STATS
void LogSaveWriterStats() {
    if (!g_saveWriterInstalled)
        return;
    SaveWriterCounters sum = g_swOverflow;
    const int n = g_swThreads.load(std::memory_order_relaxed);
    for (int i = 0; i < n && i < kSaveWriterMaxThreads; ++i) {
        sum.appends += g_swPool[i].appends;
        sum.tokens += g_swPool[i].tokens;
        sum.indents += g_swPool[i].indents;
        sum.labels += g_swPool[i].labels;
        sum.strings += g_swPool[i].strings;
    }
    Log(LogLevel::Stats, "save_writer", "appends=%llu tokens=%llu indents=%llu labels=%llu strings=%llu", sum.appends,
        sum.tokens, sum.indents, sum.labels, sum.strings);
}
#endif
