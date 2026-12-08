// [speed] startup lookup hashes (fast_startup_lookups) and script reader speedups
// (fast_script_reader):
//   - modifier definition token hash (CPdxModifier::TryReadMember & CModifier::TryAddDynamicModifier)
//   - global @variable hash (CReader::FindVariable & CReader::ReadVariable inline scan)
//   - backward scan for CEffectDatabase::RemoveInstance
//   - single-pass CMetaScriptTemplate::ProcessSourceForArguments and CString::ReplaceAll
//   - 4.6.0+ key hash tables for CTraitDatabase::FindByName and CStaticModifierDatabase::Find
// Included by dllmain.cpp.

// ---- Startup lookup hashes (fast_startup_lookups) ----

locate::StartupLookupLocations g_startupLookups;
bool g_startupLookupsInstalled = false;
bool g_startupLookupsVerify = false;

startup_opt::TokenIndex g_modDefIndex;
devstats::Counter g_addModFound{0}, g_addModNew{0};

int __fastcall FindModDefIndex(int32_t token) {
    const uint8_t* arr = *reinterpret_cast<const uint8_t* const*>(g_startupLookups.modDefs);
    const int count = *reinterpret_cast<const int32_t*>(g_startupLookups.modDefs + 0xC);
    if (count <= 0 || !arr)
        return -1;
    const ptrdiff_t stride = static_cast<ptrdiff_t>(g_startupLookups.modDefStride);
    const ptrdiff_t offset = static_cast<ptrdiff_t>(g_startupLookups.modDefToken);
    const int r = g_modDefIndex.Find(arr, count, token, stride, offset);
    if (g_startupLookupsVerify) {
        const int s = g_modDefIndex.Scan(arr, count, token, stride, offset);
        if (s != r && g_modDefIndex.mismatches.fetch_add(1, std::memory_order_relaxed) < 10)
            Log(LogLevel::Error, "startup_lookups", "MISMATCH modDef token=%d: hash=%d scan=%d", token, r, s);
        return s;
    }
    return r;
}

const uint8_t* __fastcall FindModDefEntry(int32_t token) {
    const int r = FindModDefIndex(token);
    (r < 0 ? g_addModNew : g_addModFound).fetch_add(1, std::memory_order_relaxed);
    if (r < 0)
        return nullptr;
    const uint8_t* arr = *reinterpret_cast<const uint8_t* const*>(g_startupLookups.modDefs);
    return arr + static_cast<ptrdiff_t>(r) * static_cast<ptrdiff_t>(g_startupLookups.modDefStride);
}

using ReaderFindVarFn = bool(__fastcall*)(int32_t token, const void* variables, void* out);
ReaderFindVarFn g_origFindVariable = nullptr;
std::mutex g_varIndexMutex;
std::unordered_map<const void*, startup_opt::TokenIndex*> g_varIndexes;
uintptr_t g_imageEnd = 0;
devstats::Counter g_varLocal{0}, g_varInline{0};

startup_opt::TokenIndex* GetVarIndex(const void* arr) {
    std::lock_guard<std::mutex> lock(g_varIndexMutex);
    auto*& slot = g_varIndexes[arr];
    if (!slot)
        slot = new startup_opt::TokenIndex();
    return slot;
}

bool __fastcall FindVariableHook(int32_t token, const void* variables, void* out) {
    const uintptr_t a = reinterpret_cast<uintptr_t>(variables);
    if (a < g_base || a >= g_imageEnd) {
        g_varLocal.fetch_add(1, std::memory_order_relaxed);
        return g_origFindVariable(token, variables, out);
    }
    const auto* vars = static_cast<const uint8_t*>(variables);
    const uint8_t* data = *reinterpret_cast<const uint8_t* const*>(vars + g_startupLookups.varArrayData);
    const int count = *reinterpret_cast<const int32_t*>(vars + g_startupLookups.varArrayCount);
    if (count <= 0 || !data)
        return false;
    const ptrdiff_t stride = static_cast<ptrdiff_t>(g_startupLookups.varStride);
    const ptrdiff_t offset = static_cast<ptrdiff_t>(g_startupLookups.varToken);
    auto* index = GetVarIndex(variables);
    int r = index->Find(data, count, token, stride, offset);
    if (g_startupLookupsVerify) {
        const int s = index->Scan(data, count, token, stride, offset);
        if (s != r && index->mismatches.fetch_add(1, std::memory_order_relaxed) < 10)
            Log(LogLevel::Error, "startup_lookups", "MISMATCH @var token=%d: hash=%d scan=%d", token, r, s);
        r = s;
    }
    if (r < 0)
        return false;
    alignas(8) uint8_t view[0x40]{};
    *reinterpret_cast<const uint8_t**>(view + g_startupLookups.varArrayData) = data + static_cast<ptrdiff_t>(r) * stride;
    *reinterpret_cast<int32_t*>(view + g_startupLookups.varArrayCount) = 1;
    return g_origFindVariable(token, view, out);
}

