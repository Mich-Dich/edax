// The counting and the range tests written out in each function.
#include <cstdint>
#include <cstdio>
static struct { uint64_t calls = 0, sum = 0; } stats;
__attribute__((noinline)) static uint32_t mix(uint32_t x) { stats.calls += 1; uint32_t r = x % 16 == 0 ? x >> 3 : (x ^ (x >> 15)) & 1023; stats.sum += r; return r; }
__attribute__((noinline)) static uint32_t fold(uint32_t x, uint32_t y) { stats.calls += 2; uint32_t r = (x + y) & 511; stats.sum += r; return r; }
struct motor {
    int32_t rpm; uint8_t duty; uint32_t serial; int16_t temperature;
    uint32_t broken_fields() const { uint32_t b = 0; if (rpm < -1000 || rpm > 1000) ++b; if (duty > 90) ++b; if (temperature < -40 || temperature > 80) ++b; return b; }
};
int main() {
    uint32_t seed = 12345; uint64_t total = 0, broken = 0;
    for (uint32_t i = 0; i < 30000000; ++i) { seed = seed * 1664525u + 1013904223u; total += mix(seed); total += fold(seed, i); }
    for (uint32_t i = 0; i < 20000000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        motor m{int32_t(seed >> 20) - 2048, uint8_t(seed >> 9), i, int16_t((seed >> 5) & 127)}; broken += m.broken_fields();
    }
    std::printf("%llu %llu %llu %llu\n", (unsigned long long)total, (unsigned long long)stats.calls, (unsigned long long)stats.sum, (unsigned long long)broken);
}
