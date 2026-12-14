// boost::sort::spinsort (stable) by the key.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <boost/sort/spinsort/spinsort.hpp>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
struct record { uint32_t key, id; uint64_t a, b, c; };
int main() {
    uint32_t x = 2463534242u; uint64_t check = 0;
    for (int round = 0; round < 3; ++round) {
        std::vector<record> rs; rs.reserve(2000000);
        for (uint32_t i = 0; i < 2000000; ++i) { next(x); rs.push_back(record{x % 1000, i, x, 0, 0}); }
        boost::sort::spinsort(rs.begin(), rs.end(), [](const record& a, const record& b) { return a.key < b.key; });
        for (size_t i = 0; i < rs.size(); ++i) check = check * 31 + uint64_t(rs[i].id) * (i + 1);
    }
    std::printf("%llu\n", (unsigned long long)check);
}