int __fastcall FindGlobalVarIndex(int32_t token) {
    const uint8_t* arr = g_startupLookups.globalVars;
    const uint8_t* data = *reinterpret_cast<const uint8_t* const*>(arr + g_startupLookups.varArrayData);
    const int count = *reinterpret_cast<const int32_t*>(arr + g_startupLookups.varArrayCount);
    if (count <= 0 || !data)
        return -1;
    const ptrdiff_t stride = static_cast<ptrdiff_t>(g_startupLookups.varStride);
    const ptrdiff_t offset = static_cast<ptrdiff_t>(g_startupLookups.varToken);
    auto* index = GetVarIndex(arr);
    g_varInline.fetch_add(1, std::memory_order_relaxed);
    int r = index->Find(data, count, token, stride, offset);
    if (g_startupLookupsVerify) {
        const int s = index->Scan(data, count, token, stride, offset);
        if (s != r && index->mismatches.fetch_add(1, std::memory_order_relaxed) < 10)
            Log(LogLevel::Error, "startup_lookups", "MISMATCH global @var token=%d: hash=%d scan=%d", token, r, s);
        r = s;
    }
    return r;
}

devstats::Counter g_effectRemCalls{0}, g_effectRemSteps{0};
std::atomic<uint64_t> g_effectRemMismatches{0};

int __fastcall FindEffectInstanceBack(const uint8_t* database, const void* effect) {
    const void* const* data = *reinterpret_cast<const void* const* const*>(database + g_startupLookups.effectArrayData);
    const int count = *reinterpret_cast<const int32_t*>(database + g_startupLookups.effectArrayCount);
    g_effectRemCalls.fetch_add(1, std::memory_order_relaxed);
    int i = count - 1;
    for (; i >= 0; --i) {
        if (data[i] == effect)
            break;
    }
    g_effectRemSteps.fetch_add(static_cast<uint64_t>(count - (i < 0 ? 0 : i)), std::memory_order_relaxed);
    if (g_startupLookupsVerify) {
        int fwd = -1;
        for (int j = 0; j < count; ++j) {
            if (data[j] == effect) {
                fwd = j;
                break;
            }
        }
        if (fwd != i && g_effectRemMismatches.fetch_add(1, std::memory_order_relaxed) < 10)
            Log(LogLevel::Error, "startup_lookups", "MISMATCH effect remove: back=%d fwd=%d", i, fwd);
        return fwd;
    }
    return i;
}

bool PatchRel32Jump(uint8_t* at, uint8_t* stub) {
    uint8_t patch[5];
    patch[0] = 0xE9;
    int32_t rel = static_cast<int32_t>(stub - (at + 5));
    memcpy(patch + 1, &rel, 4);
    return WriteCode(at, patch, sizeof(patch));
}

void EmitAbsJump(uint8_t*& w, const void* target) {
    w[0] = 0xFF;
    w[1] = 0x25;
    memset(w + 2, 0, 4);
    uintptr_t a = reinterpret_cast<uintptr_t>(target);
    memcpy(w + 6, &a, 8);
    w += 14;
}

void EmitCallAbs(uint8_t*& w, const void* fn) {
    w[0] = 0x48;
    w[1] = 0xB8;
    uintptr_t a = reinterpret_cast<uintptr_t>(fn);
    memcpy(w + 2, &a, 8);
    w[10] = 0xFF;
    w[11] = 0xD0;
    w += 12;
}

