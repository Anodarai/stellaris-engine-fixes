// Role-ordered hook chain registry and two-phase commit pipeline.
// Keeps all registration and callback types C-ABI-friendly (plain structs, fixed-width integers,
// function pointers + void* userData) so external plugins can share the same registry later.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace hooks {

enum class Kind : uint8_t {
    Jump = 0,
    Vtable = 1,
    CallSite = 2,
    Import = 3,
    InlinePatch = 4,
};

enum class Role : int32_t {
    Probe = 100,   // timing, tracing, metrics (outermost)
    Filter = 200,  // caches, gating, short-circuits
    Around = 300,  // before/after wrappers, context flags
    Replace = 400, // algorithm replacements (innermost before original)
};

enum Flags : uint32_t {
    kFlagNone = 0,
    // Must end up at index 0 (outermost) after sorting, so _ReturnAddress() sees the game's caller.
    kFlagNeedsReturnAddress = 1u << 0,
    // Opt out of default Role::Replace exclusivity (both layers must carry this flag).
    kFlagAllowSharedReplace = 1u << 1,
    // Legacy hook that reads a direct trampoline/original and has no `outNext` slot.
    // Always sorted innermost (after all chainable layers); at most one per target.
    kFlagDirectOriginal = 1u << 2,
};

enum class Error : uint8_t {
    Ok = 0,
    InvalidArgs,
    ByteRangeConflict,
    StolenSizeMismatch,
    DuplicateReplace,
    DuplicateDirectOriginal,
    ReturnAddressNotOutermost,
    BackendInstallFailed,
    BackendSetHeadFailed,
};

inline const char* ErrorText(Error err) {
    switch (err) {
    case Error::Ok:
        return "ok";
    case Error::InvalidArgs:
        return "invalid hook arguments";
    case Error::ByteRangeConflict:
        return "byte range overlaps another patch or hook";
    case Error::StolenSizeMismatch:
        return "jump hook stolen byte count disagrees with existing hook";
    case Error::DuplicateReplace:
        return "multiple Role::Replace hooks on the same target";
    case Error::DuplicateDirectOriginal:
        return "multiple direct-original hooks on the same target";
    case Error::ReturnAddressNotOutermost:
        return "kFlagNeedsReturnAddress hook is not outermost in chain";
    case Error::BackendInstallFailed:
        return "backend failed to install target patch";
    case Error::BackendSetHeadFailed:
        return "backend failed to update chain head";
    }
    return "unknown error";
}

inline const char* KindText(Kind k) {
    switch (k) {
    case Kind::Jump:
        return "jump";
    case Kind::Vtable:
        return "vtable";
    case Kind::CallSite:
        return "call";
    case Kind::Import:
        return "import";
    case Kind::InlinePatch:
        return "inline";
    }
    return "unknown";
}

using CommitCallback = void (*)(bool ok, const char* reason, void* userData);

struct Request {
    Kind kind = Kind::Jump;
    uint8_t* target = nullptr;
    size_t size = 0; // Jump: stolen bytes (14..32); CallSite: 5; Vtable/Import: 8
    void* detour = nullptr;
    void** outNext = nullptr;
    const uint8_t* expected = nullptr;   // Vtable expected target (optional)
    void* prebuiltOriginal = nullptr;    // Optional pre-created trampoline (Jump)
    Role role = Role::Around;
    int32_t priority = 0;
    uint32_t flags = kFlagNone;
    const char* owner = nullptr;
    uint32_t groupId = 0;
};

struct Backend {
    void* (*installTarget)(Kind kind, uint8_t* target, size_t size, const uint8_t* expected, void* initialHead,
                           void* prebuiltOriginal, void** auxOut, void* ctx) = nullptr;
    bool (*setHead)(Kind kind, uint8_t* target, void* aux, void* newHead, void* ctx) = nullptr;
    bool (*removeTarget)(Kind kind, uint8_t* target, size_t size, void* original, void* aux, void* ctx) = nullptr;
    void (*log)(bool isError, const char* msg, void* ctx) = nullptr;
    void* ctx = nullptr;
};

class Registry {
  public:
    void SetBackend(Backend backend) { backend_ = backend; }

    void BeginBatch() { batching_ = true; }
    bool IsBatching() const { return batching_; }

