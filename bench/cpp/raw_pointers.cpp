// The same with C pointers.
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t n = 4000000; std::vector<uint32_t> a, b; uint32_t seed = 12345;
    for (size_t i = 0; i < n; ++i) { seed = seed * 1664525u + 1013904223u; a.push_back(seed >> 8); b.push_back(0); }
    uint64_t total = 0; const uint32_t* src = a.data(); uint32_t* dst = b.data();
    for (uint32_t round = 0; round < 50; ++round) {
        for (size_t i = 0; i < n; ++i) dst[i] = src[i] ^ round;
        for (size_t at = round; at < n; at += 17) total += dst[at];
    }
    std::printf("%llu\n", (unsigned long long)total);
}
