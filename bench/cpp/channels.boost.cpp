// Boost.Lockfree's queue (fixed capacity 1024, lock-free): producers and the consumer spin with
// a yield instead of sleeping.
#include <boost/lockfree/queue.hpp>
#include <cstdint>
#include <cstdio>
#include <thread>
int main() {
    boost::lockfree::queue<uint64_t, boost::lockfree::capacity<1024>> q;
    std::thread a([&] { for (uint64_t i = 0; i < 2000000; ++i) while (!q.push(i)) std::this_thread::yield(); });
    std::thread b([&] { for (uint64_t i = 0; i < 2000000; ++i) while (!q.push(i * 2)) std::this_thread::yield(); });
    uint64_t sum = 0, v;
    for (int n = 0; n < 4000000; ++n) { while (!q.pop(v)) std::this_thread::yield(); sum += v; }
    a.join(); b.join();
    std::printf("%llu\n", (unsigned long long)sum);
}
