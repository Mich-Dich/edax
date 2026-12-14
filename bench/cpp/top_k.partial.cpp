// std::partial_sort for the 100 largest.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    uint32_t x = 2463534242u; uint64_t check = 0;
    for (int round = 0; round < 5; ++round) {
        std::vector<uint32_t> v; v.reserve(10000000);
        for (uint32_t i = 0; i < 10000000; ++i) v.push_back(next(x));
        std::partial_sort(v.begin(), v.begin() + 100, v.end(), std::greater<uint32_t>());
        v.resize(100); std::sort(v.begin(), v.end());
        for (size_t i = 0; i < 100; ++i) check = check * 31 + v[i];
    }
    std::printf("%llu\n", (unsigned long long)check);
}
