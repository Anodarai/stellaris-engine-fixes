// [bugfixes] keep_job_limits_on_load: the arithmetic and the record of a save's job limits (no game
// access; joblimits_test). See re/job_limits_on_load.md.
//
// A colony's job of one type has a maximum (what buildings, planets and leaders offer) and two limits
// on how much of it may be worked: the player's and the colony automation's. When the maximum
// changes the game moves both limits with it (NextLimit). Loading a save refreshes the jobs twice,
// the first time without the governor's modifiers, so one unchanged maximum goes down and up again:
// 800/400 (limit 0) -> 400 (limit 0) -> 800 (limit 400), and work that was switched off is back on. This keeps
// each job's saved values and applies the same rule once, from the saved maximum to the present one.
#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace joblimits {

struct Values {
    int64_t maximum = 0;   // fixed point, 100000 = 1; below 0: no maximum
    int64_t manual = 0;    // the player's limit
    int64_t automated = 0; // the colony automation's
    bool operator==(const Values& o) const {
        return maximum == o.maximum && manual == o.manual && automated == o.automated;
    }
};

// What the game makes of a limit when the maximum goes from `from` to `to`.
inline int64_t NextLimit(int64_t limit, int64_t from, int64_t to) {
    if (from < to)
        return static_cast<int64_t>(static_cast<uint64_t>(limit) + static_cast<uint64_t>(to) - static_cast<uint64_t>(from));
    return to < limit ? to : limit;
}

// One transition from the values in the save to the present maximum.
inline Values FromSave(const Values& saved, const Values& now) {
    Values v = now;
    v.manual = NextLimit(saved.manual, saved.maximum, now.maximum);
    // Saves from before the automation's own limit hold a negative one, which the game fills in
    // while loading: leave that to it.
    if (saved.automated >= 0 || saved.maximum < 0)
        v.automated = NextLimit(saved.automated, saved.maximum, now.maximum);
    return v;
}

struct Job {
    uint8_t* object = nullptr;
    const void* type = nullptr;
    Values values;
};

// The limits in the save being loaded. By colony and job type, not by job: a job whose whole maximum
// comes from the governor is removed by the first refresh and made anew by the second.
class Record {
  public:
    void Clear() {
        colonies_.clear();
        jobs_ = 0;
    }
    bool Knows(uint32_t colony) const { return colonies_.count(colony) != 0; }
    void Remember(uint32_t colony, const std::vector<Job>& jobs) {
        auto& list = colonies_[colony];
        for (const Job& j : jobs)
            list.push_back({nullptr, j.type, j.values});
        jobs_ += jobs.size();
    }
    // False for a job the save doesn't have.
    bool Restore(uint32_t colony, const Job& job, Values& out) const {
        const auto it = colonies_.find(colony);
        if (it == colonies_.end())
            return false;
        for (const Job& j : it->second) {
            if (j.type == job.type) {
                out = FromSave(j.values, job.values);
                return true;
            }
        }
        return false;
    }
    size_t Colonies() const { return colonies_.size(); }
    size_t Jobs() const { return jobs_; }

  private:
    std::unordered_map<uint32_t, std::vector<Job>> colonies_;
    size_t jobs_ = 0;
};

} // namespace joblimits
