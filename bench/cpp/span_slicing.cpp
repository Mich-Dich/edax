// std::span with first/last/subspan.
#include <cstdint>
#include <cstdio>
#include <span>
#include <vector>
static uint64_t total(std::span<const uint32_t> part) {
    if (part.size() <= 16) { uint64_t s = 0; for (uint32_t v : part) s += v; return s; }
    size_t half = part.size() / 2; return total(part.first(half)) + total(part.subspan(half));
}
int main() {
    std::vector<uint32_t> data; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 4000000; ++i) { seed = seed * 1664525u + 1013904223u; data.push_back(seed >> 16); }
    std::span<const uint32_t> all(data); uint64_t a = 0, b = 0;
    for (uint32_t round = 0; round < 50; ++round) {
        a += total(all.subspan(round));
        for (size_t at = round; at + 8 <= all.size(); at += 3) { auto w = all.subspan(at, 8); b += uint64_t(w[0]) + w[7] + w.size(); }
    }
    std::printf("%llu %llu\n", (unsigned long long)a, (unsigned long long)b);
}
