#include <cassert>
#include <cstdio>
#include <vector>
#include "../src/performance/triggerdispatch.h"

using namespace triggerdispatch;

static uint8_t methods[8];
static Targets targets{methods, methods + 1, methods + 2, methods + 3, methods + 4, methods + 5, methods + 6, nullptr};

// Stand-ins for just the fields the checked instructions access.
struct Fake {
    uint8_t** vt;
    uint8_t bytes[0xf0 - 8]{};
    uint8_t* slots[24]{};
    Fake(uint8_t* actual) : vt(slots) {
        slots[2] = targets.evaluate;
        slots[3] = actual;
        slots[14] = targets.noScope;
        slots[23] = targets.scopeOk;
    }
    template <class T> T& At(int offset) { return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(this) + offset); }
    void List(void** children, int count) {
        At<void**>(0x80) = children;
        At<int>(0x8c) = count;
    }
};

struct Reader {
    bool IsBase(Node n) const { return reinterpret_cast<uint8_t*>(n.eval) == targets.evaluate; }
    void Child(const Node& parent, int i, void*& child, Node& next) const {
        child = parent.children[i];
        InspectInto(targets, child, next);
    }
};
static std::vector<void*> calls;
static int context;
static bool __fastcall Leaf(void* obj, void* scope) {
    assert(scope == &context);
    calls.push_back(obj);
    return static_cast<Fake*>(obj)->At<bool>(0x40);
}

int main() {
    targets.evaluate = reinterpret_cast<uint8_t*>(&Leaf);
    Fake root(targets.andFn), any(targets.orFn), none(targets.norFn), script(targets.scripted);
    Fake a(methods + 7), b(methods + 7), c(methods + 7), d(methods + 7);
    void* children[]{&any, &script};
    void* orChildren[]{&a, &b};
    void* norChildren[]{&c, &d};
    root.List(children, 2);
    any.List(orChildren, 2);
    none.List(norChildren, 2);
    script.At<void*>(0xd0) = &none;
    script.At<uint8_t>(0xe8) = 1;
    Reader reader;
    auto run = [&](Fake& f) {
        calls.clear();
        Walk<false, Reader> walk{reader, &context};
        return walk.Run(Inspect(targets, &f));
    };
    for (int mask = 0; mask < 32; ++mask) {
        bool av = a.At<bool>(0x40) = (mask & 1) != 0;
        bool bv = b.At<bool>(0x40) = (mask & 2) != 0;
        bool cv = c.At<bool>(0x40) = (mask & 4) != 0;
        bool dv = d.At<bool>(0x40) = (mask & 8) != 0;
        bool yes = (mask & 16) != 0;
        script.At<uint8_t>(0xe0) = yes;
        bool want = (av || bv) && (!(cv || dv) == yes);
        assert(run(root) == want);
        std::vector<void*> order{&a};
        if (!av)
            order.push_back(&b);
        if (av || bv) {
            order.push_back(&c);
            if (!cv)
                order.push_back(&d);
        }
        assert(calls == order);

        Trace trace;
        auto event = [&](void* obj) { return trace.Enter(obj, &context); };
        auto leaf = [&](void* obj, bool value) { trace.Leave(event(obj), value); };
        int x = event(&any);
        leaf(&a, av);
        if (!av)
            leaf(&b, bv);
        trace.Leave(x, av || bv);
        if (av || bv) {
            x = event(&script);
            int y = event(&none);
            leaf(&c, cv);
            if (!cv)
                leaf(&d, dv);
            trace.Leave(y, !(cv || dv));
            trace.Leave(x, want);
        }
        Node r = Inspect(targets, &root);
        assert(Replay(reader, r, &context, trace, want) == Check::Match);
        assert(Replay(reader, r, &context, trace, !want) == Check::Mismatch);
        assert(Replay(reader, r, nullptr, trace, want) == Check::Mismatch);
        trace.events[1].object = &c;
        assert(Replay(reader, r, &context, trace, want) == Check::Mismatch);
        trace.events[1].object = &a;
        ++trace.events[0].end;
        assert(Replay(reader, r, &context, trace, want) == Check::Mismatch);
        assert(calls == order); // no leaf was executed by replay
    }
    Trace full;
    for (int i = 0; i <= Trace::limit; ++i)
        full.Enter(&root, &context);
    assert(Replay(reader, Inspect(targets, &root), &context, full, true) == Check::Skipped);
    // Unknown virtual Evaluate calls can change scope. Do not claim to verify an
    // unobservable call, or skip it when it is reached in the fast walk.
    Trace empty;
    any.slots[2] = methods + 7;
    assert(Replay(reader, Inspect(targets, &root), &context, empty, true) == Check::Skipped);
    any.slots[2] = targets.evaluate;
    // Nested AND with a repeated leaf. A false first result must skip both later visits.
    Fake nested(targets.andFn);
    void* inner[]{&a, &b};
    void* outer[]{&nested, &a};
    nested.List(inner, 2);
    root.List(outer, 2);
    a.At<bool>(0x40) = false;
    assert(!run(root) && calls == std::vector<void*>{&a});
    a.At<bool>(0x40) = true;
    b.At<bool>(0x40) = true;
    assert(run(root) && calls == std::vector<void*>({&a, &b, &a}));
    // At the depth bound the entire remaining child goes through its native evaluator.
    calls.clear();
    Walk<false, Reader> limited{reader, &context};
    nested.At<bool>(0x40) = false;
    assert(!limited.Run(Inspect(targets, &root), 24) && calls == std::vector<void*>{&nested});
    root.slots[2] = methods + 7;
    assert(Inspect(targets, &root).kind == Kind::Opaque);
    root.slots[2] = targets.evaluate;
    root.At<uint8_t>(8) = 1;
    assert(Inspect(targets, &root).kind == Kind::Opaque);
    root.At<uint8_t>(8) = 0;
    root.At<void*>(0x30) = &a;
    assert(Inspect(targets, &root).kind == Kind::Opaque);
    root.At<void*>(0x30) = nullptr;
    any.slots[14] = methods + 7;
    assert(Inspect(targets, &any).kind == Kind::Opaque);
    script.At<uint8_t>(0xe8) = 0;
    assert(Inspect(targets, &script).kind == Kind::Opaque);
    script.At<uint8_t>(0xe8) = 1;
    script.At<void*>(0xd0) = nullptr;
    assert(Inspect(targets, &script).kind == Kind::Opaque);
    any.slots[14] = targets.noScope;
    root.List(nullptr, 0);
    any.List(nullptr, 0);
    none.List(nullptr, 0);
    assert(run(root) && !run(any) && run(none));
    puts("triggerdispatch_test: passed");
}
