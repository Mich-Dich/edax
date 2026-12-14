// std::lower_bound.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    std::vector<uint32_t> v; v.reserve(1000000); uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 1000000; ++i) v.push_back(next(x));
    std::sort(v.begin(), v.end());
    uint64_t sum = 0;
    for (uint32_t i = 0; i < 5000000; ++i) sum += std::lower_bound(v.begin(), v.end(), next(x)) - v.begin();
    std::printf("%llu\n", (unsigned long long)sum);
}
