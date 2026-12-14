// A sorted std::vector of keys and one of values, searched with std::lower_bound (written here).
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
struct flat { std::vector<uint32_t> keys, values;
    void insert(uint32_t k, uint32_t v) { auto it = std::lower_bound(keys.begin(), keys.end(), k); size_t at = it - keys.begin();
        if (it != keys.end() && *it == k) { values[at] = v; return; } keys.insert(it, k); values.insert(values.begin() + at, v); }
    std::optional<uint32_t> get(uint32_t k) const { auto it = std::lower_bound(keys.begin(), keys.end(), k);
        if (it != keys.end() && *it == k) return values[it - keys.begin()]; return std::nullopt; } };
int main() {
    flat m; uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 30000; ++i) m.insert(next(x) % 100000, i);
    uint64_t hits = 0, sum = 0;
    for (uint32_t i = 0; i < 10000000; ++i) { if (auto v = m.get(next(x) % 200000)) { ++hits; sum += *v; } }
    std::printf("%zu %llu %llu\n", m.keys.size(), (unsigned long long)hits, (unsigned long long)sum);
}
