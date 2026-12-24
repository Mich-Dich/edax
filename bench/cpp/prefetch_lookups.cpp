// __builtin_prefetch.
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t n = 16777216; std::vector<uint64_t> values(n); for (size_t i = 0; i < n; ++i) values[i] = uint64_t(i) * 0x9E3779B97F4A7C15ull;
    std::vector<uint32_t> order; uint32_t seed = 12345; for (uint32_t i = 0; i < 8000000; ++i) { seed = seed * 1664525u + 1013904223u; order.push_back(seed >> 8); }
    uint64_t sum = 0;
    for (int pass = 0; pass < 3; ++pass) for (size_t k = 0; k < order.size(); ++k) {
        if (k + 12 < order.size()) __builtin_prefetch(&values[order[k + 12]]);
        sum += values[order[k]] >> 7;
    }
    std::printf("%llu\n", (unsigned long long)sum);
}
