// __gnu_parallel::sort (libstdc++'s parallel mode, OpenMP).
#include <cstdint>
#include <cstdio>
#include <parallel/algorithm>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    uint32_t x = 2463534242u; uint64_t check = 0;
    for (int round = 0; round < 3; ++round) {
        std::vector<uint32_t> v; v.reserve(20000000); for (uint32_t i = 0; i < 20000000; ++i) v.push_back(next(x));
        __gnu_parallel::sort(v.begin(), v.end());
        for (size_t i = 1; i < v.size(); ++i) if (v[i - 1] > v[i]) { std::puts("not sorted"); return 1; }
        check += uint64_t(v[0]) + v[v.size() / 2] + v[v.size() - 1];
    }
    std::printf("%llu\n", (unsigned long long)check);
}
