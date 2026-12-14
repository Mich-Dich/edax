// The same divisions in C++ (no checks).
#include <cstdint>
#include <cstdio>
int main() {
    uint64_t seed = 12345, k = 0; int64_t q = 0, r = 0;
    for (uint32_t i = 0; i < 40000000; ++i) {
        seed = seed * 6364136223846793005ull + 1442695040888963407ull;
        int64_t a = int64_t(seed >> 1) - 4611686018427387904ll, d = int64_t((seed >> 40) % 1000) - 500;
        if (d != 0) { q = int64_t(uint64_t(q) + uint64_t(a / d)); r += a % d; }
        uint32_t b = uint32_t(seed >> 20); k += b / 7 + b % 10 + b / 1000;
    }
    std::printf("%lld %lld %llu\n", (long long)q, (long long)r, (unsigned long long)k);
}
