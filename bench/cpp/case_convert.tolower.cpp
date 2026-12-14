// std::tolower from <cctype> per byte (the C locale).
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    std::vector<uint8_t> text; text.reserve(64000000); uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 64000000; ++i) text.push_back(uint8_t(32 + (next(x) >> 8) % 95));
    uint64_t check = 0; std::vector<uint8_t> lower(text.size());
    for (uint32_t round = 0; round < 10; ++round) {
        for (size_t i = 0; i < text.size(); ++i) lower[i] = uint8_t(std::tolower(text[i]));
        check += lower[size_t(round) * 1000003];
    }
    uint64_t sum = 0; for (uint8_t c : lower) sum += c;
    std::printf("%llu %llu\n", (unsigned long long)check, (unsigned long long)sum);
}