void InstallStartupLookups(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "fast_startup_lookups", true)) {
        Log(LogLevel::Info, "startup_lookups", "off (fast_startup_lookups=0)");
        return;
    }
    g_startupLookupsVerify = IniOn(self, "speed", "fast_startup_lookups_verify", false);
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(img.base);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(img.base + dos->e_lfanew);
    g_imageEnd = g_base + nt->OptionalHeader.SizeOfImage;

    std::string error;
    if (!locate::LocateStartupLookups(img, g_startupLookups, error)) {
        Log(LogLevel::Error, "startup_lookups", "%s; off", error.c_str());
        return;
    }
    int installed = 0;

    // 1. CPdxModifier::TryReadMember scan -> FindModDefIndex
    if (uint8_t* stub = AllocNear(g_startupLookups.tryReadPatch, 64)) {
        uint8_t* w = stub;
        // mov ecx, r8d; call FindModDefIndex; mov edi, eax; test eax, eax; js not_found; jmp found; not_found: jmp
        w[0] = 0x44;
        w[1] = 0x89;
        w[2] = 0xC1;
        w += 3;
        EmitCallAbs(w, reinterpret_cast<const void*>(&FindModDefIndex));
        const uint8_t tail[] = {0x89, 0xC7, 0x85, 0xC0, 0x78, 0x0E}; // js +14 (over 14-byte abs jmp)
        memcpy(w, tail, sizeof(tail));
        w += sizeof(tail);
        EmitAbsJump(w, g_startupLookups.tryReadFound);
        EmitAbsJump(w, g_startupLookups.tryReadNotFound);
        if (PatchRel32Jump(g_startupLookups.tryReadPatch, stub))
            ++installed;
    }

    // 2. CModifier::TryAddDynamicModifier scan -> FindModDefEntry
    if (uint8_t* stub = AllocNear(g_startupLookups.addDynPatch, 80)) {
        uint8_t* w = stub;
        // mov ecx, ebx; call FindModDefEntry; test rax, rax; jz none; mov r8, rax; jmp found;
        // none: mov rax, &count; movsxd rax, [rax]; jmp noneTarget
        w[0] = 0x89;
        w[1] = 0xD9;
        w += 2;
        EmitCallAbs(w, reinterpret_cast<const void*>(&FindModDefEntry));
        const uint8_t chk[] = {0x48, 0x85, 0xC0, 0x74, 0x11, 0x49, 0x89, 0xC0}; // jz +17 (3 + 14)
        memcpy(w, chk, sizeof(chk));
        w += sizeof(chk);
        EmitAbsJump(w, g_startupLookups.addDynFound);
        // none: mov rax, imm64(defs+0xC); movsxd rax, dword ptr [rax]; jmp addDynNone
        w[0] = 0x48;
        w[1] = 0xB8;
        uintptr_t cntAddr = reinterpret_cast<uintptr_t>(g_startupLookups.modDefs + 0xC);
        memcpy(w + 2, &cntAddr, 8);
        w[10] = 0x48;
        w[11] = 0x63;
        w[12] = 0x00;
        w += 13;
        EmitAbsJump(w, g_startupLookups.addDynNone);
        if (PatchRel32Jump(g_startupLookups.addDynPatch, stub))
            ++installed;
    }

    // 3. CReader::FindVariable
    if (auto tramp = InstallJumpHook(g_startupLookups.findVar, locate::kFindVarHookStolen,
                                     reinterpret_cast<void*>(&FindVariableHook))) {
        g_origFindVariable = reinterpret_cast<ReaderFindVarFn>(tramp);
        ++installed;
    }

    // 4. CReader::ReadVariable inline global @variable scan
    if (uint8_t* stub = AllocNear(g_startupLookups.globVarPatch, 80)) {
        uint8_t* w = stub;
        // mov ecx, esi; call FindGlobalVarIndex; test eax, eax; js none;
        // movsxd rdx, eax; mov rbx, imm64(gvars+data); mov rbx, [rbx]; jmp found; none: jmp noneTarget
        w[0] = 0x89;
        w[1] = 0xF1;
        w += 2;
        EmitCallAbs(w, reinterpret_cast<const void*>(&FindGlobalVarIndex));
        const uint8_t chk[] = {0x85, 0xC0, 0x78, 0x1E, 0x48, 0x63, 0xD0, 0x48, 0xBB}; // js +30 (3+10+3+14)
        memcpy(w, chk, sizeof(chk));
        w += sizeof(chk);
        uintptr_t dataAddr = reinterpret_cast<uintptr_t>(g_startupLookups.globalVars + g_startupLookups.varArrayData);
        memcpy(w, &dataAddr, 8);
        w += 8;
        w[0] = 0x48;
        w[1] = 0x8B;
        w[2] = 0x1B;
        w += 3;
        EmitAbsJump(w, g_startupLookups.globVarFound);
        EmitAbsJump(w, g_startupLookups.globVarNone);
        if (PatchRel32Jump(g_startupLookups.globVarPatch, stub))
            ++installed;
    }

    // 5. CEffectDatabase::RemoveInstance backward scan
    if (uint8_t* stub = AllocNear(g_startupLookups.effectRemPatch, 80)) {
        uint8_t* w = stub;
        // mov rbx, rcx; mov rdx, rdi; call FindEffectInstanceBack;
        // mov rcx, rbx; movsxd rdx, [rbx+count]; mov r8d, eax; test eax, eax; js absent; jmp found; absent: jmp
        const uint8_t pre[] = {0x48, 0x8B, 0xD9, 0x48, 0x8B, 0xD7};
        memcpy(w, pre, sizeof(pre));
        w += sizeof(pre);
        EmitCallAbs(w, reinterpret_cast<const void*>(&FindEffectInstanceBack));
        const uint8_t post[] = {0x48,
                                0x8B,
                                0xCB,
                                0x48,
                                0x63,
                                0x53,
                                static_cast<uint8_t>(g_startupLookups.effectArrayCount),
                                0x44,
                                0x8B,
                                0xC0,
                                0x85,
                                0xC0,
                                0x78,
                                0x0E};
        memcpy(w, post, sizeof(post));
        w += sizeof(post);
        EmitAbsJump(w, g_startupLookups.effectRemFound);
        EmitAbsJump(w, g_startupLookups.effectRemAbsent);
        if (PatchRel32Jump(g_startupLookups.effectRemPatch, stub))
            ++installed;
    }

    g_startupLookupsInstalled = installed > 0;
    Log(LogLevel::Info, "startup_lookups", "%d of 5 hooks installed%s", installed,
        g_startupLookupsVerify ? "; verifying against linear scans" : "");
}

