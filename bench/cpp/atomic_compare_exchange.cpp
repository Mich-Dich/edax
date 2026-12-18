// std::atomic<uint64_t>: compare_exchange_weak loops and exchange from 4 threads.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
static std::atomic<uint64_t> counter{0}, slot{0};
int main() {
    std::vector<std::thread> workers; std::vector<uint64_t> held(4);
    for (uint64_t t = 0; t < 4; ++t) {
        workers.emplace_back([t, &held] {
            for (uint64_t i = 1; i <= 2000000; ++i) {
                uint64_t seen = counter.load(std::memory_order_relaxed);
                while (!counter.compare_exchange_weak(seen, seen + i, std::memory_order_release, std::memory_order_relaxed)) {}
            }
            uint64_t h = t + 1;
            for (uint64_t i = 0; i < 2000000; ++i) h = slot.exchange(h, std::memory_order_acq_rel);
            held[t] = h;
        });
    }
    uint64_t total = 0;
    for (size_t t = 0; t < 4; ++t) { workers[t].join(); total += held[t]; }
    std::printf("%llu %llu\n", (unsigned long long)counter.load(), (unsigned long long)(total + slot.load()));
}
