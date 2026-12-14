// std::optional with early returns.
#include <cstdint>
#include <cstdio>
#include <optional>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static std::optional<size_t> index_of(uint32_t key) { if (key % 7 == 0) return std::nullopt; return key % 1000; }
static std::optional<uint32_t> entry(const std::vector<uint32_t>& t, size_t i) { uint32_t v = t[i]; if (v % 11 == 0) return std::nullopt; return v; }
static std::optional<uint64_t> decode(uint32_t v) { if (v % 13 == 0) return std::nullopt; return uint64_t(v >> 3); }
static std::optional<uint64_t> chain(const std::vector<uint32_t>& t, uint32_t key) {
    auto i = index_of(key); if (!i) return std::nullopt; auto v = entry(t, *i); if (!v) return std::nullopt; return decode(*v); }
int main() {
    std::vector<uint32_t> table; uint32_t x = 2463534242u; for (int i = 0; i < 1000; ++i) table.push_back(next(x));
    uint64_t sum = 0, missing = 0;
    for (uint32_t i = 0; i < 10000000; ++i) { if (auto v = chain(table, next(x))) sum += *v; else ++missing; }
    std::printf("%llu %llu\n", (unsigned long long)sum, (unsigned long long)missing);
}
