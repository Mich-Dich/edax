// std::atomic: one shared, then one per thread with alignas(64).
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
struct alignas(64) padded { std::atomic<uint64_t> v{0}; };
int main() {
    std::atomic<uint64_t> shared{0}; std::vector<std::thread> ts;
    for (int t = 0; t < 4; ++t) ts.emplace_back([&] { for (uint32_t i = 0; i < 5000000; ++i) shared.fetch_add(1, std::memory_order_relaxed); });
    for (auto& t : ts) t.join(); ts.clear();
    padded own[4];
    for (int t = 0; t < 4; ++t) ts.emplace_back([&own, t] { for (uint32_t i = 0; i < 5000000; ++i) own[t].v.fetch_add(1, std::memory_order_relaxed); });
    for (auto& t : ts) t.join();
    uint64_t sum = 0; for (auto& o : own) sum += o.v.load();
    std::printf("%llu %llu\n", (unsigned long long)shared.load(), (unsigned long long)sum);
}
