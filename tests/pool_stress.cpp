// Stress test for DFThreadPool: several host threads (like DaVinci Resolve rendering
// several frames at once) each run many tiny parallel jobs.  Tiny jobs make the
// window between "work is pending" and "work is gone" as wide as possible.
//   c++ -std=c++14 -O2 -pthread -I../ofx/src -I../dctl/DaviFilm pool_stress.cpp && ./a.out
#include <cstdio>
#include <stdexcept>

#include "df_fast.h"

int main() {
    const int callers = 8, rounds = 20000;
    std::atomic<long> total{0};
    std::atomic<int> bad{0};
    std::vector<std::thread> ts;
    for (int t = 0; t < callers; t++)
        ts.emplace_back([&, t] {
            for (int r = 0; r < rounds; r++) {
                const int n = 1 + (r + t) % 7;
                std::atomic<int> hits{0};
                dfParallel(n, [&](int) { hits++; });
                if (hits != n) bad++;
                total += hits;
            }
        });
    for (auto& t : ts) t.join();

    // an exception inside a worker reaches the caller (instead of killing the host)
    bool caught = false;
    try {
        dfParallel(1000, [](int i) { if (i == 500) throw std::runtime_error("x"); });
    } catch (const std::runtime_error&) { caught = true; }
    int after = 0;
    std::atomic<int> c{0};
    dfParallel(100, [&](int) { c++; });
    after = c;

    DFThreadPool::get().shutdown();
    std::printf("pool stress: %ld tasks, %d wrong counts, exception %s, pool %s after it\n",
                total.load(), bad.load(), caught ? "passed to caller" : "LOST", after == 100 ? "works" : "BROKEN");
    return (bad == 0 && caught && after == 100) ? 0 : 1;
}
