// [speed] savings while the game loads (re/load_time.md): token strings (fast_token_rebuild),
// modifier documentation (skip_modifier_docs), deferred references (fast_deferred_unregister) and
// file lookups (fast_file_lookups, pathcache.h). Included by dllmain.cpp inside its anonymous
// namespace, after simulation_runtime.inl.

// ---- Token strings ----
//
// CStaticLexer keeps a table of every token's text. GetString, and code that inlines it, calls
// RebuildLookup whenever the table's size differs from the token count, and RebuildLookup empties
// and refills the whole table. Script parsing adds dynamic tokens and asks for strings in turn, so
// each new token costs a pass over all of them (re/load_time.md).
//
// Tokens are only added at the end, and a token's text doesn't change, so once the table exists the
// hook grows it and fills in the new tokens. A table that should shrink goes to the game's function.
//
// [speed] fast_token_rebuild=0 turns this off; fast_token_rebuild_verify=1 also runs the game's
// function on every 16th call and logs any string that differs.

locate::LexerLocations g_lexer;
game::RebuildLookupFn g_origRebuild = nullptr;
bool g_lexerVerify = false;
devstats::Counter g_lexerFull{0}, g_lexerNew{0}, g_lexerCompared{0};
std::atomic<uint64_t> g_lexerIncremental{0}, g_lexerMismatches{0}; // pick the verified calls; limit the verify log

void __fastcall RebuildLookupHook() {
    auto instance = reinterpret_cast<game::LexerInstanceFn>(g_lexer.instance);
    uint8_t* lexer = instance();
    int have = At<int32_t>(lexer, g_lexer.count);
    int wanted = At<int32_t>(lexer, g_lexer.wanted);
    if (have <= 0 || wanted < have) {
        g_lexerFull.fetch_add(1, std::memory_order_relaxed);
        g_origRebuild();
        return;
    }
    reinterpret_cast<game::SetSizeFn>(g_lexer.setSize)(lexer + g_lexer.array, wanted);
    auto assign = reinterpret_cast<game::AssignFn>(g_lexer.assign);
    auto strings = At<game::String*>(lexer, g_lexer.data);
    auto tokens = At<uint8_t**>(lexer, g_lexer.dynData);
    for (int i = At<int32_t>(lexer, g_lexer.dynCount) - 1; i >= 0; --i) {
        int id = At<int32_t>(tokens[i], 0);
        if (id < have)
            break;
        const char* name = At<const char*>(tokens[i], g_lexer.tokenName);
        assign(&strings[id], name, strlen(name));
        g_lexerNew.fetch_add(1, std::memory_order_relaxed);
    }
    uint64_t call = g_lexerIncremental.fetch_add(1, std::memory_order_relaxed);
    if (!g_lexerVerify || call % 16 != 0)
        return;
    std::vector<std::string> mine;
    mine.reserve(static_cast<size_t>(wanted));
    for (int i = 0; i < wanted; ++i)
        mine.emplace_back(strings[i].data(), strings[i].size);
    g_origRebuild();
    strings = At<game::String*>(lexer, g_lexer.data);
    g_lexerCompared.fetch_add(1, std::memory_order_relaxed);
    for (int i = 0; i < wanted; ++i) {
        if (mine[i].size() == strings[i].size && memcmp(mine[i].data(), strings[i].data(), mine[i].size()) == 0)
            continue;
        if (g_lexerMismatches.fetch_add(1) < 20) {
            Log(LogLevel::Error, "token_strings", "MISMATCH: token %d: hook \"%s\", game \"%.*s\"", i, mine[i].c_str(),
                static_cast<int>(strings[i].size), strings[i].data());
        }
    }
}

void InstallLexer(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "fast_token_rebuild", true)) {
        Log(LogLevel::Info, "token_strings", "off (fast_token_rebuild=0)");
        return;
    }
    g_lexerVerify = IniOn(self, "speed", "fast_token_rebuild_verify", false);
    std::string error;
    if (!locate::LocateLexer(img, g_lexer, error)) {
        Log(LogLevel::Error, "token_strings", "%s; off", error.c_str());
        return;
    }
    Log(LogLevel::Debug, "token_strings",
        "RebuildLookup +%llX; table +0x%zx (data +0x%zx, size +0x%zx), wanted +0x%zx, dynamic +0x%zx/+0x%zx",
        Rva(g_lexer.rebuild), g_lexer.array, g_lexer.data, g_lexer.count, g_lexer.wanted, g_lexer.dynData,
        g_lexer.dynCount);
    auto tramp = InstallJumpHook(g_lexer.rebuild, locate::kRebuildLookupStolenBytes,
                                 reinterpret_cast<void*>(&RebuildLookupHook));
    if (!tramp) {
        Log(LogLevel::Error, "token_strings", "failed to hook RebuildLookup; off");
        return;
    }
    g_origRebuild = reinterpret_cast<game::RebuildLookupFn>(tramp);
    Log(LogLevel::Info, "token_strings", "hook installed%s",
        g_lexerVerify ? "; verifying every 16th call against the game's" : "");
}

