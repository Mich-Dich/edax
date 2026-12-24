// Arrays built on the stack, SSE for the vector.
#include <array>
#include <cstdint>
#include <cstdio>
#include <span>
#include <xmmintrin.h>
static uint32_t total_of(std::span<const uint32_t> values) { uint32_t sum = 0; for (uint32_t v : values) sum += v; return sum; }
static uint32_t mixed(std::array<uint32_t, 4> v) { return (v[0] ^ v[1]) + (v[2] | v[3]); }
int main() {
    static const uint32_t primes[8] = {2, 3, 5, 7, 11, 13, 17, 19}; const std::array<float, 4> weights = {0.5f, 0.25f, 0.125f, 0.125f};
    uint32_t seed = 12345; uint64_t total = 0; float blend = 0;
    for (uint32_t i = 0; i < 30000000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        total += uint64_t(total_of(std::array<uint32_t, 5>{seed, i, seed >> 8, 7, i ^ seed})) + mixed({i, seed, 3, i >> 2});
        float x = float(i & 255); __m128 p = _mm_mul_ps(_mm_setr_ps(x, 1.0f, x * 0.5f, 2.0f), _mm_loadu_ps(weights.data()));
        float lanes[4]; _mm_storeu_ps(lanes, p);
        blend = blend * 0.5f + ((lanes[0] + lanes[1]) + (lanes[2] + lanes[3])) + float(primes[i & 7]);
    }
    std::printf("%llu %lld\n", (unsigned long long)total, (long long)(blend * 100.0f));
}
