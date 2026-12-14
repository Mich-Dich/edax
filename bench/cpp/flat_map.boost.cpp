// boost::container::flat_map<uint32_t, uint32_t>.
#include <boost/container/flat_map.hpp>
#include <cstdint>
#include <cstdio>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    boost::container::flat_map<uint32_t, uint32_t> m; uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 30000; ++i) m[next(x) % 100000] = i;
    uint64_t hits = 0, sum = 0;
    for (uint32_t i = 0; i < 10000000; ++i) { auto it = m.find(next(x) % 200000); if (it != m.end()) { ++hits; sum += it->second; } }
    std::printf("%zu %llu %llu\n", m.size(), (unsigned long long)hits, (unsigned long long)sum);
}