#ifdef SEF_DEV_STATS
void LogStartupLookupStats() {
    if (!g_startupLookupsInstalled)
        return;
    Log(LogLevel::Stats, "startup_lookups",
        "mod_hits=%llu mod_misses=%llu mod_rebuilds=%llu mod_mismatches=%llu add_found=%llu add_new=%llu "
        "var_local=%llu var_inline=%llu effect_calls=%llu effect_steps=%llu",
        g_modDefIndex.hits.load(), g_modDefIndex.misses.load(), g_modDefIndex.rebuilds.load(),
        g_modDefIndex.mismatches.load(), g_addModFound.load(), g_addModNew.load(), g_varLocal.load(),
        g_varInline.load(), g_effectRemCalls.load(), g_effectRemSteps.load());
}
#endif

// ---- Script reader speedups (fast_script_reader) ----

locate::ScriptReaderLocations g_scriptReader;
bool g_scriptReaderInstalled = false;
bool g_scriptReaderVerify = false;

using ProcessArgsFn = void(__fastcall*)(game::String* source, const void* arguments, const void* places);
using GetArgValueFn = game::String*(__fastcall*)(game::String * out, const void* arguments, const void* places,
                                                 const void* place);
using ReplaceAllFn = void(__fastcall*)(game::String* s, const char* from, const char* to);
using DbFindFn = void*(__fastcall*)(const void* db, const game::String* key);

ProcessArgsFn g_origProcessArgs = nullptr;
ReplaceAllFn g_origReplaceAll = nullptr;
DbFindFn g_origTraitFind = nullptr;
DbFindFn g_origStaticModFind = nullptr;

devstats::Counter g_procArgsCalls{0}, g_procArgsPlaces{0}, g_procArgsEngine{0};
devstats::Counter g_repAllCalls{0}, g_repAllPlaces{0}, g_repAllEngine{0};
devstats::Counter g_traitEngine{0}, g_staticModEngine{0};
std::atomic<uint64_t> g_procArgsMismatches{0}, g_repAllMismatches{0};

