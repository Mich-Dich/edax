// std::tuple and structured bindings.
#include <cstdint>
#include <cstdio>
#include <tuple>
#include <utility>
#include <vector>
static std::tuple<uint64_t, uint64_t, uint32_t> split(uint64_t x, uint64_t d) { return {x / d, x % d, uint32_t(x & 255)}; }
int main() {
    uint64_t seed = 12345, a = 0, b = 0, c = 0;
    for (uint32_t i = 0; i < 30000000; ++i) {
        seed = seed * 6364136223846793005ull + 1442695040888963407ull;
        auto [q, r, low] = split(seed >> 20, uint64_t(i % 97 + 3));
        a += q; b += r; c += low;
    }
    std::vector<std::pair<uint32_t, uint32_t>> pairs; pairs.reserve(2000000);
    for (uint32_t i = 0; i < 2000000; ++i) { seed = seed * 6364136223846793005ull + 1442695040888963407ull; pairs.emplace_back(uint32_t(seed >> 40), i); }
    uint64_t d = 0;
    for (uint32_t round = 0; round < 20; ++round) for (const auto& [key, index] : pairs) d += uint64_t(key ^ index) + round;
    std::printf("%llu %llu %llu %llu\n", (unsigned long long)a, (unsigned long long)b, (unsigned long long)c, (unsigned long long)d);
}
