// Namespace-scope objects used by free functions.
#include <array>
#include <cstdint>
#include <cstdio>
#include <unordered_map>
#include <vector>
struct registry { std::array<uint64_t, 64> hits{}; std::vector<uint64_t> order; std::unordered_map<uint32_t, uint64_t> sums; uint64_t calls = 0; };
struct settings { uint64_t scale = 3; size_t limit = 1000; };
static registry state;
static settings config{.limit = 4096};
__attribute__((noinline)) static void record(uint32_t key, uint64_t value) {
    state.calls += 1; state.hits[key & 63] += value * config.scale;
    if (state.order.size() < config.limit) state.order.push_back(value);
}
static uint64_t& sum_of(uint32_t key) { return state.sums[key]; }
static void retune(uint64_t round) { config.scale = 1 + round % 5; }
int main() {
    uint32_t seed = 12345;
    for (uint64_t round = 0; round < 40; ++round) {
        retune(round);
        for (uint32_t i = 0; i < 1000000; ++i) {
            seed = seed * 1664525u + 1013904223u; record(seed >> 20, seed >> 25);
            if (i % 8 == 0) sum_of(seed >> 24) += 1;
        }
    }
    uint64_t total = state.calls;
    for (uint64_t h : state.hits) total = total * 31 + h;
    for (uint64_t v : state.order) total += v;
    for (uint32_t k = 0; k < 256; ++k) total = total * 31 + sum_of(k);
    std::printf("%llu %zu\n", (unsigned long long)total, state.order.size());
}
