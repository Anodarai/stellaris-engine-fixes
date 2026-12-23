// [bugfixes] keep_job_limits_on_load: where jobs are made and their limits moved.
//
// NPlanetJobs::UpdatePopJobs refreshes the jobs of a span of colonies: it gathers them into its
// static update data, calls CreateAndDestroyJobs(data) and then AssignPopsToJobs(data). The first
// removes jobs that no longer apply and, for the rest, computes the maximum and moves the limits
// (4.6.1 Steam 140c3e020; the hook is on UpdatePopJobs' call to it, 140c31460).
// Every pattern has one match in every Windows build 4.5.2-4.6.2, Steam and GOG.
#pragma once

#include <string>

#include "../core/locate.h"

namespace joblimits {

// UpdatePopJobs: mov rcx,rbx; call CreateAndDestroyJobs; mov rcx,rbx; call AssignPopsToJobs; movups xmm0,[r14]
constexpr char kCreateCall[] = "48 8B CB E8 ?? ?? ?? ?? 48 8B CB E8 ?? ?? ?? ?? 41 0F 10 06";

// CreateAndDestroyJobs, after its parallel part: cmp [r15+2Ch],0 (the number of colonies); jle;
// mov r12,r14; mov r13,r14; mov r8,[the colony database]
constexpr char kColonyLoop[] = "41 83 7F 2C 00 0F 8E ?? ?? ?? ?? 4D 8B E6 4D 8B EE 4C 8B 05 ?? ?? ?? ??";
// ... mov rax,[r15+20h] (12-byte entries, the colony's id first); mov r9d,[rax+r13]
constexpr char kColonyEntry[] = "49 8B 47 20 46 8B 0C 28 41 8B C1 25 FF FF FF 00";
// ... cmp [rbp+id],r9d
constexpr char kColonyId[] = "48 85 ED 74 ?? 44 39 4D ??";

// The capped jobs: mov rbx,[rsi] (the type); mov rdx,rbx; mov rcx,rbp; call AccessOrCreatePopJob; mov rdi,rax; mov r8,rbx
constexpr char kAccessCall[] = "48 8B 1E 48 8B D3 48 8B CD E8 ?? ?? ?? ?? 48 8B F8 4C 8B C3";
// ... CalcMaxWorkforce into [rsp+C0h]; mov rdx,[rdi+maximum]; if above: add [rdi+limit],rax; add [rdi+automated],rax
constexpr char kLimits[] =
    "49 81 C1 ?? ?? 00 00 4C 8B 00 48 8D 94 24 C0 00 00 00 48 8B CF E8 ?? ?? ?? ?? 48 8B 97 ?? ?? 00 00 "
    "48 8B 8C 24 C0 00 00 00 48 3B CA 7E 16 48 8B C1 48 2B C2 48 01 87 ?? ?? 00 00 48 01 87 ?? ?? 00 00";

// CColony::AccessPopJob: walks the colony's job ids (data +11, count +18), looks each up (database
// +36, id +) and compares its type.
constexpr char kAccessJob[] =
    "48 89 5C 24 08 4C 8B 41 ?? 48 8B DA 48 63 41 ?? 4C 8B 0D ?? ?? ?? ?? 4D 8D 1C 80 4D 3B C3 74 ?? "
    "4C 8B 15 ?? ?? ?? ?? 4D 85 D2";
constexpr char kJobId[] = "48 85 C0 74 ?? 39 50 ?? 74 ??";
constexpr char kJobType[] = "49 8B C1 48 39 58 ?? 74 ??";

constexpr uint32_t kRangeStride = 12;
constexpr uint32_t kRangeData = 0x20, kRangeCount = 0x2C; // in the update data; fixed by the patterns

struct Locations {
    uint8_t* createCall = nullptr; // UpdatePopJobs' call to CreateAndDestroyJobs (redirected)
    uint8_t* create = nullptr;
    uint8_t** colonyDb = nullptr;
    uint8_t** jobDb = nullptr;
    uint32_t colonyId = 0, colonyJobs = 0, colonyJobCount = 0; // 0x10, 0x38, 0x44
    uint32_t jobId = 0, jobType = 0;                           // 0x10, 0x18
    uint32_t maximum = 0, manual = 0, automated = 0;           // 0x100, 0x110, 0x118
};

inline bool Locate(const locate::Image& img, Locations& l, std::string& error) {
    using namespace locate;
    uint8_t* call = FindOne(img, "UpdatePopJobs' call to CreateAndDestroyJobs", kCreateCall, error);
    uint8_t* loop = call ? FindOne(img, "CreateAndDestroyJobs' colony loop", kColonyLoop, error) : nullptr;
    uint8_t* access = loop ? FindOne(img, "CreateAndDestroyJobs' job lookup", kAccessCall, error) : nullptr;
    uint8_t* limits = access ? FindOne(img, "CreateAndDestroyJobs' limits", kLimits, error) : nullptr;
    uint8_t* job = limits ? FindOne(img, "CColony::AccessPopJob", kAccessJob, error) : nullptr;
    if (!job)
        return false;
    uint8_t* entry = FindWithin(loop, 0x60, "the colony loop's entry", kColonyEntry, error);
    uint8_t* colonyId = entry ? FindWithin(entry, 0x40, "the colony's id", kColonyId, error) : nullptr;
    uint8_t* jobId = colonyId ? FindWithin(job, 0x70, "the job's id", kJobId, error) : nullptr;
    uint8_t* jobType = jobId ? FindWithin(job, 0x70, "the job's type", kJobType, error) : nullptr;
    if (!jobType)
        return false;
    l.createCall = call + 3;
    l.create = RelTarget(call + 4, call + 8);
    // One function: the loop, then the capped jobs' lookup and limits, all inside the call's target.
    if (loop < l.create || access < loop || access > loop + 0x400 || limits < access || limits > access + 0x100 ||
        FunctionStart(img, loop, true) != l.create) {
        error = "UpdatePopJobs calls something other than CreateAndDestroyJobs";
        return false;
    }
    // AccessOrCreatePopJob starts by calling AccessPopJob.
    uint8_t* accessOrCreate = RelTarget(access + 10, access + 14);
    uint8_t* inner = FindWithin(accessOrCreate, 0x20, "AccessOrCreatePopJob's lookup", "48 8B F2 48 8B F9 E8", error);
    if (!inner)
        return false;
    if (RelTarget(inner + 7, inner + 11) != job) {
        error = "AccessOrCreatePopJob looks jobs up some other way";
        return false;
    }
    l.colonyDb = reinterpret_cast<uint8_t**>(RelTarget(loop + 20, loop + 24));
    l.jobDb = reinterpret_cast<uint8_t**>(RelTarget(job + 35, job + 39));
    l.colonyId = colonyId[8];
    l.colonyJobs = job[8];
    l.colonyJobCount = job[15];
    l.jobId = jobId[7];
    l.jobType = jobType[6];
    l.maximum = static_cast<uint32_t>(Disp32(limits + 29));
    l.manual = static_cast<uint32_t>(Disp32(limits + 55));
    l.automated = static_cast<uint32_t>(Disp32(limits + 62));
    if (l.automated != l.manual + 8 || l.maximum >= l.manual || l.colonyJobCount != l.colonyJobs + 12) {
        error = "CPopJob's limits or the colony's job list: unexpected layout";
        return false;
    }
    return true;
}

} // namespace joblimits
