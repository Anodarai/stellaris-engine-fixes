#include <array>
#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>
#include "../src/numeric/economy/incomeaccumulator.h"
int failures = 0;
void Check(bool ok, const char* name) {
    if (!ok && ++failures <= 20)
        printf("FAIL %s\n", name);
}
int main() {
    incomeaccumulator::Pass pass;
    std::array<int64_t, 4> a{}, b{};
    int64_t old = 0;
    numeric::Sum sum;
    for (int round = 0; round < 40; ++round) {
        a = {INT64_MAX, INT64_MIN, 0, 17};
        b = {0, 0, 0, 0};
        pass.Begin({{b.data(), b.size()}, {a.data(), a.size()}});
        std::vector<std::thread> workers;
        for (int thread = 0; thread < 8; ++thread)
            workers.emplace_back([&, thread] {
                for (int i = 0; i < 10000; ++i) {
                    int64_t previous;
                    int64_t delta = (thread % 2 ? INT64_MAX : -INT64_MAX);
                    pass.Add(a.data(), delta, previous);
                    pass.Add(a.data() + 1, delta, previous);
                    pass.Add(b.data(), delta, previous);
                }
            });
        for (auto& worker : workers)
            worker.join();
        Check(a[0] == INT64_MAX && a[1] == INT64_MIN && b[0] == 0,
              "mixed-sign workers have order-independent exact cancellation");
        pass.Add(a.data(), 1, old);
        Check(old == INT64_MAX && a[0] == INT64_MAX, "published view saturates without losing carry");
        pass.Add(a.data(), -1, old);
        Check(a[0] == INT64_MAX, "carry cancels exactly");
        Check(pass.End(), "joined representable pass ends cleanly");
        Check(!pass.Add(a.data(), 1, old), "unregistered lifetime falls through");
    }
    a = {INT64_MAX, 0, 0, 0};
    pass.Begin({{a.data(), a.size()}});
    pass.Add(a.data(), INT64_MAX, old);
    Check(pass.Read(a.data(), sum) && sum.Clamp() == INT64_MAX, "wide read retains oversized sum");
    bool exchanged = false;
    pass.CompareSubtract(a.data(), INT64_MAX, INT64_MAX, old, exchanged);
    Check(exchanged && a[0] == INT64_MAX, "compare-subtract removes exact amount from wide total");
    pass.CompareSubtract(a.data(), 0, 1, old, exchanged);
    Check(!exchanged && old == INT64_MAX, "compare-subtract rejects stale expected value");
    pass.Add(a.data(), INT64_MAX, old);
    pass.Take(a.data(), sum);
    sum.Subtract(INT64_MAX);
    Check(sum.Clamp() == INT64_MAX && a[0] == 0, "drain transfers carry before destination narrowing");
    pass.Add(a.data(), INT64_MAX, old);
    pass.Set(a.data(), -19);
    Check(pass.End() && a[0] == -19, "explicit reset discards preceding carry");
    a[0] = INT64_MIN;
    pass.Begin({{a.data(), 1}});
    pass.Add(a.data(), -1, old);
    Check(!pass.End(), "undrained unrepresentable residual is reported");
    a[0] = 12;
    pass.Begin({{a.data(), 1}});
    pass.Add(a.data(), 3, old);
    Check(a[0] == 15 && pass.End(), "reused address begins from new contents");
    bool rejected = false;
    try {
        pass.Begin({{a.data(), 2}, {a.data() + 1, 2}});
    } catch (...) {
        rejected = true;
    }
    Check(rejected, "overlap rejected before publication");

    // Contention: 16 threads on the same few entries, as the month start's budget pass adds into
    // the same country totals. Each thread adds, drains or compare-subtracts; afterwards every
    // native entry must equal its wide value, clamped, and no amount may be lost or doubled.
    constexpr int kThreads = 16, kIterations = 20000;
    for (int round = 0; round < 10; ++round) {
        std::array<int64_t, 6> hot{0, 0, INT64_MAX - 5, INT64_MIN + 5, 0, 1000000};
        std::array<int64_t, 2> sink{0, 0};
        pass.Begin({{hot.data(), hot.size()}, {sink.data(), sink.size()}});
        std::atomic<int64_t> taken{0}, subtracted{0};
        std::vector<std::thread> workers;
        for (int thread = 0; thread < kThreads; ++thread)
            workers.emplace_back([&, thread] {
                int64_t previous;
                for (int i = 0; i < kIterations; ++i) {
                    pass.Add(hot.data(), (i % 3) - 1 + thread, previous);   // a plain hot total
                    pass.Add(hot.data() + 2, thread % 2 ? 3 : -3, previous); // around INT64_MAX
                    pass.Add(hot.data() + 3, thread % 2 ? -3 : 3, previous); // around INT64_MIN
                    pass.Add(hot.data() + 4, 7, previous);
                    if (thread == 0 && i % 64 == 0) {
                        numeric::Sum part;
                        pass.Take(hot.data() + 4, part);
                        taken += part.Clamp();
                    }
                    if (thread % 4 == 1) {
                        // The game's compare/subtract retry: expect the current value, subtract 1.
                        for (;;) {
                            numeric::Sum now;
                            pass.Read(hot.data() + 5, now);
                            int64_t seen;
                            bool done = false;
                            pass.CompareSubtract(hot.data() + 5, now.Clamp(), 1, seen, done);
                            if (done)
                                break;
                        }
                        subtracted += 1;
                    }
                    if (i % 1000 == 0)
                        pass.Set(sink.data() + (thread % 2), thread);
                }
            });
        for (auto& worker : workers)
            worker.join();
        int64_t expected0 = 0;
        for (int thread = 0; thread < kThreads; ++thread)
            for (int i = 0; i < kIterations; ++i)
                expected0 += (i % 3) - 1 + thread;
        Check(hot[0] == expected0, "contended adds are exact");
        Check(hot[2] == INT64_MAX - 5 && hot[3] == INT64_MIN + 5, "contended adds cancel exactly at the limits");
        Check(taken + hot[4] == int64_t(kThreads) * kIterations * 7, "concurrent drains lose and double nothing");
        Check(hot[5] == 1000000 - subtracted && subtracted == int64_t(kThreads / 4) * kIterations,
              "contended compare/subtract retries are exact");
        bool published = true;
        for (auto* table : {hot.data(), sink.data()})
            for (int i = 0; i < (table == sink.data() ? 2 : 6); ++i) {
                numeric::Sum wide;
                published &= pass.Read(table + i, wide) && wide.Clamp() == table[i];
            }
        Check(published, "every native entry ends as its wide value, clamped");
        Check(pass.End(), "contended pass ends representable");
    }
    printf(
        "income accumulator: 3.2 million mixed-sign worker iterations, drains, resets, CAS and address reuse; 16-thread contention; %d failures\n",
        failures);
    return failures ? 1 : 0;
}
