// The same unorm8 and snorm16 packing as std::math::pack, in C++.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
static inline float rnd(uint32_t& seed) { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.0f; }
static inline uint32_t to_unorm(float x, float top) { float c = std::clamp(x, 0.0f, 1.0f); return uint32_t(c * top + 0.5f); }
static inline uint32_t to_snorm(float x, float top, uint32_t mask) { float c = std::clamp(x, -1.0f, 1.0f) * top; return uint32_t(int32_t(c + std::copysign(0.5f, c))) & mask; }
static inline float from_snorm(uint32_t v, uint32_t bits, float top) { int32_t s = int32_t(v << (32 - bits)) >> (32 - bits); return std::max(float(s) / top, -1.0f); }
int main() {
    uint32_t seed = 12345; uint64_t packed = 0; double back = 0.0;
    for (uint32_t i = 0; i < 10000000; ++i) {
        float v[4]; for (int k = 0; k < 4; ++k) v[k] = rnd(seed) * 1.2f - 0.1f;
        uint32_t c = to_unorm(v[0], 255.0f) | (to_unorm(v[1], 255.0f) << 8) | (to_unorm(v[2], 255.0f) << 16) | (to_unorm(v[3], 255.0f) << 24);
        uint32_t s = to_snorm(v[0] * 2.0f - 1.0f, 32767.0f, 0xFFFF) | (to_snorm(v[1] * 2.0f - 1.0f, 32767.0f, 0xFFFF) << 16);
        float cux = float(c & 0xFF) / 255.0f, cuw = float(c >> 24) / 255.0f, sux = from_snorm(s, 16, 32767.0f), suy = from_snorm(s >> 16, 16, 32767.0f);
        packed += c ^ s; back += double(cux + cuw + sux + suy);
    }
    std::printf("%llu %lld\n", (unsigned long long)packed, (long long)(back * 1000.0));
}
