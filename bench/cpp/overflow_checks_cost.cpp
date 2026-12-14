// __builtin_*_overflow on every operation that can overflow (what Edax checks).
#include <cstdint>
#include <cstdio>
#include <cstdlib>
static inline uint64_t mul(uint64_t a, uint64_t b) { uint64_t r; if (__builtin_mul_overflow(a, b, &r)) std::abort(); return r; }
static inline uint64_t add(uint64_t a, uint64_t b) { uint64_t r; if (__builtin_add_overflow(a, b, &r)) std::abort(); return r; }
int main() {
    uint64_t longest = 0, at = 0, hash = 0;
    for (uint64_t start = 1; start <= 3000000; ++start) {
        uint64_t n = start, steps = 0;
        while (n != 1) { n = (n & 1) == 0 ? n / 2 : add(mul(3, n), 1); steps = add(steps, 1); }
        if (steps > longest) { longest = steps; at = start; }
        hash = add(mul(hash, 31), steps) % 1000000007;
    }
    std::printf("%llu %llu %llu\n", (unsigned long long)at, (unsigned long long)longest, (unsigned long long)hash);
}