    uint32_t BeginGroup(const char* owner, CommitCallback cb = nullptr, void* userData = nullptr) {
        const uint32_t id = nextGroupId_++;
        Group g;
        g.id = id;
        g.owner = owner ? owner : "";
        g.cb = cb;
        g.userData = userData;
        groups_.push_back(std::move(g));
        return id;
    }

    // Cancels all staged or live hooks belonging to `groupId`.
    void AbortGroup(uint32_t groupId) {
        if (groupId == 0)
            return;
        for (size_t ti = targets_.size(); ti > 0; --ti) {
            Target& t = targets_[ti - 1];
            bool changed = false;
            for (size_t li = t.layers.size(); li > 0; --li) {
                if (t.layers[li - 1].groupId == groupId) {
                    if (t.layers[li - 1].outNext)
                        *t.layers[li - 1].outNext = nullptr;
                    t.layers.erase(t.layers.begin() + static_cast<ptrdiff_t>(li - 1));
                    changed = true;
                }
            }
            if (!changed)
                continue;
            if (t.layers.empty()) {
                if (t.installed && backend_.removeTarget)
                    backend_.removeTarget(t.kind, t.target, t.size, t.original, t.aux, backend_.ctx);
                targets_.erase(targets_.begin() + static_cast<ptrdiff_t>(ti - 1));
            } else if (t.installed) {
                SortLayers(t.layers);
                RewireChain(t);
                if (backend_.setHead)
                    backend_.setHead(t.kind, t.target, t.aux, t.layers[0].detour, backend_.ctx);
            }
        }
        for (Group& g : groups_) {
            if (g.id == groupId)
                g.aborted = true;
        }
    }

    bool Add(const Request& req, Error* errorOut = nullptr) {
        auto fail = [&](Error e, const char* detail) {
            if (errorOut)
                *errorOut = e;
            LogMsg(true, req.owner, req.kind, req.target, detail);
            return false;
        };

        if (req.kind == Kind::InlinePatch)
            return fail(Error::InvalidArgs, "use RecordInlinePatch for inline patches");
        if (!req.target || !req.detour)
            return fail(Error::InvalidArgs, "null target or detour");
        if (!ValidSize(req.kind, req.size))
            return fail(Error::InvalidArgs, "invalid patch size");

        const uintptr_t begin = reinterpret_cast<uintptr_t>(req.target);
        const uintptr_t end = begin + req.size;

        // Inline patches are never chainable and must not overlap any hook target.
        for (const InlineRange& ir : inlinePatches_) {
            if (RangesOverlap(begin, end, ir.begin, ir.end)) {
                return fail(Error::ByteRangeConflict, "overlaps an inline patch");
            }
        }

        Target* existing = nullptr;
        for (Target& t : targets_) {
            const uintptr_t tBegin = reinterpret_cast<uintptr_t>(t.target);
            const uintptr_t tEnd = tBegin + t.size;
            if (t.kind == req.kind && t.target == req.target) {
                existing = &t;
                continue;
            }
            if (RangesOverlap(begin, end, tBegin, tEnd)) {
                return fail(Error::ByteRangeConflict, "overlaps another hook target");
            }
        }

        if (existing && req.kind == Kind::Jump && existing->size != req.size)
            return fail(Error::StolenSizeMismatch, "stolen byte count differs from existing hook");

        Layer layer;
        layer.detour = req.detour;
        layer.outNext = req.outNext;
        layer.expected = req.expected;
        layer.prebuiltOriginal = req.prebuiltOriginal;
        layer.role = req.role;
        layer.priority = req.priority;
        layer.flags = req.flags;
        layer.owner = req.owner ? req.owner : "";
        layer.groupId = req.groupId;
        layer.seq = nextSeq_++;

        std::vector<Layer> trial = existing ? existing->layers : std::vector<Layer>{};
        trial.push_back(layer);
        SortLayers(trial);

        Error chainErr = ValidateChain(trial);
        if (chainErr != Error::Ok)
            return fail(chainErr, ErrorText(chainErr));

        if (!existing) {
            Target t;
            t.kind = req.kind;
            t.target = req.target;
            t.size = req.size;
            t.layers = std::move(trial);
            targets_.push_back(std::move(t));
            existing = &targets_.back();
        } else {
            existing->layers = std::move(trial);
        }

        if (!batching_) {
            if (!CommitTarget(*existing, errorOut)) {
                // Undo the newly added layer on backend failure.
                for (size_t i = 0; i < existing->layers.size(); ++i) {
                    if (existing->layers[i].seq == layer.seq) {
                        existing->layers.erase(existing->layers.begin() + static_cast<ptrdiff_t>(i));
                        break;
                    }
                }
                if (existing->layers.empty()) {
                    for (size_t ti = 0; ti < targets_.size(); ++ti) {
                        if (&targets_[ti] == existing) {
                            targets_.erase(targets_.begin() + static_cast<ptrdiff_t>(ti));
                            break;
                        }
                    }
                } else if (existing->installed) {
                    RewireChain(*existing);
                }
                return false;
            }
        }

        if (errorOut)
            *errorOut = Error::Ok;
        return true;
    }