#ifdef SEF_DEV_STATS
void LogLexerStats() {
    if (!g_origRebuild)
        return;
    Log(LogLevel::Stats, "token_strings",
        "full_rebuilds=%llu incremental_rebuilds=%llu tokens_added=%llu "
        "verify=%d compared=%llu mismatches=%llu",
        g_lexerFull.load(), g_lexerIncremental.load(), g_lexerNew.load(), g_lexerVerify, g_lexerCompared.load(),
        g_lexerMismatches.load());
}
#endif

// ---- Logger linear newlines (fast_log_newlines) ----
//
// CLogger::FormatLine turns every '\n' in a log message into "\r\n" with one std::string::replace
// each, which is quadratic in length (e.g. CModifier::LogDefinitions' 4 MB modifiers.log).
// Replacing the loop with a single backward pass keeps the exact same log bytes in linear time.

using LogStringReplaceFn = void*(__fastcall*)(game::String * s, size_t pos, size_t count, const char* ptr, size_t len);
LogStringReplaceFn g_logStringReplace = nullptr;
bool g_logNewlinesOn = false;
devstats::Counter g_logNewlineMsgs{0}, g_logNewlineCount{0};

void __fastcall LinearNewlines(game::String* s) {
    if (!s || !g_logStringReplace)
        return;
    const size_t n = s->size;
    size_t k = 0;
    const char* p = s->data();
    const char* end = p + n;
    while ((p = static_cast<const char*>(memchr(p, '\n', static_cast<size_t>(end - p)))) != nullptr) {
        ++k;
        ++p;
    }
    if (k != 0) {
        std::vector<char> filler(k, '\r');
        g_logStringReplace(s, n, 0, filler.data(), k);
        if (s->size == n + k) {
            char* d = s->cap > 0xF ? s->ptr : s->buf;
            size_t i = n;
            size_t j = n + k;
            while (i != j) {
                const char c = d[--i];
                d[--j] = c;
                if (c == '\n')
                    d[--j] = '\r';
            }
        }
    }
    g_logNewlineMsgs.fetch_add(1, std::memory_order_relaxed);
    g_logNewlineCount.fetch_add(k, std::memory_order_relaxed);
}

void InstallLogNewlines(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "fast_log_newlines", true)) {
        Log(LogLevel::Info, "log_newlines", "off (fast_log_newlines=0)");
        return;
    }
    locate::LogNewlinesLocations loc;
    std::string error;
    if (!locate::LocateLogNewlines(img, loc, error)) {
        Log(LogLevel::Error, "log_newlines", "%s; off", error.c_str());
        return;
    }
    uint8_t* stub = AllocNear(loc.loop, 64);
    if (!stub) {
        Log(LogLevel::Error, "log_newlines", "failed to allocate near stub; off");
        return;
    }
    g_logStringReplace = reinterpret_cast<LogStringReplaceFn>(loc.stringReplace);
    uint8_t* w = stub;
    // lea rcx, [rsp + disp]
    w[0] = 0x48;
    w[1] = 0x8D;
    w[2] = 0x4C;
    w[3] = 0x24;
    w[4] = loc.stringDisp;
    w += 5;
    // mov rax, &LinearNewlines; call rax
    w[0] = 0x48;
    w[1] = 0xB8;
    uintptr_t fnAddr = reinterpret_cast<uintptr_t>(&LinearNewlines);
    memcpy(w + 2, &fnAddr, 8);
    w[10] = 0xFF;
    w[11] = 0xD0;
    w += 12;
    // jmp qword ptr [rip+0]; dq exit
    w[0] = 0xFF;
    w[1] = 0x25;
    memset(w + 2, 0, 4);
    uintptr_t exitAddr = reinterpret_cast<uintptr_t>(loc.exit);
    memcpy(w + 6, &exitAddr, 8);

    // Patch the first 5 bytes of the loop (mov rbx, rdi; mov r13d, 1) with a rel32 jmp to stub.
    uint8_t patch[5];
    patch[0] = 0xE9;
    int32_t rel = static_cast<int32_t>(stub - (loc.loop + 5));
    memcpy(patch + 1, &rel, 4);
    if (!WriteCode(loc.loop, patch, sizeof(patch))) {
        Log(LogLevel::Error, "log_newlines", "failed to patch newline loop; off");
        return;
    }
    g_logNewlinesOn = true;
    Log(LogLevel::Info, "log_newlines", "hook installed at +%llX (CString::Replace +%llX)", Rva(loc.loop),
        Rva(loc.stringReplace));
}

