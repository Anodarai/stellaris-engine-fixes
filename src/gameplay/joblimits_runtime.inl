// [bugfixes] keep_job_limits_on_load=1: work the player switched off stays off when a save is loaded.
//
// Loading refreshes every colony's jobs twice (CColony::EnsurePopJobsAreUpToDate): first while the
// governors' modifiers are not in yet, then with them. The maximum of a job a governor adds to
// (soldiers from commander governors) drops and comes back, and the game's rule for a rising
// maximum adds the difference to the limits: soldiers set to 0 return, once per load
// (re/job_limits_on_load.md).
//
// Between CGameState::Load and the first frame or tick of the loaded game, this notes each
// colony's limits before its first refresh, and after every refresh, before pops are assigned,
// sets each limit to what one step from the saved maximum to the present one gives (joblimits.h).
// A maximum that really changed is treated as the game treats it. Nothing is written into saves.
//
// It changes who works after a load, so it is opt-in and, as a [gameplay] key, part of the
// multiplayer checksum.

joblimits::Locations g_jl;
joblimits::Record g_jlRecord;
using JlCreateFn = void(__fastcall*)(uint8_t* data);
JlCreateFn g_jlOrigCreate = nullptr;
bool g_jlOpen = false; // between a load and its first frame
bool g_jlOff = false;  // after a fault
unsigned g_jlRefreshes = 0, g_jlKept = 0;

constexpr int kJlMaxJobs = 1024;     // of one colony
constexpr int kJlMaxColonies = 100000;

uint8_t* JlResolve(uint8_t** global, uint32_t id, uint32_t idOffset) {
    uint8_t* db = *global;
    const uint32_t slot = id & 0xFFFFFF;
    if (!db || slot >= *reinterpret_cast<uint32_t*>(db + 0x20))
        return nullptr;
    uint8_t* object = *reinterpret_cast<uint8_t**>(*reinterpret_cast<uint8_t**>(db + 0x18) + 8 + slot * 16ull);
    return object && *reinterpret_cast<uint32_t*>(object + idOffset) == id ? object : nullptr;
}

