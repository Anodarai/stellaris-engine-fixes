// Configured before the simulation starts. A verifier always returns the reference
// result. Only the first thread that finds a difference reports and disables the path.
#pragma once
#include <atomic>

namespace numeric {
struct FastPath {
    std::atomic<bool> enabled{true};
    void (*verify)(bool match) = nullptr;

    bool Active() const { return enabled.load(std::memory_order_relaxed); }

    void Compared(bool match) {
        if (match || enabled.exchange(false, std::memory_order_relaxed))
            verify(match);
    }
};
} // namespace numeric
