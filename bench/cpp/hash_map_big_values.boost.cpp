// boost::unordered_flat_map<uint64_t, a 128-byte record>.
#include <cstdint>
#include <cstdio>
#include <boost/unordered/unordered_flat_map.hpp>
static inline uint64_t next64(uint64_t& x) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return x; }
struct record { uint64_t fields[16]; };
int main() {
    boost::unordered_flat_map<uint64_t, record> m; uint64_t x = 88172645463325252ull;
    for (uint64_t i = 0; i < 500000; ++i) { next64(x); record r; for (int f = 0; f < 16; ++f) r.fields[f] = i * 16 + f; m[x % 1000000] = r; }
    uint64_t sum = 0, hits = 0;
    for (uint64_t i = 0; i < 4000000; ++i) { next64(x); auto it = m.find(x % 2000000); if (it != m.end()) { ++hits; sum += it->second.fields[i & 15]; } }
    std::printf("%zu %llu %llu\n", m.size(), (unsigned long long)hits, (unsigned long long)sum);
}