    bool Remove(Kind kind, uint8_t* target, void* detour) {
        for (size_t ti = 0; ti < targets_.size(); ++ti) {
            Target& t = targets_[ti];
            if (t.kind != kind || t.target != target)
                continue;
            bool removed = false;
            for (size_t li = 0; li < t.layers.size(); ++li) {
                if (t.layers[li].detour == detour) {
                    if (t.layers[li].outNext)
                        *t.layers[li].outNext = nullptr;
                    t.layers.erase(t.layers.begin() + static_cast<ptrdiff_t>(li));
                    removed = true;
                    break;
                }
            }
            if (!removed)
                return false;
            if (t.layers.empty()) {
                if (t.installed && backend_.removeTarget)
                    backend_.removeTarget(t.kind, t.target, t.size, t.original, t.aux, backend_.ctx);
                targets_.erase(targets_.begin() + static_cast<ptrdiff_t>(ti));
            } else if (t.installed) {
                SortLayers(t.layers);
                RewireChain(t);
                if (backend_.setHead)
                    backend_.setHead(t.kind, t.target, t.aux, t.layers[0].detour, backend_.ctx);
            }
            return true;
        }
        return false;
    }

    // Records an inline patch range `[at, at + size)`. Fails if it overlaps any registered hook target.
    // Overlapping an existing inline patch is allowed (e.g. a second write inside the same patch).
    bool RecordInlinePatch(const uint8_t* at, size_t size, const char* owner = nullptr) {
        if (!at || size == 0)
            return false;
        const uintptr_t begin = reinterpret_cast<uintptr_t>(at);
        const uintptr_t end = begin + size;
        for (const Target& t : targets_) {
            const uintptr_t tBegin = reinterpret_cast<uintptr_t>(t.target);
            const uintptr_t tEnd = tBegin + t.size;
            if (RangesOverlap(begin, end, tBegin, tEnd)) {
                LogMsg(true, owner, Kind::InlinePatch, at, "inline patch overlaps an existing hook target");
                return false;
            }
        }
        for (const InlineRange& r : inlinePatches_) {
            if (r.begin == begin && r.end == end)
                return true;
        }
        inlinePatches_.push_back({begin, end, owner ? owner : ""});
        return true;
    }

    void ForgetInlinePatch(const uint8_t* at, size_t size) {
        if (!at || size == 0)
            return;
        const uintptr_t begin = reinterpret_cast<uintptr_t>(at);
        const uintptr_t end = begin + size;
        for (size_t i = inlinePatches_.size(); i > 0; --i) {
            if (inlinePatches_[i - 1].begin >= begin && inlinePatches_[i - 1].end <= end)
                inlinePatches_.erase(inlinePatches_.begin() + static_cast<ptrdiff_t>(i - 1));
        }
    }

