// Boost.Lockfree's spsc_queue with 4096 places, both sides spinning.
#include <boost/lockfree/spsc_queue.hpp>
#include <cstdint>
#include <cstdio>
#include <immintrin.h>
#include <thread>
int main() {
    boost::lockfree::spsc_queue<uint64_t, boost::lockfree::capacity<4096>> q;
    std::thread producer([&] { for (uint64_t i = 0; i < 20000000; ++i) while (!q.push(i)) _mm_pause(); });
    uint64_t sum = 0, n = 0, v;
    while (n < 20000000) { if (q.pop(v)) { sum += v; ++n; } else _mm_pause(); }
    producer.join();
    std::printf("%llu\n", (unsigned long long)sum);
}
