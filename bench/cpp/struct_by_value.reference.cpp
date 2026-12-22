// The same with the structs taken by const reference, as most C++ code would write it.
#include <cstdint>
#include <cstdio>
#include <vector>
struct big { uint64_t a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, g = 0, h = 0; };
static big mix(const big& x, const big& y) { return {x.a + y.h, x.b ^ y.g, x.c * 3 + y.f, x.d ^ (y.e >> 3), x.e + y.d, x.f ^ y.c, x.g + (y.b << 1), x.h ^ y.a}; }
static big turn(const big& x) { return {x.h, x.a + 1, x.b, x.c ^ x.a, x.d, x.e + x.b, x.f, x.g}; }
static big descend(const big& x, uint32_t depth) {
    if (depth == 0) return turn(x);
    big below = descend(turn(x), depth - 1);
    return mix(below, x);
}
int main() {
    std::vector<big> ring(1024);
    big acc{1, 2, 3, 4, 5, 6, 7, 8};
    for (uint64_t i = 0; i < 10000000; ++i) {
        big fresh; fresh.a = i; fresh.e = i >> 2;
        acc = mix(descend(acc, 5), fresh);
        ring[i & 1023] = acc;
        acc = mix(acc, ring[(i * 7) & 1023]);
    }
    uint64_t sum = acc.a ^ acc.b ^ acc.c ^ acc.d ^ acc.e ^ acc.f ^ acc.g ^ acc.h;
    for (const big& v : ring) sum = sum + v.a + v.h;
    std::printf("%llu\n", (unsigned long long)sum);
}
