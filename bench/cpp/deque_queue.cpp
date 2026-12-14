// std::deque.
#include <cstdint>
#include <cstdio>
#include <deque>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    std::deque<uint32_t> q; uint32_t x = 2463534242u; uint64_t sum = 0;
    for (uint32_t i = 0; i < 30000000; ++i) {
        q.push_back(next(x));
        if (x % 3 != 0) { sum += q.front(); q.pop_front(); }
    }
    std::printf("%llu %zu\n", (unsigned long long)sum, q.size());
}