#ifdef SEF_DEV_STATS
void LogLogNewlinesStats() {
    if (!g_logNewlinesOn)
        return;
    Log(LogLevel::Stats, "log_newlines", "messages=%llu newlines=%llu", g_logNewlineMsgs.load(),
        g_logNewlineCount.load());
}
#endif

// ---- Modifier documentation ----
//
// CModifier::LogDefinitions builds the text of logs/script_documentation/modifiers.log, one very
// long message, and logs it: seconds of the load, and nothing in the game reads it. The file is
// a reference for modders.
//
// [speed] skip_modifier_docs=0 writes it as usual.

void __fastcall LogDefinitionsHook() {
}

void InstallModifierDocs(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "skip_modifier_docs", true)) {
        Log(LogLevel::Info, "modifier_docs", "written as usual (skip_modifier_docs=0)");
        return;
    }
    locate::ModifierDocsLocations docs;
    std::string error;
    if (!locate::LocateModifierDocs(img, docs, error)) {
        Log(LogLevel::Error, "modifier_docs", "%s; written as usual", error.c_str());
        return;
    }
    if (!InstallJumpHook(docs.logDefinitions, locate::kLogDefinitionsStolenBytes,
                         reinterpret_cast<void*>(&LogDefinitionsHook))) {
        Log(LogLevel::Error, "modifier_docs", "failed to hook LogDefinitions; written as usual");
        return;
    }
    Log(LogLevel::Info, "modifier_docs", "LogDefinitions +%llX skipped; modifiers.log stays empty",
        Rva(docs.logDefinitions));
}

// ---- Deferred references ----
//
// While the databases load, every object that destroys a CGlobalDeferredDatabaseObject scans the
// whole list of deferred references for entries it owns (Unregister), and nearly all own none
// (re/load_time.md). Only Register_Internal adds to the list, so an owner it never saw has no
// entries, and Unregister would do nothing for it.
//
// The set of owners only has to contain every owner in the list; an owner in it needlessly costs
// the game's scan. Register_Internal adds after the game's function, and the set is emptied only
// when, under the lock, the list is empty: an entry added meanwhile can't be lost.

locate::DeferredRefLocations g_deferred;
game::DeferredRegisterFn g_origDeferredRegister = nullptr;
game::DeferredUnregisterFn g_origDeferredUnregister = nullptr;
SRWLOCK g_deferredLock = SRWLOCK_INIT;
std::unordered_set<const void*>* g_deferredOwners = nullptr; // never freed: objects die in the exe's exit
bool g_deferredVerify = false;
devstats::Counter g_deferredRegistered{0};
devstats::Counter g_deferredCalls{0};
devstats::Counter g_deferredSkipped{0};
std::atomic<uint64_t> g_deferredMismatches{0};

void __fastcall DeferredRegisterHook(uint8_t* resolver, const void* owner, void* a, void* b, void* c) {
    g_origDeferredRegister(resolver, owner, a, b, c);
    g_deferredRegistered.fetch_add(1, std::memory_order_relaxed);
    AcquireSRWLockExclusive(&g_deferredLock);
    g_deferredOwners->insert(owner);
    ReleaseSRWLockExclusive(&g_deferredLock);
}

int DeferredCount(const uint8_t* resolver) {
    return *reinterpret_cast<const int32_t*>(resolver + g_deferred.count);
}

