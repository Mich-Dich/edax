// std::set_union and std::set_intersection into reused vectors.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static std::vector<uint32_t> sorted_numbers(uint32_t& x, uint32_t n, uint32_t range) {
    std::vector<uint32_t> v; v.reserve(n); for (uint32_t i = 0; i < n; ++i) v.push_back(next(x) % range); std::sort(v.begin(), v.end()); return v; }
int main() {
    uint32_t x = 2463534242u;
    auto a = sorted_numbers(x, 5000000, 20000000); auto b = sorted_numbers(x, 5000000, 20000000);
    std::vector<uint32_t> both, either; uint64_t check = 0;
    for (int round = 0; round < 4; ++round) {
        either.clear(); std::set_union(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(either));
        both.clear(); std::set_intersection(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(both));
        check += either.size() + both.size() + either[either.size() / 2] + both[both.size() / 2];
    }
    std::printf("%llu\n", (unsigned long long)check);
}
