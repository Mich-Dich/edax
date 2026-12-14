// An array of function pointers.
#include <bit>
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    std::vector<uint64_t (*)(uint64_t)> table = {
        [](uint64_t x) -> uint64_t { return x * 6364136223846793005ull + 1; }, [](uint64_t x) -> uint64_t { return x ^ (x >> 29); },
        [](uint64_t x) -> uint64_t { return x + 0x9E3779B97F4A7C15ull; }, [](uint64_t x) -> uint64_t { return std::rotl(x, 17); },
        [](uint64_t x) -> uint64_t { return x * 0xBF58476D1CE4E5B9ull; }, [](uint64_t x) -> uint64_t { return x ^ (x << 13); },
        [](uint64_t x) -> uint64_t { return ~x; }, [](uint64_t x) -> uint64_t { return x - 12345; }};
    uint64_t x = 1;
    for (uint32_t i = 0; i < 100000000; ++i) x = table[(x >> 61) ^ (i & 7)](x);
    std::printf("%llu\n", (unsigned long long)x);
}
