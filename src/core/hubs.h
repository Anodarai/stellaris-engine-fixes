// Typed lifecycle hubs for shared game extension points (CheckTick, HandleTurnTick, RenderFrame,
// CGuiView::Reload, save/load lifecycle, console commands).
// All subscriber signatures use C-ABI-friendly POD types and plain function pointers + void* userData.
// Each subscriber invocation is isolated with SEH on Windows so a fault disables only that subscriber.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#ifdef _MSC_VER
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace hubs {

using FrameFn = void (*)(uint8_t* idler, void* userData);
using TurnTickFn = void (*)(uint8_t* state, void* userData);
using NewDayFn = void (*)(uint8_t* state, int32_t dateHours, void* userData);
using RenderFilterFn = bool (*)(void* userData); // returns false to skip rendering the frame
using RenderBeforeFn = void (*)(bool inTick, void* userData);
using RenderAfterFn = void (*)(bool inTick, int64_t qpcTicks, void* userData);
using GuiReloadFn = void (*)(uint8_t* view, bool reloaded, void* userData);
using NewGameFn = void (*)(uint8_t* state, void* userData);
using LoadSaveFn = void (*)(const char* savePath, void* userData);
using SaveStartedFn = void (*)(void* manager, void* userData);

struct ConsoleReply {
    void (*set)(void* ctx, const char* text, size_t len);
    void* ctx;
};

using ConsoleCmdFn = bool (*)(const char* arg, ConsoleReply reply, void* userData);
using FaultFn = void (*)(const char* hub, const char* owner, void* userData);

namespace detail {

inline bool CallFrame(FrameFn fn, uint8_t* idler, void* ud) {
#ifdef _MSC_VER
    __try {
        fn(idler, ud);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    fn(idler, ud);
    return true;
#endif
}

inline bool CallTurnTick(TurnTickFn fn, uint8_t* state, void* ud) {
#ifdef _MSC_VER
    __try {
        fn(state, ud);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    fn(state, ud);
    return true;
#endif
}

inline bool CallNewDay(NewDayFn fn, uint8_t* state, int32_t hours, void* ud) {
#ifdef _MSC_VER
    __try {
        fn(state, hours, ud);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    fn(state, hours, ud);
    return true;
#endif
}

inline bool CallRenderFilter(RenderFilterFn fn, void* ud, bool* allowOut) {
#ifdef _MSC_VER
    __try {
        *allowOut = fn(ud);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    *allowOut = fn(ud);
    return true;
#endif
}

inline bool CallRenderBefore(RenderBeforeFn fn, bool inTick, void* ud) {
#ifdef _MSC_VER
    __try {
        fn(inTick, ud);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    fn(inTick, ud);
    return true;
#endif
}

inline bool CallRenderAfter(RenderAfterFn fn, bool inTick, int64_t ticks, void* ud) {
#ifdef _MSC_VER
    __try {
        fn(inTick, ticks, ud);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    fn(inTick, ticks, ud);
    return true;
#endif
}

inline bool CallGuiReload(GuiReloadFn fn, uint8_t* view, bool reloaded, void* ud) {
#ifdef _MSC_VER
    __try {
        fn(view, reloaded, ud);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    fn(view, reloaded, ud);
    return true;
#endif
}

inline bool CallNewGame(NewGameFn fn, uint8_t* state, void* ud) {
#ifdef _MSC_VER
    __try {
        fn(state, ud);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    fn(state, ud);
    return true;
#endif
}

inline bool CallLoadSave(LoadSaveFn fn, const char* path, void* ud) {
#ifdef _MSC_VER
    __try {
        fn(path, ud);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    fn(path, ud);
    return true;
#endif
}

inline bool CallSaveStarted(SaveStartedFn fn, void* manager, void* ud) {
#ifdef _MSC_VER
    __try {
        fn(manager, ud);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    fn(manager, ud);
    return true;
#endif
}

inline bool CallConsoleCmd(ConsoleCmdFn fn, const char* arg, ConsoleReply reply, void* ud, bool* okOut) {
#ifdef _MSC_VER
    __try {
        *okOut = fn(arg, reply, ud);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    *okOut = fn(arg, reply, ud);
    return true;
#endif
}

inline bool AsciiEqIgnoreCase(const char* a, size_t aLen, const char* b, size_t bLen) {
    if (aLen != bLen)
        return false;
    for (size_t i = 0; i < aLen; ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    }
    return true;
}

} // namespace detail

struct ConsoleCommand {
    std::string name;
    std::string owner;
    ConsoleCmdFn fn = nullptr;
    void* userData = nullptr;
    bool allowWhenLocked = false;
    bool disabled = false;
};

class HubRegistry {
  public:
    void SetFaultHandler(FaultFn fn, void* userData = nullptr) {
        onFault_ = fn;
        onFaultUserData_ = userData;
    }

    bool SubscribeFrame(const char* owner, FrameFn fn, void* userData = nullptr, int32_t priority = 0) {
        return Add(frames_, owner, fn, userData, priority);
    }
    bool SubscribeBeforeTurnTick(const char* owner, TurnTickFn fn, void* userData = nullptr, int32_t priority = 0) {
        return Add(beforeTicks_, owner, fn, userData, priority);
    }
    bool SubscribeAfterTurnTick(const char* owner, TurnTickFn fn, void* userData = nullptr, int32_t priority = 0) {
        return Add(afterTicks_, owner, fn, userData, priority);
    }
    bool SubscribeAfterNewDay(const char* owner, NewDayFn fn, void* userData = nullptr, int32_t priority = 0) {
        return Add(afterNewDays_, owner, fn, userData, priority);
    }
    bool SubscribeRenderFilter(const char* owner, RenderFilterFn fn, void* userData = nullptr, int32_t priority = 0) {
        return Add(renderFilters_, owner, fn, userData, priority);
    }
    bool SubscribeRenderBefore(const char* owner, RenderBeforeFn fn, void* userData = nullptr, int32_t priority = 0) {
        return Add(renderBefore_, owner, fn, userData, priority);
    }
    bool SubscribeRenderAfter(const char* owner, RenderAfterFn fn, void* userData = nullptr, int32_t priority = 0) {
        return Add(renderAfter_, owner, fn, userData, priority);
    }
    bool SubscribeGuiReload(const char* owner, GuiReloadFn fn, void* userData = nullptr, int32_t priority = 0) {
        return Add(guiReloads_, owner, fn, userData, priority);
    }
    bool SubscribeNewGame(const char* owner, NewGameFn fn, void* userData = nullptr, int32_t priority = 0) {
        return Add(newGames_, owner, fn, userData, priority);
    }
    bool SubscribeLoadSave(const char* owner, LoadSaveFn fn, void* userData = nullptr, int32_t priority = 0) {
        return Add(loadSaves_, owner, fn, userData, priority);
    }
    bool SubscribeSaveStarted(const char* owner, SaveStartedFn fn, void* userData = nullptr, int32_t priority = 0) {
        return Add(saveStarted_, owner, fn, userData, priority);
    }

    bool RegisterConsoleCommand(const char* name, const char* owner, ConsoleCmdFn fn, void* userData = nullptr,
                                bool allowWhenLocked = false) {
        if (!name || !*name || !fn)
            return false;
        const size_t nameLen = std::strlen(name);
        for (const ConsoleCommand& c : consoleCommands_) {
            if (detail::AsciiEqIgnoreCase(c.name.data(), c.name.size(), name, nameLen))
                return false;
        }
        consoleCommands_.push_back(
            {std::string(name, nameLen), owner ? owner : "", fn, userData, allowWhenLocked, false});
        return true;
    }

    void Freeze() {
        SortAll();
        frozen_ = true;
    }

    void Reset() {
        frames_.clear();
        beforeTicks_.clear();
        afterTicks_.clear();
        afterNewDays_.clear();
        renderFilters_.clear();
        renderBefore_.clear();
        renderAfter_.clear();
        guiReloads_.clear();
        newGames_.clear();
        loadSaves_.clear();
        saveStarted_.clear();
        consoleCommands_.clear();
        frozen_ = false;
        nextSeq_ = 1;
    }

    bool HasFrame() const { return !frames_.empty(); }
    bool HasBeforeTurnTick() const { return !beforeTicks_.empty(); }
    bool HasAfterTurnTick() const { return !afterTicks_.empty(); }
    bool HasAfterNewDay() const { return !afterNewDays_.empty(); }
    bool HasRenderFilters() const { return !renderFilters_.empty(); }
    bool HasRenderObservers() const { return !renderBefore_.empty() || !renderAfter_.empty(); }
    bool HasGuiReload() const { return !guiReloads_.empty(); }
    bool HasConsoleCommands() const { return !consoleCommands_.empty(); }
    bool HasSaveListeners() const { return !newGames_.empty() || !loadSaves_.empty() || !saveStarted_.empty(); }

    void DispatchFrame(uint8_t* idler) {
        for (auto& e : frames_) {
            if (!e.disabled && !detail::CallFrame(e.fn, idler, e.userData))
                Disable("frame", e);
        }
    }

    void DispatchBeforeTurnTick(uint8_t* state) {
        for (auto& e : beforeTicks_) {
            if (!e.disabled && !detail::CallTurnTick(e.fn, state, e.userData))
                Disable("before_turn_tick", e);
        }
    }

    void DispatchAfterTurnTick(uint8_t* state) {
        for (auto& e : afterTicks_) {
            if (!e.disabled && !detail::CallTurnTick(e.fn, state, e.userData))
                Disable("after_turn_tick", e);
        }
    }

    void DispatchAfterNewDay(uint8_t* state, int32_t dateHours) {
        for (auto& e : afterNewDays_) {
            if (!e.disabled && !detail::CallNewDay(e.fn, state, dateHours, e.userData))
                Disable("after_new_day", e);
        }
    }

    bool ShouldRenderFrame() {
        for (auto& e : renderFilters_) {
            if (e.disabled)
                continue;
            bool allow = true;
            if (!detail::CallRenderFilter(e.fn, e.userData, &allow)) {
                Disable("render_filter", e);
                continue;
            }
            if (!allow)
                return false;
        }
        return true;
    }

    void DispatchRenderBefore(bool inTick) {
        for (auto& e : renderBefore_) {
            if (!e.disabled && !detail::CallRenderBefore(e.fn, inTick, e.userData))
                Disable("render_before", e);
        }
    }

    void DispatchRenderAfter(bool inTick, int64_t qpcTicks) {
        for (auto& e : renderAfter_) {
            if (!e.disabled && !detail::CallRenderAfter(e.fn, inTick, qpcTicks, e.userData))
                Disable("render_after", e);
        }
    }

    void DispatchGuiReload(uint8_t* view, bool reloaded) {
        for (auto& e : guiReloads_) {
            if (!e.disabled && !detail::CallGuiReload(e.fn, view, reloaded, e.userData))
                Disable("gui_reload", e);
        }
    }

    void DispatchNewGame(uint8_t* state) {
        for (auto& e : newGames_) {
            if (!e.disabled && !detail::CallNewGame(e.fn, state, e.userData))
                Disable("new_game", e);
        }
    }

    void DispatchLoadSave(const char* savePath) {
        for (auto& e : loadSaves_) {
            if (!e.disabled && !detail::CallLoadSave(e.fn, savePath, e.userData))
                Disable("load_save", e);
        }
    }

    void DispatchSaveStarted(void* manager) {
        for (auto& e : saveStarted_) {
            if (!e.disabled && !detail::CallSaveStarted(e.fn, manager, e.userData))
                Disable("save_started", e);
        }
    }

    ConsoleCommand* FindConsoleCommand(const char* name, size_t nameLen) {
        if (!name || nameLen == 0)
            return nullptr;
        for (ConsoleCommand& c : consoleCommands_) {
            if (!c.disabled && detail::AsciiEqIgnoreCase(c.name.data(), c.name.size(), name, nameLen))
                return &c;
        }
        return nullptr;
    }

    bool RunConsoleCommand(ConsoleCommand* cmd, const char* arg, ConsoleReply reply) {
        if (!cmd || cmd->disabled)
            return false;
        bool ok = false;
        if (!detail::CallConsoleCmd(cmd->fn, arg ? arg : "", reply, cmd->userData, &ok)) {
            cmd->disabled = true;
            if (onFault_)
                onFault_("console", cmd->owner.c_str(), onFaultUserData_);
            if (reply.set) {
                const char* msg = "command faulted and was disabled";
                reply.set(reply.ctx, msg, std::strlen(msg));
            }
            return false;
        }
        return ok;
    }

  private:
    template <typename Fn> struct Entry {
        std::string owner;
        Fn fn = nullptr;
        void* userData = nullptr;
        int32_t priority = 0;
        uint64_t seq = 0;
        bool disabled = false;
    };

    template <typename Fn>
    bool Add(std::vector<Entry<Fn>>& list, const char* owner, Fn fn, void* userData, int32_t priority) {
        if (frozen_ || !fn)
            return false;
        list.push_back({owner ? owner : "", fn, userData, priority, nextSeq_++, false});
        SortList(list); // keep immediate-mode tests priority-ordered too
        return true;
    }

    template <typename Fn> static void SortList(std::vector<Entry<Fn>>& list) {
        std::sort(list.begin(), list.end(), [](const Entry<Fn>& a, const Entry<Fn>& b) {
            if (a.priority != b.priority)
                return a.priority < b.priority;
            return a.seq < b.seq;
        });
    }

    void SortAll() {
        SortList(frames_);
        SortList(beforeTicks_);
        SortList(afterTicks_);
        SortList(afterNewDays_);
        SortList(renderFilters_);
        SortList(renderBefore_);
        SortList(renderAfter_);
        SortList(guiReloads_);
        SortList(newGames_);
        SortList(loadSaves_);
        SortList(saveStarted_);
    }

    template <typename EntryT> void Disable(const char* hub, EntryT& entry) {
        entry.disabled = true;
        if (onFault_)
            onFault_(hub, entry.owner.c_str(), onFaultUserData_);
    }

    std::vector<Entry<FrameFn>> frames_;
    std::vector<Entry<TurnTickFn>> beforeTicks_;
    std::vector<Entry<TurnTickFn>> afterTicks_;
    std::vector<Entry<NewDayFn>> afterNewDays_;
    std::vector<Entry<RenderFilterFn>> renderFilters_;
    std::vector<Entry<RenderBeforeFn>> renderBefore_;
    std::vector<Entry<RenderAfterFn>> renderAfter_;
    std::vector<Entry<GuiReloadFn>> guiReloads_;
    std::vector<Entry<NewGameFn>> newGames_;
    std::vector<Entry<LoadSaveFn>> loadSaves_;
    std::vector<Entry<SaveStartedFn>> saveStarted_;
    std::vector<ConsoleCommand> consoleCommands_;
    FaultFn onFault_ = nullptr;
    void* onFaultUserData_ = nullptr;
    bool frozen_ = false;
    uint64_t nextSeq_ = 1;
};

} // namespace hubs
