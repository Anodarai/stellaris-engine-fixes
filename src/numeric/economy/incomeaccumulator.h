// Wide economic accumulation with an explicit lifetime: one complete, joined budget pass.
// The owner registers already-sized persistent tables before dispatching workers and clears
// the registry only after all workers/reducers have returned. Nothing is retained by address
// between passes, so allocator reuse, table moves and country/category resizing cannot alias.
//
// The native entry is the value while it is not saturated (INT64_MAX or INT64_MIN): an operation
// whose result fits and is not saturated is one compare-exchange on the native word, exactly what
// the game's `lock xadd` does (the add sites run that in machine code, incomeproducers::FastAdd).
// Only a value beyond int64 needs more: it is kept in `wide`, under `slow`, while the native entry
// holds its clamp. Invariant whenever `slow` is free: an address has a `wide` entry only if its
// native entry is saturated. So a saturated entry is read under `slow`, any other is read as is.
//
// The month start's budget pass makes about 59 million additions on a 2450 save. A wide cell
// and a striped SRWLOCK per entry, behind a stub that saved every register, made it 0.4-0.5 s
// slower than the game's; contention was not the cost (4 retries in 59 million).
#pragma once
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <stdexcept>
#include <unordered_map>
#include <vector>
#include "../numericmath.h"
namespace incomeaccumulator {
struct Range {
    int64_t* data;
    size_t count;
};
class Pass {
    struct Region {
        uintptr_t begin, end;
    };
    std::vector<Region> regions;
    std::atomic<bool> active{false};
    inline static std::atomic<uint64_t> nextGeneration{0};
    uint64_t generation = 0; // Published with active, immutable while workers run.
    struct Cached {
        const Pass* owner = nullptr;
        uint64_t generation = 0;
        const Region* region = nullptr;
    };
    inline static thread_local Cached cache;
    SRWLOCK slow = SRWLOCK_INIT;
    std::unordered_map<int64_t*, numeric::Sum> wide; // values beyond int64, under `slow`

  public:
    // Statistics, counted in a dev build only (SEF_DEV_STATS): one cache line per thread slot, so
    // counting adds no contention of its own.
#pragma warning(push)
#pragma warning(disable : 4324) // padded to its alignment on purpose
    struct alignas(64) Slot {
        std::atomic<uint64_t> calls{0}, locked{0}, retries{0}, tableSearches{0};
    };
#pragma warning(pop)
#ifdef SEF_DEV_STATS
    inline static Slot slots[64];
#endif

  private:
    static void Count([[maybe_unused]] std::atomic<uint64_t> Slot::*field) {
#ifdef SEF_DEV_STATS
        (slots[(GetCurrentThreadId() >> 2) % 64].*field).fetch_add(1, std::memory_order_relaxed);
#endif
    }
    struct Guard {
        SRWLOCK* lock;
        explicit Guard(SRWLOCK* p) : lock(p) { AcquireSRWLockExclusive(lock); }
        ~Guard() { ReleaseSRWLockExclusive(lock); }
    };
    static bool Saturated(int64_t v) { return v == INT64_MAX || v == INT64_MIN; }
    static int64_t Load(int64_t* address) { return *reinterpret_cast<volatile int64_t*>(address); }
    static bool Exchange(int64_t* address, int64_t& seen, int64_t value) {
        const int64_t was = InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(address), value, seen);
        if (was == seen)
            return true;
        seen = was;
        Count(&Slot::retries);
        return false;
    }
    // a + b and a - b in two's complement; true if the exact result does not fit.
    static bool AddOverflows(int64_t a, int64_t b, int64_t& out) {
        out = static_cast<int64_t>(static_cast<uint64_t>(a) + static_cast<uint64_t>(b));
        return ((a ^ out) & (b ^ out)) < 0;
    }
    static bool SubOverflows(int64_t a, int64_t b, int64_t& out) {
        out = static_cast<int64_t>(static_cast<uint64_t>(a) - static_cast<uint64_t>(b));
        return ((a ^ b) & (a ^ out)) < 0;
    }
    static numeric::Sum Wide(int64_t v) {
        numeric::Sum s;
        s.Add(v);
        return s;
    }
    // Under `slow`: the exact value of an entry whose native word is `seen`.
    numeric::Sum Current(int64_t* address, int64_t seen) const {
        if (Saturated(seen)) {
            auto it = wide.find(address);
            if (it != wide.end())
                return it->second;
        }
        return Wide(seen);
    }
    // Under `slow`: replaces the value of `address`, whose native word was `seen`, by `next`.
    // Fails (with `seen` updated) when a lock-free operation changed the native word first, which
    // it does only to an unsaturated word, so the entry then has no wide value.
    bool Store(int64_t* address, int64_t& seen, const numeric::Sum& next) {
        const int64_t clamped = next.Clamp();
        if (Saturated(clamped))
            wide[address] = next;
        else
            wide.erase(address);
        if (Exchange(address, seen, clamped))
            return true;
        wide.erase(address);
        return false;
    }
    bool Find(int64_t* address) {
        if (!active.load(std::memory_order_acquire))
            return false;
        uintptr_t at = reinterpret_cast<uintptr_t>(address);
        if (at % 8)
            return false;
        Count(&Slot::calls);
        if (cache.owner == this && cache.generation == generation && cache.region && at >= cache.region->begin &&
            at < cache.region->end)
            return true;
        Count(&Slot::tableSearches);
        auto it = std::upper_bound(regions.begin(), regions.end(), at,
                                   [](uintptr_t a, const Region& b) { return a < b.begin; });
        if (it == regions.begin())
            return false;
        --it;
        if (at >= it->end)
            return false;
        cache = {this, generation, &*it};
        return true;
    }

