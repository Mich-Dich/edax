// The same loops with the overflow checks Edax makes (__builtin_*_overflow), left to -O2.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static inline int32_t mul(int32_t a, int32_t b) { int32_t r; if (__builtin_mul_overflow(a, b, &r)) std::abort(); return r; }
static inline int32_t add(int32_t a, int32_t b) { int32_t r; if (__builtin_add_overflow(a, b, &r)) std::abort(); return r; }
int main() {
    const size_t n = 4000000; std::vector<int32_t> a, b; uint32_t x = 2463534242u;
    for (size_t i = 0; i < n; ++i) { next(x); a.push_back(int32_t(x % 2001) - 1000); b.push_back(int32_t((x >> 11) % 2001) - 1000); }
    int64_t total = 0;
    for (int pass = 0; pass < 50; ++pass) {
        for (size_t i = 0; i < n; ++i) b[i] = std::clamp(add(mul(a[i], 3), b[i]), -1000, 1000);
        int32_t lo = 1000, hi = -1000; int64_t squares = 0;
        for (size_t i = 0; i < n; ++i) { lo = std::min(lo, b[i]); hi = std::max(hi, b[i]); squares += int64_t(mul(b[i], b[i])); }
        total += int64_t(lo) + int64_t(hi) + squares;
    }
    std::printf("%lld\n", (long long)total);
}