void __fastcall ProcessArgsHook(game::String* source, const void* arguments, const void* places) {
    const int n = At<int32_t>(static_cast<const uint8_t*>(places), g_scriptReader.argArrayCount);
    if (n <= 0) {
        g_origProcessArgs(source, arguments, places);
        return;
    }
    const uint8_t* place = At<const uint8_t*>(static_cast<const uint8_t*>(places), g_scriptReader.argArrayData);
    const size_t length = source->size;
    const char* chars = source->data();
    bool plain = place != nullptr && length < 0x7FFFFFFF && memchr(chars, 0, length) == nullptr;
    int64_t reach = 0;
    const ptrdiff_t stride = static_cast<ptrdiff_t>(g_scriptReader.argStride);
    for (int i = 0; i < n && plain; ++i) {
        const uint8_t* p = place + static_cast<ptrdiff_t>(i) * stride;
        const int32_t start = At<int32_t>(p, g_scriptReader.argStart);
        const int32_t end = At<int32_t>(p, g_scriptReader.argEnd);
        plain = start >= reach && end >= start && static_cast<size_t>(end) <= length;
        reach = end;
    }
    if (!plain) {
        g_procArgsEngine.fetch_add(1, std::memory_order_relaxed);
        g_origProcessArgs(source, arguments, places);
        return;
    }
    auto getVal = reinterpret_cast<GetArgValueFn>(g_scriptReader.getArgValue);
    static thread_local std::vector<std::string> values;
    if (values.size() < static_cast<size_t>(n))
        values.resize(static_cast<size_t>(n));
    size_t total = length;
    for (int i = n - 1; i >= 0; --i) {
        game::String val{};
        val.cap = 0xF;
        getVal(&val, arguments, places, place + static_cast<ptrdiff_t>(i) * stride);
        const std::string_view v(val.data(), val.size);
        plain = plain && memchr(v.data(), 0, v.size()) == nullptr;
        values[static_cast<size_t>(i)].assign(v.data(), v.size());
        total += v.size();
        FreeGameString(val);
    }
    if (!plain) {
        g_procArgsEngine.fetch_add(1, std::memory_order_relaxed);
        g_origProcessArgs(source, arguments, places);
        return;
    }
    static thread_local std::string out;
    out.clear();
    out.reserve(total);
    size_t at = 0;
    for (int i = 0; i < n; ++i) {
        const uint8_t* p = place + static_cast<ptrdiff_t>(i) * stride;
        const size_t start = static_cast<size_t>(At<int32_t>(p, g_scriptReader.argStart));
        out.append(chars + at, start - at);
        out.append(values[static_cast<size_t>(i)]);
        at = static_cast<size_t>(At<int32_t>(p, g_scriptReader.argEnd));
    }
    out.append(chars + at, length - at);
    g_procArgsCalls.fetch_add(1, std::memory_order_relaxed);
    g_procArgsPlaces.fetch_add(static_cast<uint64_t>(n), std::memory_order_relaxed);
    if (g_scriptReaderVerify) {
        g_origProcessArgs(source, arguments, places);
        if (std::string_view(source->data(), source->size) != std::string_view(out) &&
            g_procArgsMismatches.fetch_add(1, std::memory_order_relaxed) < 10) {
            Log(LogLevel::Error, "script_reader", "MISMATCH ProcessSourceForArguments: %d places, ours=%zu game=%zu",
                n, out.size(), source->size);
        }
        return;
    }
    reinterpret_cast<game::AssignFn>(g_scriptReader.stringAssign)(source, out.data(), out.size());
}