void __fastcall DeferredUnregisterHook(uint8_t* resolver, const void* owner) {
    g_deferredCalls.fetch_add(1, std::memory_order_relaxed);
    if (DeferredCount(resolver) <= 0) {
        g_deferredSkipped.fetch_add(1, std::memory_order_relaxed);
        AcquireSRWLockShared(&g_deferredLock);
        bool stale = !g_deferredOwners->empty();
        ReleaseSRWLockShared(&g_deferredLock);
        if (stale) {
            AcquireSRWLockExclusive(&g_deferredLock);
            if (DeferredCount(resolver) <= 0)
                g_deferredOwners->clear();
            ReleaseSRWLockExclusive(&g_deferredLock);
        }
        return;
    }
    AcquireSRWLockShared(&g_deferredLock);
    bool known = g_deferredOwners->count(owner) != 0;
    ReleaseSRWLockShared(&g_deferredLock);
    if (known) {
        g_origDeferredUnregister(resolver, owner);
        return;
    }
    if (g_deferredVerify) {
        const uint8_t* data = *reinterpret_cast<uint8_t* const*>(resolver + g_deferred.data);
        for (int i = DeferredCount(resolver) - 1; i >= 0; --i) {
            if (*reinterpret_cast<const void* const*>(data + i * g_deferred.entrySize + g_deferred.owner) == owner) {
                if (g_deferredMismatches.fetch_add(1, std::memory_order_relaxed) == 0) {
                    Log(LogLevel::Error, "deferred_refs", "MISMATCH, owner %p has an entry the set doesn't know",
                        owner);
                }
                g_origDeferredUnregister(resolver, owner);
                return;
            }
        }
    }
    g_deferredSkipped.fetch_add(1, std::memory_order_relaxed);
}

void InstallDeferredRefs(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "fast_deferred_unregister", true)) {
        Log(LogLevel::Info, "deferred_refs", "off (fast_deferred_unregister=0)");
        return;
    }
    g_deferredVerify = IniOn(self, "speed", "fast_deferred_unregister_verify", false);
    std::string error;
    if (!locate::LocateDeferredRefs(img, g_deferred, error)) {
        Log(LogLevel::Error, "deferred_refs", "%s; off", error.c_str());
        return;
    }
    Log(LogLevel::Debug, "deferred_refs",
        "Register_Internal +%llX, Unregister +%llX; list +0x%zx/+0x%zx, entries 0x%zx bytes, owner +0x%zx",
        Rva(g_deferred.registerRef), Rva(g_deferred.unregister), g_deferred.data, g_deferred.count,
        g_deferred.entrySize, g_deferred.owner);
    g_deferredOwners = new std::unordered_set<const void*>();
    // Nothing has registered yet at this point, so the set starts complete. Register first: with
    // only Unregister hooked, an owner it hasn't seen would wrongly be skipped.
    auto reg = InstallJumpHook(g_deferred.registerRef, locate::kDeferredRegisterStolenBytes,
                               reinterpret_cast<void*>(&DeferredRegisterHook));
    if (!reg) {
        Log(LogLevel::Error, "deferred_refs", "failed to hook Register_Internal; off");
        return;
    }
    g_origDeferredRegister = reinterpret_cast<game::DeferredRegisterFn>(reg);
    auto unreg = InstallJumpHook(g_deferred.unregister, locate::kDeferredUnregisterStolenBytes,
                                 reinterpret_cast<void*>(&DeferredUnregisterHook));
    if (!unreg) {
        Log(LogLevel::Error, "deferred_refs", "failed to hook Unregister; off");
        return;
    }
    g_origDeferredUnregister = reinterpret_cast<game::DeferredUnregisterFn>(unreg);
    Log(LogLevel::Info, "deferred_refs", "hooks installed%s",
        g_deferredVerify ? ", verifying every skip against the list" : "");
}

#ifdef SEF_DEV_STATS
void LogDeferredStats() {
    if (!g_origDeferredUnregister)
        return;
    uint64_t calls = g_deferredCalls.load(), skipped = g_deferredSkipped.load();
    Log(LogLevel::Stats, "deferred_refs",
        "registered=%llu unregisters=%llu skipped=%llu skipped_pct=%.1f "
        "verify=%d mismatches=%llu",
        g_deferredRegistered.load(), calls, skipped, calls ? 100.0 * skipped / calls : 0.0, g_deferredVerify,
        g_deferredMismatches.load());
}
#endif

// ---- Modifier definitions ----
//
// TryAddDynamicModifier and GetTypeFromToken search the modifier definition table front to back for
// a token, and each new dynamic modifier is a miss that reads all of it (modifierlookup.h): 0.6 s of
// a vanilla 4.6.1 start, 2.2 s with large mods. The loop in TryAddDynamicModifier jumps to a stub
// that asks the index; GetTypeFromToken is replaced. Both answer the first match, as the game does.
//
// [speed] fast_modifier_lookup=0 turns this off; fast_modifier_lookup_verify=1 also searches the
// table as the game does, uses that answer, and logs any difference.

