#pragma once
#include "starbasetemplates.h"
#include <cstddef>
#include <cstdint>

namespace starbasetemplates {
// Matches the game's stack CResourceTable layout (see CAddBuildableToQueueCommand::IsValid).
struct NativeResourceArray {
    int64_t* values = nullptr;
    int32_t capacity = 0;
    int32_t count = 0;
};
struct NativeResourceAllocator {
    const void* vtable = nullptr;
    int64_t* values = nullptr;
    int32_t capacity = 0;
    int32_t pad = 0;
};
struct NativeResourceTable {
    NativeResourceArray* array = nullptr;
    NativeResourceArray inlineArray;
    NativeResourceAllocator* allocator = nullptr;
    NativeResourceAllocator inlineAllocator;
    void Init(int64_t* buffer, int32_t count, const void* allocVtable) {
        inlineArray = {buffer, count, count};
        array = &inlineArray;
        inlineAllocator = {allocVtable, buffer, count, 0};
        allocator = &inlineAllocator;
    }
};
// Windows x64 ABI confirmed against native UI call sites. Posting consumes the
// heap command even on rejection; validation failures remain ours to destroy.
struct CommandApi {
    using Component = void* (*)(void*, uint32_t, void*, const void*, int);
    using Upgrade = void* (*)(void*, uint32_t, void*, const void*);
    using ValidWithCost = bool (*)(void*, NativeResourceTable*, void*);
    void* (*allocate)(size_t) = nullptr;
    Component module = nullptr, building = nullptr;
    Upgrade upgrade = nullptr;
    void (*post)(void*, bool) = nullptr;
    ValidWithCost validWithCost = nullptr;
    const void* tableAllocVtable = nullptr;
};
enum class Submission { Invalid, Valid, Posted };
// If `costOut` (length `costCount`) and `api.validWithCost` are provided, fills `costOut` with the
// order's exact resource costs (fixed-point, 1.0 = 100000) via IsValid(CResourceTable&, CString*).
inline Submission Submit(const CommandApi& api, uint32_t country, void* starbase, const Order& order,
                         const void* definition, bool post, int64_t* costOut = nullptr, int32_t costCount = 0) {
    if (!starbase || !definition || !api.allocate || !api.module || !api.building || !api.upgrade || !api.post ||
        order.slot > 255 || country == UINT32_MAX)
        return Submission::Invalid;
    auto* memory = api.allocate(0x30);
    if (!memory)
        return Submission::Invalid;
    void* command;
    if (order.kind == Kind::Upgrade)
        command = api.upgrade(memory, country, starbase, definition);
    else
        command = (order.kind == Kind::Module ? api.module : api.building)(memory, country, starbase, definition,
                                                                           static_cast<int>(order.slot));
    // Constructors initialize the full object or raise a native allocation exception.
    const auto* table = *reinterpret_cast<uintptr_t**>(command);
    auto destroy = reinterpret_cast<void* (*)(void*, unsigned)>(table[0]);
    bool ok = false;
    if (costOut && costCount > 0 && api.validWithCost) {
        for (int32_t i = 0; i < costCount; ++i)
            costOut[i] = 0;
        NativeResourceTable resTable;
        resTable.Init(costOut, costCount, api.tableAllocVtable);
        ok = api.validWithCost(command, &resTable, nullptr);
    } else {
        auto valid = reinterpret_cast<bool (*)(void*, void*)>(table[8]);
        ok = valid(command, nullptr);
    }
    if (!ok) {
        destroy(command, 1);
        return Submission::Invalid;
    }
    if (!post) {
        destroy(command, 1);
        return Submission::Valid;
    }
    api.post(command, false);
    return Submission::Posted; // Submission, not proof of execution. Reconcile on the command pass.
}
}