void __fastcall ReplaceAllHook(game::String* s, const char* from, const char* to) {
    if (!s || !from || !to) {
        g_origReplaceAll(s, from, to);
        return;
    }
    const std::string_view all(s->data(), s->size);
    const size_t fromLen = strlen(from);
    const size_t toLen = strlen(to);
    const char* lo = all.data();
    const char* hi = lo + all.size();
    if (fromLen == 0 || fromLen == toLen || fromLen > 0x7FFFFFFF || toLen > 0x7FFFFFFF ||
        (from >= lo && from <= hi) || (to >= lo && to <= hi)) {
        g_repAllEngine.fetch_add(1, std::memory_order_relaxed);
        g_origReplaceAll(s, from, to);
        return;
    }
    static thread_local std::string out;
    const uint64_t places = startup_opt::ReplaceAllOnePass(all, {from, fromLen}, {to, toLen}, out);
    if (places == 0)
        return;
    g_repAllCalls.fetch_add(1, std::memory_order_relaxed);
    g_repAllPlaces.fetch_add(places, std::memory_order_relaxed);
    if (g_scriptReaderVerify) {
        g_origReplaceAll(s, from, to);
        if (std::string_view(s->data(), s->size) != std::string_view(out) &&
            g_repAllMismatches.fetch_add(1, std::memory_order_relaxed) < 10) {
            Log(LogLevel::Error, "script_reader", "MISMATCH ReplaceAll: %llu places, ours=%zu game=%zu",
                static_cast<unsigned long long>(places), out.size(), s->size);
        }
        return;
    }
    reinterpret_cast<game::AssignFn>(g_scriptReader.stringAssign)(s, out.data(), out.size());
}

struct TraitKeyGetter {
    std::string_view operator()(const void* obj) const {
        const auto* s = reinterpret_cast<const game::String*>(static_cast<const uint8_t*>(obj) +
                                                              g_scriptReader.traitKeyOffset - 0x10);
        return {s->data(), s->size};
    }
};
struct StaticModKeyGetter {
    std::string_view operator()(const void* obj) const {
        const auto* s = reinterpret_cast<const game::String*>(static_cast<const uint8_t*>(obj) +
                                                              g_scriptReader.staticModKey);
        return {s->data(), s->size};
    }
};

startup_opt::NameIndex<TraitKeyGetter> g_traitIndex{TraitKeyGetter{}};
startup_opt::NameIndex<StaticModKeyGetter> g_staticModIndex{StaticModKeyGetter{}};

void* __fastcall TraitFindHook(const void* db, const game::String* key) {
    constexpr int kMaxSlots = 1 << 16;
    constexpr int kMaxObjs = 1 << 24;
    const auto* d = static_cast<const uint8_t*>(db);
    const uint8_t* slots = At<const uint8_t*>(d, g_scriptReader.traitGroups);
    const int n = At<int32_t>(d, g_scriptReader.traitGroupsMask) +
                  *(d + g_scriptReader.traitGroupsExtra) + 1;
    if (!slots || n <= 0 || n > kMaxSlots) {
        g_traitEngine.fetch_add(1, std::memory_order_relaxed);
        return g_origTraitFind(db, key);
    }
    static thread_local std::vector<startup_opt::ArrayView> views;
    views.resize(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const uint8_t* slot = slots + static_cast<ptrdiff_t>(i) * static_cast<ptrdiff_t>(g_scriptReader.traitSlotSize);
        if (slot[g_scriptReader.traitSlotUsed] == 0) {
            views[static_cast<size_t>(i)] = {nullptr, -1};
            continue;
        }
        const uint8_t* arr = slot + g_scriptReader.traitSlotTraits;
        const auto data = At<const void* const*>(arr, 0x8);
        const int count = At<int32_t>(arr, 0x14);
        if (count < 0 || count > kMaxObjs || (count > 0 && !data)) {
            g_traitEngine.fetch_add(1, std::memory_order_relaxed);
            return g_origTraitFind(db, key);
        }
        views[static_cast<size_t>(i)] = {data, count};
    }
    const void* obj = nullptr;
    if (!g_traitIndex.Find(db, views.data(), n, {key->data(), key->size}, &obj)) {
        g_traitEngine.fetch_add(1, std::memory_order_relaxed);
        return g_origTraitFind(db, key);
    }
    void* mine = obj ? const_cast<void*>(obj) : *g_scriptReader.nullTrait;
    if (g_scriptReaderVerify) {
        void* engine = g_origTraitFind(db, key);
        if (engine != mine && g_traitIndex.mismatches.fetch_add(1, std::memory_order_relaxed) < 10)
            Log(LogLevel::Error, "script_reader", "MISMATCH trait lookup for %.*s", static_cast<int>(key->size),
                key->data());
        return engine;
    }
    return mine;
}

