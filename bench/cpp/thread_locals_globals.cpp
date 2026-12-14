// thread_local and static variables in C++.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
struct counts { uint64_t a = 0, b = 1; };
thread_local counts mine; thread_local uint64_t calls = 0; static const uint64_t step = 3; static std::atomic<uint64_t> total{0};
[[gnu::noinline]] static void bump(uint64_t k) {
    calls += 1; mine.a += k * step; mine.b = mine.b * 31 + k;
    if (calls % 1000 == 0) total.fetch_add(1, std::memory_order_relaxed);
}
int main() {
    std::vector<std::thread> threads; std::vector<uint64_t> results(4);
    for (uint64_t t = 0; t < 4; ++t) threads.emplace_back([t, &results] { for (uint64_t i = 0; i < 60000000; ++i) bump(i ^ t); results[t] = mine.a ^ mine.b ^ calls; });
    uint64_t mixed = 0; for (uint64_t t = 0; t < 4; ++t) { threads[t].join(); mixed ^= results[t]; }
    std::printf("%llu %llu\n", (unsigned long long)mixed, (unsigned long long)total.load());
}