modlookup::Locations g_modLookup;
modlookup::TokenIndex* g_modIndex = nullptr; // never freed: the game may look up until it exits
SRWLOCK g_modLock = SRWLOCK_INIT;
bool g_modVerify = false;
bool g_modInstalled = false;
devstats::Counter g_modCalls{0}, g_modHits{0};
std::atomic<uint64_t> g_modMismatches{0};

int64_t ModifierFind(int32_t token, int64_t count) {
    const uint8_t* data = *reinterpret_cast<uint8_t* const*>(g_modLookup.data);
    auto tokenAt = [data](int64_t i) {
        return *reinterpret_cast<const int32_t*>(data + i * g_modLookup.stride + g_modLookup.token);
    };
    AcquireSRWLockExclusive(&g_modLock);
    int64_t i = g_modIndex->Find(token, count, tokenAt);
    ReleaseSRWLockExclusive(&g_modLock);
    g_modCalls.fetch_add(1, std::memory_order_relaxed);
    if (i >= 0)
        g_modHits.fetch_add(1, std::memory_order_relaxed);
    if (g_modVerify) {
        int64_t game = modlookup::TokenIndex::Linear(token, count, tokenAt);
        if (game != i) {
            if (g_modMismatches.fetch_add(1, std::memory_order_relaxed) < 20)
                Log(LogLevel::Error, "modifier_lookup", "MISMATCH: token %d of %lld definitions: index %lld, game %lld",
                    token, static_cast<long long>(count), static_cast<long long>(i), static_cast<long long>(game));
            return game;
        }
    }
    return i;
}

// Called from the stub (modifierlookup.h): token in ecx, count in rdx.
int64_t __fastcall DefinitionLoopFind(int32_t token, int64_t count) {
    return ModifierFind(token, count);
}

int32_t __fastcall GetTypeFromTokenHook(int32_t token) {
    const int64_t count = *reinterpret_cast<const int32_t*>(g_modLookup.count);
    const int64_t i = ModifierFind(token, count);
    if (i < 0)
        return modlookup::kNoType;
    const uint8_t* data = *reinterpret_cast<uint8_t* const*>(g_modLookup.data);
    return *reinterpret_cast<const int32_t*>(data + i * g_modLookup.stride + g_modLookup.type);
}

void InstallModifierLookup(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "fast_modifier_lookup", true)) {
        Log(LogLevel::Info, "modifier_lookup", "off (fast_modifier_lookup=0)");
        return;
    }
    g_modVerify = IniOn(self, "speed", "fast_modifier_lookup_verify", false);
    std::string error;
    if (!modlookup::Locate(img, g_modLookup, error)) {
        Log(LogLevel::Error, "modifier_lookup", "%s; off", error.c_str());
        return;
    }
    Log(LogLevel::Debug, "modifier_lookup",
        "TryAddDynamicModifier loop +%llX, GetTypeFromToken +%llX; table +%llX/+%llX, 0x%zx bytes, token +0x%zx, "
        "type +0x%zx",
        Rva(g_modLookup.loop), Rva(g_modLookup.getType), Rva(g_modLookup.data), Rva(g_modLookup.count),
        g_modLookup.stride, g_modLookup.token, g_modLookup.type);
    g_modIndex = new modlookup::TokenIndex();
    std::vector<uint8_t> code = modlookup::BuildLoopStub(
        reinterpret_cast<const void*>(&DefinitionLoopFind), g_modLookup.data, static_cast<uint32_t>(g_modLookup.stride),
        g_modLookup.found, g_modLookup.notFound);
    uint8_t* stub = AllocNear(g_modLookup.loop, code.size());
    if (!stub) {
        Log(LogLevel::Error, "modifier_lookup", "no memory for the stub; off");
        return;
    }
    memcpy(stub, code.data(), code.size());
    auto jumpTo = [](const void* to) {
        std::array<uint8_t, 14> j = {0xFF, 0x25, 0, 0, 0, 0};
        const auto v = reinterpret_cast<uint64_t>(to);
        memcpy(j.data() + 6, &v, sizeof(v));
        return j;
    };
    // GetTypeFromToken first: the loop alone would still be consistent with the game's searches.
    auto toHook = jumpTo(reinterpret_cast<const void*>(&GetTypeFromTokenHook));
    if (!WriteCode(g_modLookup.getType, toHook.data(), toHook.size())) {
        Log(LogLevel::Error, "modifier_lookup", "could not patch GetTypeFromToken; off");
        return;
    }
    // fast_startup_lookups (installed after this) patches the same TryAddDynamicModifier scan and
    // anchors fast_script_reader on its bytes; when it is on, leave that scan to it.
    auto toStub = jumpTo(stub);
    if (IniOn(self, "speed", "fast_startup_lookups", true)) {
        Log(LogLevel::Info, "modifier_lookup", "TryAddDynamicModifier left to fast_startup_lookups");
    } else if (!WriteCode(g_modLookup.loop, toStub.data(), toStub.size())) {
        Log(LogLevel::Error, "modifier_lookup", "could not patch TryAddDynamicModifier; GetTypeFromToken only");
    }
    g_modInstalled = true;
    Log(LogLevel::Info, "modifier_lookup", "on%s", g_modVerify ? "; verifying every lookup against the game's search" : "");
}

