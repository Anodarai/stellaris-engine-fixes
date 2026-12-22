// Stream plain Boolean nodes directly into the enclosing evaluation. Never retain a game
// pointer between evaluations. In verification mode native Evaluate records a preorder trace
// with subtree boundaries, so replay can consume an opaque leaf without calling it twice.
#pragma once
#include <cstdint>
#include <cstddef>
#include <xmmintrin.h>

namespace triggerdispatch {
using Eval = bool(__fastcall*)(void*, void*);
enum class Kind { Opaque, And, Or, Nor, Scripted };

struct Targets {
    uint8_t* evaluate = nullptr;
    uint8_t* scopeOk = nullptr;
    uint8_t* noScope = nullptr;
    uint8_t* andFn = nullptr;
    uint8_t* orFn = nullptr;
    uint8_t* norFn = nullptr;
    uint8_t* scripted = nullptr;
    const volatile uint8_t* profiler = nullptr;
};

struct Node {
    Kind kind = Kind::Opaque;
    void** children = nullptr;
    int count = 0;
    bool expected = false;
    Eval eval = nullptr;
};

// The locator checks the instructions using every slot and field below. A context trigger
// shares ActualEvaluate with AND but overrides Evaluate. Never fold it into its parent.
// Fills the caller's node in place: returning the 32-byte Node by value made the caller copy
// it with 16-byte loads right after these narrower stores, a store-forwarding stall on every
// child (most samples of the dispatch in the 2300 ai_mix profile).
inline void InspectInto(const Targets& t, void* object, Node& node) {
    auto* p = static_cast<uint8_t*>(object);
    auto** vt = *reinterpret_cast<uint8_t***>(p);
    // Field by field: `node = Node{}` built a temporary and copied it with a 16-byte load,
    // the same stall again.
    node.kind = Kind::Opaque;
    node.children = nullptr;
    node.count = 0;
    node.expected = false;
    node.eval = reinterpret_cast<Eval>(vt[2]);
    if (vt[2] != t.evaluate)
        return;
    auto* actual = vt[3];
    if (actual != t.andFn && actual != t.orFn && actual != t.norFn && actual != t.scripted)
        return;
    if (vt[0x70 / 8] != t.noScope || vt[0xb8 / 8] != t.scopeOk)
        return;
    if (actual == t.scripted) {
        // Only the explicit Boolean comparison. Numeric comparisons have a different call path.
        if (p[0xe8] == 1 && p[0xe0] <= 1 && *reinterpret_cast<void**>(p + 0xd0)) {
            node.kind = Kind::Scripted;
            node.children = reinterpret_cast<void**>(p + 0xd0);
            node.count = 1;
            node.expected = p[0xe0] != 0;
        }
        return;
    }
    // An AND with local or inherited user data installs it on each child and cleans up after it.
    if (actual == t.andFn && (p[8] || *reinterpret_cast<void**>(p + 0x30)))
        return;
    node.count = *reinterpret_cast<int*>(p + 0x8c);
    node.children = *reinterpret_cast<void***>(p + 0x80);
    if (node.count >= 0 && (!node.count || node.children))
        node.kind = actual == t.andFn ? Kind::And : actual == t.orFn ? Kind::Or : Kind::Nor;
}

inline Node Inspect(const Targets& t, void* object) {
    Node node;
    InspectInto(t, object, node);
    return node;
}

struct Trace {
    struct Event {
        void* object;
        void* scope;
        int end;
        bool value;
    };
    static constexpr int limit = 512;
    Event events[limit];
    int size = 0;
    bool overflow = false;

    int Enter(void* object, void* scope) {
        if (size == limit) {
            overflow = true;
            return -1;
        }
        events[size] = {object, scope, 0, false};
        return size++;
    }
    void Leave(int index, bool value) {
        if (index >= 0) {
            events[index].end = size;
            events[index].value = value;
        }
    }
};

enum class Check { Match, Mismatch, Skipped };

// Reader handles guarded game memory access. No exception handler surrounds a leaf call:
// even a failing leaf must never be attempted twice. No allocation or TLS in the fast walk.
template <bool Verify, class Reader> struct Walk {
    Reader& reader;
    void* scope;
    const Trace* trace = nullptr;
    int cursor = 0;
    Check check = Check::Match;

    bool Run(const Node& node, int depth = 0) {
        for (int i = 0; i < node.count; ++i) {
            // The next sibling's object, while this child evaluates. A prefetch never faults.
            if (i + 1 < node.count)
                _mm_prefetch(static_cast<const char*>(node.children[i + 1]), _MM_HINT_T0);
            void* child = nullptr;
            Node next;
            reader.Child(node, i, child, next);
            const Trace::Event* event = nullptr;
            if constexpr (Verify) {
                // A custom Evaluate may never enter the base function being traced.
                if (!reader.IsBase(next)) {
                    check = Check::Skipped;
                    return false;
                }
                if (cursor >= trace->size || trace->events[cursor].object != child ||
                    trace->events[cursor].scope != scope) {
                    check = Check::Mismatch;
                    return false;
                }
                event = &trace->events[cursor++];
            }
            bool result;
            if (next.kind == Kind::Opaque || depth >= 24) {
                if constexpr (Verify) {
                    result = event->value;
                    cursor = event->end;
                } else {
                    result = next.eval(child, scope);
                }
            } else {
                result = Run(next, depth + 1);
                if constexpr (Verify) {
                    if (check != Check::Match)
                        return false;
                    if (result != event->value || cursor != event->end) {
                        check = Check::Mismatch;
                        return false;
                    }
                }
            }
            if (node.kind == Kind::Scripted)
                return result == node.expected;
            if (node.kind == Kind::And ? !result : result)
                return node.kind == Kind::Or;
        }
        return node.kind != Kind::Or;
    }
};

template <class Reader> Check Replay(Reader& reader, const Node& root, void* scope, const Trace& trace, bool native) {
    if (trace.overflow)
        return Check::Skipped;
    Walk<true, Reader> walk{reader, scope, &trace};
    bool result = walk.Run(root);
    if (walk.check != Check::Match)
        return walk.check;
    return result == native && walk.cursor == trace.size ? Check::Match : Check::Mismatch;
}
} // namespace triggerdispatch
