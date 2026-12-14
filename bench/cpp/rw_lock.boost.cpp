// std::shared_mutex around a boost::unordered_flat_map (the table is not what is measured).
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <boost/unordered/unordered_flat_map.hpp>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    boost::unordered_flat_map<uint32_t, uint32_t> table; for (uint32_t k = 0; k < 100000; ++k) table[k] = k;
    std::shared_mutex m; std::vector<std::thread> readers; std::vector<uint64_t> found(3);
    for (uint32_t r = 0; r < 3; ++r) readers.emplace_back([&, r] {
        uint32_t x = 2463534242u + r; uint64_t f = 0;
        for (uint32_t i = 0; i < 2000000; ++i) { next(x); std::shared_lock g(m); if (table.contains(x % 100000)) ++f; }
        found[r] = f; });
    std::thread writer([&] { for (uint32_t k = 100000; k < 300000; ++k) { std::unique_lock g(m); table[k] = k; } });
    for (auto& t : readers) t.join(); writer.join();
    std::printf("%zu %llu\n", table.size(), (unsigned long long)(found[0] + found[1] + found[2]));
}