void* __fastcall StaticModFindHook(const void* db, const game::String* key) {
    constexpr int kMaxObjs = 1 << 24;
    const auto* arr = static_cast<const uint8_t*>(db) + g_scriptReader.staticModObjects;
    const startup_opt::ArrayView v{At<const void* const*>(arr, 0x8), At<int32_t>(arr, 0x14)};
    if (v.count <= 0 || v.count > kMaxObjs || !v.data) {
        g_staticModEngine.fetch_add(1, std::memory_order_relaxed);
        return g_origStaticModFind(db, key);
    }
    const void* obj = nullptr;
    if (!g_staticModIndex.Find(db, &v, 1, {key->data(), key->size}, &obj)) {
        g_staticModEngine.fetch_add(1, std::memory_order_relaxed);
        return g_origStaticModFind(db, key);
    }
    if (obj && *(static_cast<const uint8_t*>(obj) + g_scriptReader.staticModRemoved) != 0)
        obj = nullptr;
    void* mine = obj ? const_cast<void*>(obj) : *g_scriptReader.nullStaticMod;
    if (g_scriptReaderVerify) {
        void* engine = g_origStaticModFind(db, key);
        if (engine != mine && g_staticModIndex.mismatches.fetch_add(1, std::memory_order_relaxed) < 10)
            Log(LogLevel::Error, "script_reader", "MISMATCH static modifier lookup for %.*s",
                static_cast<int>(key->size), key->data());
        return engine;
    }
    return mine;
}

void InstallScriptReader(HMODULE self, const locate::Image& img) {
    if (!IniOn(self, "speed", "fast_script_reader", true)) {
        Log(LogLevel::Info, "script_reader", "off (fast_script_reader=0)");
        return;
    }
    g_scriptReaderVerify = IniOn(self, "speed", "fast_script_reader_verify", false);
    std::string error;
    if (!locate::LocateScriptReader(img, g_startupLookups.addDynPatch, g_scriptReader, error)) {
        Log(LogLevel::Error, "script_reader", "%s; off", error.c_str());
        return;
    }
    int installed = 0;
    if (auto t = InstallJumpHook(g_scriptReader.processArgs, locate::kProcessArgsStolenBytes,
                                 reinterpret_cast<void*>(&ProcessArgsHook))) {
        g_origProcessArgs = reinterpret_cast<ProcessArgsFn>(t);
        ++installed;
    }
    if (auto t = InstallJumpHook(g_scriptReader.replaceAll, locate::kReplaceAllStolenBytes,
                                 reinterpret_cast<void*>(&ReplaceAllHook))) {
        g_origReplaceAll = reinterpret_cast<ReplaceAllFn>(t);
        ++installed;
    }
    if (g_scriptReader.traitFind) {
        if (auto t = InstallJumpHook(g_scriptReader.traitFind, locate::kTraitFindHookStolen,
                                     reinterpret_cast<void*>(&TraitFindHook))) {
            g_origTraitFind = reinterpret_cast<DbFindFn>(t);
            ++installed;
        }
    }
    if (g_scriptReader.staticModFind) {
        if (auto t = InstallJumpHook(g_scriptReader.staticModFind, locate::kStaticModFindStolenBytes,
                                     reinterpret_cast<void*>(&StaticModFindHook))) {
            g_origStaticModFind = reinterpret_cast<DbFindFn>(t);
            ++installed;
        }
    }
    g_scriptReaderInstalled = installed > 0;
    Log(LogLevel::Info, "script_reader", "%d hooks installed (traits=%s, static_mods=%s)%s", installed,
        g_origTraitFind ? "on" : "n/a", g_origStaticModFind ? "on" : "n/a",
        g_scriptReaderVerify ? "; verifying against engine" : "");
}

#ifdef SEF_DEV_STATS
void LogScriptReaderStats() {
    if (!g_scriptReaderInstalled)
        return;
    Log(LogLevel::Stats, "script_reader",
        "args_calls=%llu args_places=%llu replace_calls=%llu replace_places=%llu "
        "trait_hits=%llu trait_misses=%llu static_hits=%llu static_misses=%llu",
        g_procArgsCalls.load(), g_procArgsPlaces.load(), g_repAllCalls.load(), g_repAllPlaces.load(),
        g_traitIndex.hits.load(), g_traitIndex.misses.load(), g_staticModIndex.hits.load(),
        g_staticModIndex.misses.load());
}
#endif
