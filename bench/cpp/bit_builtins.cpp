// <bit>: std::popcount, std::countl_zero, std::countr_zero, std::rotl, std::rotr.
#include <bit>
#include <cstdint>
#include <cstdio>
int main() {
    uint64_t x = 0x9E3779B97F4A7C15ull, ones = 0, lead = 0, trail = 0, mix = 0;
    for (uint32_t i = 0; i < 50000000; ++i) {
        x ^= x << 13; x ^= x >> 7; x ^= x << 17;
        ones += std::popcount(x); lead += std::countl_zero(x >> (i & 31)); trail += std::countr_zero(x | 0x8000000000000000ull);
        mix = std::rotl(mix ^ x, 23) + std::rotr(x, int(i & 63));
    }
    std::printf("%llu %llu %llu %llu\n", (unsigned long long)ones, (unsigned long long)lead, (unsigned long long)trail, (unsigned long long)mix);
}
