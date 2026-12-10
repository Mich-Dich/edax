// The same checks by hand with the GCC/Clang overflow builtins (abort on overflow).
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
static int64_t add(int64_t a, int64_t b) { int64_t r; if (__builtin_add_overflow(a, b, &r)) std::abort(); return r; }
static int64_t sub(int64_t a, int64_t b) { int64_t r; if (__builtin_sub_overflow(a, b, &r)) std::abort(); return r; }
static int64_t mul(int64_t a, int64_t b) { int64_t r; if (__builtin_mul_overflow(a, b, &r)) std::abort(); return r; }
int main() {
    std::vector<int32_t> values;
    uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 10000000; ++i) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; values.push_back(int32_t(x % 2001) - 1000); }
    int64_t acc = 0;
    for (int64_t pass = 0; pass < 10; ++pass)
        for (int32_t v : values) { int64_t w = v; acc = add(acc, add(sub(mul(w, w), mul(w, 7)), pass)); }
    std::printf("%lld\n", (long long)acc);
}