    bool CommitBatch() {
        bool allOk = true;
        std::vector<uint32_t> failedGroups;
        for (size_t ti = 0; ti < targets_.size(); ++ti) {
            Target& t = targets_[ti];
            if (t.installed || t.layers.empty())
                continue;
            SortLayers(t.layers);
            Error err = ValidateChain(t.layers);
            if (err != Error::Ok) {
                allOk = false;
                LogMsg(true, t.layers[0].owner.c_str(), t.kind, t.target, ErrorText(err));
                for (const Layer& l : t.layers) {
                    if (l.groupId)
                        failedGroups.push_back(l.groupId);
                }
                continue;
            }
            Error commitErr = Error::Ok;
            if (!CommitTarget(t, &commitErr)) {
                allOk = false;
                for (const Layer& l : t.layers) {
                    if (l.groupId)
                        failedGroups.push_back(l.groupId);
                }
            }
        }
        // Roll back any transactional group whose member failed during commit.
        for (uint32_t gid : failedGroups) {
            AbortGroup(gid);
        }
        for (size_t ti = targets_.size(); ti > 0; --ti) {
            if (!targets_[ti - 1].installed) {
                for (Layer& l : targets_[ti - 1].layers) {
                    if (l.outNext)
                        *l.outNext = nullptr;
                }
                targets_.erase(targets_.begin() + static_cast<ptrdiff_t>(ti - 1));
            }
        }
        for (Group& g : groups_) {
            if (g.notified)
                continue;
            g.notified = true;
            if (g.cb) {
                const bool failed = std::find(failedGroups.begin(), failedGroups.end(), g.id) != failedGroups.end();
                g.cb(!g.aborted && !failed, g.aborted || failed ? "group aborted or commit failed" : nullptr,
                     g.userData);
            }
        }
        batching_ = false;
        return allOk;
    }

    // Drops tracked entries in `[begin, end)` without touching memory (for freed test image copies).
    void ForgetRange(const uint8_t* begin, const uint8_t* end) {
        const uintptr_t lo = reinterpret_cast<uintptr_t>(begin);
        const uintptr_t hi = reinterpret_cast<uintptr_t>(end);
        for (size_t i = targets_.size(); i > 0; --i) {
            const uintptr_t p = reinterpret_cast<uintptr_t>(targets_[i - 1].target);
            if (p >= lo && p < hi)
                targets_.erase(targets_.begin() + static_cast<ptrdiff_t>(i - 1));
        }
        for (size_t i = inlinePatches_.size(); i > 0; --i) {
            if (inlinePatches_[i - 1].begin >= lo && inlinePatches_[i - 1].end <= hi)
                inlinePatches_.erase(inlinePatches_.begin() + static_cast<ptrdiff_t>(i - 1));
        }
    }

    void Reset() {
        targets_.clear();
        inlinePatches_.clear();
        groups_.clear();
        batching_ = false;
        nextSeq_ = 1;
        nextGroupId_ = 1;
    }

    size_t TargetCount() const { return targets_.size(); }
    size_t LayerCount() const {
        size_t total = 0;
        for (const Target& t : targets_)
            total += t.layers.size();
        return total;
    }
    size_t ChainLength(const uint8_t* target) const {
        for (const Target& t : targets_) {
            if (t.target == target)
                return t.layers.size();
        }
        return 0;
    }

  private:
    struct Layer {
        void* detour = nullptr;
        void** outNext = nullptr;
        const uint8_t* expected = nullptr;
        void* prebuiltOriginal = nullptr;
        Role role = Role::Around;
        int32_t priority = 0;
        uint32_t flags = kFlagNone;
        std::string owner;
        uint32_t groupId = 0;
        uint64_t seq = 0;
    };

    struct Target {
        Kind kind = Kind::Jump;
        uint8_t* target = nullptr;
        size_t size = 0;
        std::vector<Layer> layers;
        bool installed = false;
        void* original = nullptr;
        void* aux = nullptr;
    };

    struct InlineRange {
        uintptr_t begin = 0;
        uintptr_t end = 0;
        std::string owner;
    };

    struct Group {
        uint32_t id = 0;
        std::string owner;
        CommitCallback cb = nullptr;
        void* userData = nullptr;
        bool aborted = false;
        bool notified = false;
    };

    static bool RangesOverlap(uintptr_t a0, uintptr_t a1, uintptr_t b0, uintptr_t b1) {
        return a0 < b1 && b0 < a1;
    }

    static bool ValidSize(Kind k, size_t size) {
        switch (k) {
        case Kind::Jump:
            return size >= 14 && size <= 32;
        case Kind::CallSite:
            return size == 5;
        case Kind::Vtable:
        case Kind::Import:
            return size == sizeof(void*);
        case Kind::InlinePatch:
            return false;
        }
        return false;
    }