#ifdef SEF_DEV_STATS
void LogModifierLookupStats() {
    if (!g_modInstalled)
        return;
    AcquireSRWLockExclusive(&g_modLock);
    const auto stats = g_modIndex->stats();
    ReleaseSRWLockExclusive(&g_modLock);
    Log(LogLevel::Stats, "modifier_lookup", "lookups=%llu hits=%llu indexed=%llu rebuilds=%llu verify=%d mismatches=%llu",
        g_modCalls.load(), g_modHits.load(), stats.indexed, stats.rebuilds, g_modVerify, g_modMismatches.load());
}
#endif

// ---- File lookups ----
//
// The game's virtual file system (PhysFS) tries each mounted folder in turn, so a load makes over a
// million CreateFileW and GetFileAttributesExW calls that fail, nearly all because the folder doesn't
// exist in that mod (re/load_time.md). pathcache.h answers those from folder listings. The hooks
// sit in the exe's import table, so they need no patterns and see only the game's own calls.
//
// Only the game folder, workshop mods and the user folder's mod folder are answered: the rest of the
// user folder changes as the game runs. Calls from the exe that may change a folder drop its listing.
//
// [speed] fast_file_lookups=0 turns this off; fast_file_lookups_verify=1 also asks the file system
// for every answer, returns what it says, and logs any difference.

pathcache::Cache g_files;
bool g_filesVerify = false;
bool g_filesOn = false;
devstats::Counter g_fileLookups{0}, g_fileAnswered{0}, g_filePresentAnswered{0}, g_fileCompared{0};
std::atomic<uint64_t> g_fileMismatches{0}; // limits the verify log

using CreateFileWFn = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
using GetFileAttributesExWFn = BOOL(WINAPI*)(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID);
using CreateDirectoryWFn = BOOL(WINAPI*)(LPCWSTR, LPSECURITY_ATTRIBUTES);
using PathOnlyFn = BOOL(WINAPI*)(LPCWSTR);
using MoveFileExWFn = BOOL(WINAPI*)(LPCWSTR, LPCWSTR, DWORD);
using MoveFileWFn = BOOL(WINAPI*)(LPCWSTR, LPCWSTR);
CreateFileWFn g_origCreateFileW = nullptr;
GetFileAttributesExWFn g_origGetAttributes = nullptr;
CreateDirectoryWFn g_origCreateDirectoryW = nullptr;
PathOnlyFn g_origDeleteFileW = nullptr, g_origRemoveDirectoryW = nullptr;
MoveFileExWFn g_origMoveFileExW = nullptr;
MoveFileWFn g_origMoveFileW = nullptr;

// The cache's error for a path, or 0 to ask the file system.
DWORD MissingError(LPCWSTR path) {
    g_fileLookups.fetch_add(1, std::memory_order_relaxed);
    switch (g_files.Query(path)) {
    case pathcache::Answer::MissingFile:
        return ERROR_FILE_NOT_FOUND;
    case pathcache::Answer::MissingPath:
        return ERROR_PATH_NOT_FOUND;
    default:
        return 0;
    }
}

