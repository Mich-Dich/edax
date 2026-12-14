// boost::unordered_flat_map<uint64_t, uint64_t>.
#include <cstdint>
#include <cstdio>
#include <vector>
#include <boost/unordered/unordered_flat_map.hpp>
static inline uint64_t next64(uint64_t& x) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return x; }
int main() {
    const size_t window = 100000; boost::unordered_flat_map<uint64_t, uint64_t> m; std::vector<uint64_t> recent(window);
    uint64_t x = 88172645463325252ull, hits = 0;
    for (size_t i = 0; i < 5000000; ++i) {
        next64(x); size_t slot = i % window;
        if (i >= window) m.erase(recent[slot]);
        m[x] = i; recent[slot] = x;
        if (m.contains(recent[(i * 7) % window])) ++hits;
    }
    uint64_t sum = 0; for (auto& [k, v] : m) sum += v;
    std::printf("%zu %llu %llu\n", m.size(), (unsigned long long)hits, (unsigned long long)sum);
}
