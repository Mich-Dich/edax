// boost::lockfree::queue of 1024, both sides spinning.
#include <atomic>
#include <boost/lockfree/queue.hpp>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
int main() {
    boost::lockfree::queue<uint64_t, boost::lockfree::capacity<1024>> q; std::atomic<int> running{3};
    std::vector<std::thread> producers, consumers; std::vector<uint64_t> sums(3);
    for (uint64_t p = 0; p < 3; ++p) producers.emplace_back([&, p] { for (uint64_t i = 0; i < 2000000; ++i) while (!q.push(i * 3 + p)) std::this_thread::yield(); --running; });
    for (int c = 0; c < 3; ++c) consumers.emplace_back([&, c] { uint64_t v, s = 0;
        while (true) { if (q.pop(v)) s += v; else if (running.load() == 0) { while (q.pop(v)) s += v; break; } else std::this_thread::yield(); } sums[c] = s; });
    for (auto& t : producers) t.join(); for (auto& t : consumers) t.join();
    std::printf("%llu\n", (unsigned long long)(sums[0] + sums[1] + sums[2]));
}
