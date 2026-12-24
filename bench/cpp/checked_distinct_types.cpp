// Classes whose constructors test the value.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
struct percent { uint32_t value; explicit percent(uint32_t v) : value(v) { if (!(v <= 100)) { std::fputs("a percentage is 0 to 100\n", stderr); std::abort(); } } };
struct even { uint64_t value; explicit even(uint64_t v) : value(v) { if (v % 2 != 0) { std::fputs("not even\n", stderr); std::abort(); } } };
__attribute__((noinline)) static uint64_t share(uint64_t of, percent p) { return of * uint64_t(p.value) / 100; }
static uint64_t half(even n) { return n.value / 2; }
int main() {
    uint32_t seed = 12345; uint64_t total = 0;
    for (uint32_t i = 0; i < 100000000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        percent p((seed >> 16) % 101); even n(uint64_t(seed) & 0xFFFFFE); total += share(half(n), p);
    }
    std::printf("%llu\n", (unsigned long long)total);
}