// The colonies of a refresh; -1 on a fault.
int JlColoniesSeh(const uint8_t* data, const uint8_t** entries) {
    __try {
        *entries = *reinterpret_cast<const uint8_t* const*>(data + joblimits::kRangeData);
        const int n = *reinterpret_cast<const int32_t*>(data + joblimits::kRangeCount);
        return n < 0 || n > kJlMaxColonies || (n && !*entries) ? -1 : n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// The jobs of the colony in entry `i`; -1 on a fault.
int JlJobsSeh(const uint8_t* entries, int i, uint32_t* id, joblimits::Job* out) {
    __try {
        *id = *reinterpret_cast<const uint32_t*>(entries + i * static_cast<size_t>(joblimits::kRangeStride));
        uint8_t* colony = JlResolve(g_jl.colonyDb, *id, g_jl.colonyId);
        if (!colony)
            return 0;
        const auto* ids = *reinterpret_cast<const uint32_t* const*>(colony + g_jl.colonyJobs);
        const int count = *reinterpret_cast<const int32_t*>(colony + g_jl.colonyJobCount);
        if (count < 0 || count > kJlMaxJobs)
            return -1;
        int n = 0;
        for (int j = 0; j < count; ++j) {
            uint8_t* job = JlResolve(g_jl.jobDb, ids[j], g_jl.jobId);
            if (!job)
                continue;
            out[n].object = job;
            out[n].type = *reinterpret_cast<const void* const*>(job + g_jl.jobType);
            out[n].values = {*reinterpret_cast<const int64_t*>(job + g_jl.maximum),
                             *reinterpret_cast<const int64_t*>(job + g_jl.manual),
                             *reinterpret_cast<const int64_t*>(job + g_jl.automated)};
            ++n;
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool JlWriteSeh(uint8_t* job, const joblimits::Values& v) {
    __try {
        *reinterpret_cast<int64_t*>(job + g_jl.manual) = v.manual;
        *reinterpret_cast<int64_t*>(job + g_jl.automated) = v.automated;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void JlFault(const char* where) {
    g_jlOff = true;
    g_jlOpen = false;
    g_jlRecord.Clear();
    Log(LogLevel::Error, "job_limits", "fault %s; off: the game's limits from here on", where);
}

void __fastcall JlCreateHook(uint8_t* data) {
    if (!g_jlOpen) {
        g_jlOrigCreate(data);
        return;
    }
    static std::vector<joblimits::Job> buffer(kJlMaxJobs);
    const uint8_t* entries = nullptr;
    const int colonies = JlColoniesSeh(data, &entries);
    uint32_t id = 0;
    for (int i = 0; i < colonies; ++i) {
        const int n = JlJobsSeh(entries, i, &id, buffer.data());
        if (n < 0) {
            JlFault("reading a colony's jobs");
            break;
        }
        if (!g_jlRecord.Knows(id))
            g_jlRecord.Remember(id, {buffer.begin(), buffer.begin() + n});
    }
    if (colonies < 0)
        JlFault("reading the job refresh");
    g_jlOrigCreate(data);
    if (!g_jlOpen)
        return;
    ++g_jlRefreshes;
    for (int i = 0; i < colonies; ++i) {
        const int n = JlJobsSeh(entries, i, &id, buffer.data());
        if (n < 0) {
            JlFault("rereading a colony's jobs");
            return;
        }
        for (int j = 0; j < n; ++j) {
            const joblimits::Job& job = buffer[j];
            joblimits::Values v;
            if (!g_jlRecord.Restore(id, job, v) || v == job.values)
                continue;
            if (!JlWriteSeh(job.object, v)) {
                JlFault("setting a job's limits");
                return;
            }
            ++g_jlKept;
            Log(LogLevel::Debug, "job_limits", "colony %u: maximum %.2f, limit %.2f -> %.2f, automated %.2f -> %.2f",
                id, job.values.maximum / 1e5, job.values.manual / 1e5, v.manual / 1e5, job.values.automated / 1e5,
                v.automated / 1e5);
        }
    }
}

void JlLoadingCb(const char*, void*) {
    g_jlRecord.Clear();
    g_jlRefreshes = g_jlKept = 0;
    g_jlOpen = !g_jlOff;
}

void JlClose() {
    if (!g_jlOpen)
        return;
    g_jlOpen = false;
    Log(LogLevel::Info, "job_limits", "load: %u limits kept (%zu jobs of %zu colonies, %u refreshes)", g_jlKept,
        g_jlRecord.Jobs(), g_jlRecord.Colonies(), g_jlRefreshes);
    g_jlRecord.Clear();
}

void JlFrameCb(uint8_t*, void*) {
    JlClose();
}
void JlNewGameCb(uint8_t*, void*) {
    g_jlOpen = false;
    g_jlRecord.Clear();
}

bool g_jlOn = false; // installed: what the multiplayer checksum counts

void InstallJobLimits(HMODULE self, const locate::Image& img) {
    if (!BugFix(self, "keep_job_limits_on_load", "job_limits"))
        return;
    std::string error;
    if (!joblimits::Locate(img, g_jl, error)) {
        Log(LogLevel::Error, "job_limits", "%s; off", error.c_str());
        return;
    }
    if ((!SaveHubReady() && !InstallSaves(img)) || !TurnTickHubReady()) {
        Log(LogLevel::Error, "job_limits", "the load or tick hook is not in; off");
        return;
    }
    if (!RegisterCallHook("job_limits", g_jl.createCall, reinterpret_cast<void*>(&JlCreateHook),
                          reinterpret_cast<void**>(&g_jlOrigCreate), hooks::Role::Around)) {
        Log(LogLevel::Error, "job_limits", "could not redirect the call at +%llX; off", Rva(g_jl.createCall));
        return;
    }
    g_jlOn = true;
    g_hubs.SubscribeLoadSave("job_limits", &JlLoadingCb);
    g_hubs.SubscribeNewGame("job_limits", &JlNewGameCb);
    g_hubs.SubscribeFrame("job_limits", &JlFrameCb);
    g_hubs.SubscribeBeforeTurnTick("job_limits", &JlFrameCb);
    Log(LogLevel::Info, "job_limits",
        "on: call +%llX of CreateAndDestroyJobs +%llX; colony jobs +0x%X, job type +0x%X, maximum +0x%X, limits +0x%X +0x%X",
        Rva(g_jl.createCall), Rva(g_jl.create), g_jl.colonyJobs, g_jl.jobType, g_jl.maximum, g_jl.manual, g_jl.automated);
}