  public:
    bool Active() const { return active.load(std::memory_order_acquire); }
    size_t Tables() const { return regions.size(); }
    void Begin(const std::vector<Range>& ranges) {
        if (active.load())
            throw std::runtime_error("nested economic pass");
        std::vector<Region> next;
        for (const auto& range : ranges) {
            if (!range.count)
                continue;
            uintptr_t begin = reinterpret_cast<uintptr_t>(range.data);
            if (!begin || begin % 8 || range.count > (UINTPTR_MAX - begin) / 8)
                throw std::runtime_error("invalid economic table range");
            next.push_back({begin, begin + range.count * 8});
        }
        std::sort(next.begin(), next.end(), [](const Region& a, const Region& b) { return a.begin < b.begin; });
        for (size_t i = 1; i < next.size(); ++i)
            if (next[i].begin < next[i - 1].end)
                throw std::runtime_error("overlapping economic tables");
        regions = std::move(next);
        wide.clear();
        generation = nextGeneration.fetch_add(1, std::memory_order_relaxed) + 1;
        active.store(true, std::memory_order_release);
    }
    // Caller must have joined every native worker before End; nonzero wide residuals are
    // reported so an incomplete drain is detectable instead of silently losing a carry.
    bool End() {
        active.store(false, std::memory_order_release);
        bool representable = true;
        for (const auto& [address, value] : wide)
            if (!value.Fits())
                representable = false;
        regions.clear();
        wide.clear();
        return representable;
    }
    // The add sites' slow path (and the whole operation for callers without the machine-code one).
    bool Add(int64_t* address, int64_t delta, int64_t& old) {
        if (!Find(address))
            return false;
        int64_t seen = Load(address);
        while (!Saturated(seen)) {
            int64_t sum;
            if (AddOverflows(seen, delta, sum))
                break;
            if (Exchange(address, seen, sum)) {
                old = seen;
                return true;
            }
        }
        Count(&Slot::locked);
        Guard guard(&slow);
        seen = Load(address);
        for (;;) {
            const auto before = Current(address, seen);
            auto next = before;
            next.Add(delta);
            if (Store(address, seen, next)) {
                old = before.Clamp();
                return true;
            }
        }
    }
    bool Set(int64_t* address, int64_t value) {
        if (!Find(address))
            return false;
        int64_t seen = Load(address);
        while (!Saturated(seen))
            if (Exchange(address, seen, value))
                return true;
        Count(&Slot::locked);
        Guard guard(&slow);
        seen = Load(address);
        while (!Store(address, seen, Wide(value))) {
        }
        return true;
    }
    bool Read(int64_t* address, numeric::Sum& value) {
        if (!Find(address))
            return false;
        const int64_t seen = Load(address);
        if (!Saturated(seen)) {
            value = Wide(seen);
            return true;
        }
        Count(&Slot::locked);
        Guard guard(&slow);
        value = Current(address, Load(address));
        return true;
    }
    bool Take(int64_t* address, numeric::Sum& value) {
        if (!Find(address))
            return false;
        int64_t seen = Load(address);
        while (!Saturated(seen)) {
            const int64_t was = seen;
            if (Exchange(address, seen, 0)) {
                value = Wide(was);
                return true;
            }
        }
        Count(&Slot::locked);
        Guard guard(&slow);
        seen = Load(address);
        for (;;) {
            const auto before = Current(address, seen);
            if (Store(address, seen, numeric::Sum{})) {
                value = before;
                return true;
            }
        }
    }
    // Subtracts `amount` if the value, clamped, is `expected`; `old` is the value it compared.
    bool CompareSubtract(int64_t* address, int64_t expected, int64_t amount, int64_t& old, bool& exchanged) {
        if (!Find(address))
            return false;
        int64_t seen = Load(address);
        while (!Saturated(seen)) {
            if (seen != expected) {
                old = seen;
                exchanged = false;
                return true;
            }
            int64_t difference;
            if (SubOverflows(seen, amount, difference))
                break;
            const int64_t was = seen;
            if (Exchange(address, seen, difference)) {
                old = was;
                exchanged = true;
                return true;
            }
        }
        Count(&Slot::locked);
        Guard guard(&slow);
        seen = Load(address);
        for (;;) {
            const auto before = Current(address, seen);
            old = before.Clamp();
            exchanged = old == expected;
            if (!exchanged)
                return true;
            auto next = before;
            next.Subtract(amount);
            if (Store(address, seen, next))
                return true;
        }
    }
};
} // namespace incomeaccumulator