std::string LogPath(LPCWSTR path) {
    int size = WideCharToMultiByte(CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
    if (!size)
        return "[unavailable path]";
    std::string text(size, '\0');
    if (!WideCharToMultiByte(CP_UTF8, 0, path, -1, text.data(), size, nullptr, nullptr)) {
        return "[unavailable path]";
    }
    text.pop_back(); // The size returned by Windows includes the terminator.
    return text;
}

void CompareFileAnswer(LPCWSTR path, DWORD cached, bool found, DWORD real) {
    g_fileCompared.fetch_add(1, std::memory_order_relaxed);
    if ((found || real != cached) && g_fileMismatches.fetch_add(1) < 20) {
        Log(LogLevel::Error, "file_lookups", "MISMATCH: cache says error %lu, file system says %s %lu: %s", cached,
            found ? "found" : "error", found ? 0 : real, LogPath(path).c_str());
    }
}

HANDLE WINAPI CreateFileWHook(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security,
                              DWORD disposition, DWORD flags, HANDLE templateFile) {
    constexpr DWORD kWrites = GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE;
    if (!path)
        return g_origCreateFileW(path, access, share, security, disposition, flags, templateFile);
    if (disposition != OPEN_EXISTING || (access & kWrites)) {
        HANDLE h = g_origCreateFileW(path, access, share, security, disposition, flags, templateFile);
        DWORD error = GetLastError();
        g_files.Invalidate(path);
        SetLastError(error);
        return h;
    }
    DWORD cached = MissingError(path);
    if (cached == 0)
        return g_origCreateFileW(path, access, share, security, disposition, flags, templateFile);
    if (g_filesVerify) {
        HANDLE h = g_origCreateFileW(path, access, share, security, disposition, flags, templateFile);
        DWORD error = GetLastError();
        CompareFileAnswer(path, cached, h != INVALID_HANDLE_VALUE, error);
        SetLastError(error);
        return h;
    }
    g_fileAnswered.fetch_add(1, std::memory_order_relaxed);
    SetLastError(cached);
    return INVALID_HANDLE_VALUE;
}

BOOL WINAPI GetAttributesHook(LPCWSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID out) {
    if (!path || level != GetFileExInfoStandard || !out)
        return g_origGetAttributes(path, level, out);
    g_fileLookups.fetch_add(1, std::memory_order_relaxed);
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    const pathcache::Answer ans = g_files.Query(path, &attr);
    if (ans == pathcache::Answer::Unknown)
        return g_origGetAttributes(path, level, out);
    if (ans == pathcache::Answer::Present) {
        if (g_filesVerify) {
            BOOL ok = g_origGetAttributes(path, level, out);
            DWORD error = GetLastError();
            g_fileCompared.fetch_add(1, std::memory_order_relaxed);
            const auto* w = static_cast<const WIN32_FILE_ATTRIBUTE_DATA*>(out);
            bool same = ok && w->dwFileAttributes == attr.dwFileAttributes && w->nFileSizeHigh == attr.nFileSizeHigh &&
                        w->nFileSizeLow == attr.nFileSizeLow &&
                        CompareFileTime(&w->ftLastWriteTime, &attr.ftLastWriteTime) == 0 &&
                        CompareFileTime(&w->ftCreationTime, &attr.ftCreationTime) == 0;
            if (!same && g_fileMismatches.fetch_add(1) < 20) {
                Log(LogLevel::Error, "file_lookups", "MISMATCH: cache says present, file system says %s %lu: %s",
                    ok ? "different attrs" : "error", ok ? 0 : error, LogPath(path).c_str());
            }
            SetLastError(error);
            return ok;
        }
        *static_cast<WIN32_FILE_ATTRIBUTE_DATA*>(out) = attr;
        g_filePresentAnswered.fetch_add(1, std::memory_order_relaxed);
        return TRUE;
    }
    DWORD cached = ans == pathcache::Answer::MissingFile ? ERROR_FILE_NOT_FOUND : ERROR_PATH_NOT_FOUND;
    if (g_filesVerify) {
        BOOL ok = g_origGetAttributes(path, level, out);
        DWORD error = GetLastError();
        CompareFileAnswer(path, cached, ok != FALSE, error);
        SetLastError(error);
        return ok;
    }
    g_fileAnswered.fetch_add(1, std::memory_order_relaxed);
    SetLastError(cached);
    return FALSE;
}

// The calls that change a folder: run them, then forget the listings of the paths they touched.
void DropDirsKeepingError(LPCWSTR a, LPCWSTR b = nullptr) {
    DWORD error = GetLastError();
    if (a)
        g_files.DropIfUnderRoot(a);
    if (b)
        g_files.DropIfUnderRoot(b);
    SetLastError(error);
}
void InvalidateKeepingError(LPCWSTR a, LPCWSTR b = nullptr) {
    DWORD error = GetLastError();
    if (a)
        g_files.Invalidate(a);
    if (b)
        g_files.Invalidate(b);
    SetLastError(error);
}
BOOL WINAPI CreateDirectoryWHook(LPCWSTR path, LPSECURITY_ATTRIBUTES security) {
    BOOL r = g_origCreateDirectoryW(path, security);
    DropDirsKeepingError(path);
    return r;
}
BOOL WINAPI DeleteFileWHook(LPCWSTR path) {
    BOOL r = g_origDeleteFileW(path);
    InvalidateKeepingError(path);
    return r;
}
BOOL WINAPI RemoveDirectoryWHook(LPCWSTR path) {
    BOOL r = g_origRemoveDirectoryW(path);
    DropDirsKeepingError(path);
    return r;
}
BOOL WINAPI MoveFileExWHook(LPCWSTR from, LPCWSTR to, DWORD flags) {
    BOOL r = g_origMoveFileExW(from, to, flags);
    DropDirsKeepingError(from, to);
    return r;
}
BOOL WINAPI MoveFileWHook(LPCWSTR from, LPCWSTR to) {
    BOOL r = g_origMoveFileW(from, to);
    DropDirsKeepingError(from, to);
    return r;
}

void InstallFileLookups(HMODULE self) {
    if (!IniOn(self, "speed", "fast_file_lookups", true)) {
        Log(LogLevel::Info, "file_lookups", "off (fast_file_lookups=0)");
        return;
    }
    g_filesVerify = IniOn(self, "speed", "fast_file_lookups_verify", false);
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        Log(LogLevel::Error, "file_lookups", "no exe path; off");
        return;
    }
    if (wchar_t* slash = wcsrchr(exe, L'\\'))
        *slash = 0;
    g_files.AddRoot(exe);
    g_files.AddRootMarker(L"\\workshop\\content\\281990\\");
    g_files.AddRootMarker(L"\\paradox interactive\\stellaris\\mod\\");
    // The calls that change folders first: nothing is answered until the two lookups are hooked.
    struct Import {
        const char* name;
        void* hook;
        void** original;
    };
    const Import writers[] = {
        {"CreateDirectoryW", reinterpret_cast<void*>(&CreateDirectoryWHook),
         reinterpret_cast<void**>(&g_origCreateDirectoryW)},
        {"DeleteFileW", reinterpret_cast<void*>(&DeleteFileWHook), reinterpret_cast<void**>(&g_origDeleteFileW)},
        {"RemoveDirectoryW", reinterpret_cast<void*>(&RemoveDirectoryWHook),
         reinterpret_cast<void**>(&g_origRemoveDirectoryW)},
        {"MoveFileExW", reinterpret_cast<void*>(&MoveFileExWHook), reinterpret_cast<void**>(&g_origMoveFileExW)},
        {"MoveFileW", reinterpret_cast<void*>(&MoveFileWHook), reinterpret_cast<void**>(&g_origMoveFileW)},
    };
    int writerHooks = 0;
    for (const Import& i : writers)
        writerHooks += HookKernel32Import(i.name, i.hook, i.original);
    // CreateFileW must be in place for the cache to hear of the game's writes: without it, nothing
    // is answered, and GetFileAttributesExW isn't touched.
    if (!HookKernel32Import("CreateFileW", reinterpret_cast<void*>(&CreateFileWHook),
                            reinterpret_cast<void**>(&g_origCreateFileW))) {
        Log(LogLevel::Error, "file_lookups", "CreateFileW isn't imported; off");
        return;
    }
    if (!HookKernel32Import("GetFileAttributesExW", reinterpret_cast<void*>(&GetAttributesHook),
                            reinterpret_cast<void**>(&g_origGetAttributes))) {
        Log(LogLevel::Warn, "file_lookups", "GetFileAttributesExW isn't imported; only opens are answered");
    }
    g_filesOn = true;
    Log(LogLevel::Info, "file_lookups", "import hooks installed (%d of 5 calls that change folders); game folder %s%s",
        writerHooks, LogPath(exe).c_str(), g_filesVerify ? "; verifying every answer against the file system" : "");
}

#ifdef SEF_DEV_STATS
void LogFileLookupStats() {
    if (!g_filesOn)
        return;
    uint64_t lookups = g_fileLookups.load();
    uint64_t missing = g_fileAnswered.load();
    uint64_t present = g_filePresentAnswered.load();
    uint64_t answered = g_filesVerify ? g_fileCompared.load() : (missing + present);
    Log(LogLevel::Stats, "file_lookups",
        "lookups=%llu answered_missing=%llu answered_present=%llu answered_pct=%.1f folder_listings=%llu "
        "verify=%d mismatches=%llu",
        lookups, missing, present, lookups ? 100.0 * answered / lookups : 0.0, g_files.Listings(), g_filesVerify,
        g_fileMismatches.load());
}
#endif