    static void SortLayers(std::vector<Layer>& layers) {
        std::sort(layers.begin(), layers.end(), [](const Layer& a, const Layer& b) {
            const bool aDirect = (a.flags & kFlagDirectOriginal) != 0;
            const bool bDirect = (b.flags & kFlagDirectOriginal) != 0;
            if (aDirect != bDirect)
                return !aDirect; // direct-original always innermost (last)
            const int32_t ra = static_cast<int32_t>(a.role);
            const int32_t rb = static_cast<int32_t>(b.role);
            if (ra != rb)
                return ra < rb;
            if (a.priority != b.priority)
                return a.priority < b.priority;
            return a.seq < b.seq;
        });
    }

    static Error ValidateChain(const std::vector<Layer>& sorted) {
        int directCount = 0;
        int replaceCount = 0;
        int unsharedReplaceCount = 0;
        for (size_t i = 0; i < sorted.size(); ++i) {
            const Layer& l = sorted[i];
            if (l.flags & kFlagDirectOriginal)
                ++directCount;
            if (l.role == Role::Replace) {
                ++replaceCount;
                if (!(l.flags & kFlagAllowSharedReplace))
                    ++unsharedReplaceCount;
            }
            if ((l.flags & kFlagNeedsReturnAddress) && i != 0)
                return Error::ReturnAddressNotOutermost;
        }
        if (directCount > 1)
            return Error::DuplicateDirectOriginal;
        if (replaceCount > 1 && unsharedReplaceCount > 0)
            return Error::DuplicateReplace;
        return Error::Ok;
    }

    void RewireChain(Target& t) {
        for (size_t i = 0; i < t.layers.size(); ++i) {
            void* nextPtr = (i + 1 < t.layers.size()) ? t.layers[i + 1].detour : t.original;
            if (t.layers[i].outNext)
                *t.layers[i].outNext = nextPtr;
        }
    }

    bool CommitTarget(Target& t, Error* errorOut) {
        if (!backend_.installTarget) {
            if (errorOut)
                *errorOut = Error::BackendInstallFailed;
            return false;
        }
        SortLayers(t.layers);
        void* head = t.layers[0].detour;
        if (!t.installed) {
            void* prebuilt = nullptr;
            const uint8_t* expected = nullptr;
            for (const Layer& l : t.layers) {
                if (l.prebuiltOriginal && !prebuilt)
                    prebuilt = l.prebuiltOriginal;
                if (l.expected && !expected)
                    expected = l.expected;
            }
            void* orig = backend_.installTarget(t.kind, t.target, t.size, expected, head, prebuilt, &t.aux,
                                                backend_.ctx);
            if (!orig) {
                if (errorOut)
                    *errorOut = Error::BackendInstallFailed;
                LogMsg(true, t.layers[0].owner.c_str(), t.kind, t.target, "backend install failed");
                return false;
            }
            t.original = orig;
            t.installed = true;
            RewireChain(t);
        } else {
            RewireChain(t);
            if (backend_.setHead && !backend_.setHead(t.kind, t.target, t.aux, head, backend_.ctx)) {
                if (errorOut)
                    *errorOut = Error::BackendSetHeadFailed;
                LogMsg(true, t.layers[0].owner.c_str(), t.kind, t.target, "backend setHead failed");
                return false;
            }
        }
        if (errorOut)
            *errorOut = Error::Ok;
        return true;
    }

    void LogMsg(bool isError, const char* owner, Kind kind, const uint8_t* target, const char* msg) const {
        if (!backend_.log)
            return;
        char buf[384];
        std::snprintf(buf, sizeof(buf), "%s %s at %p: %s", owner && *owner ? owner : "hook", KindText(kind),
                      static_cast<const void*>(target), msg ? msg : "");
        backend_.log(isError, buf, backend_.ctx);
    }

    Backend backend_{};
    std::vector<Target> targets_;
    std::vector<InlineRange> inlinePatches_;
    std::vector<Group> groups_;
    bool batching_ = false;
    uint64_t nextSeq_ = 1;
    uint32_t nextGroupId_ = 1;
};

} // namespace hooks
