// std::bit_cast (C++20).
#include <bit>
#include <cstdint>
#include <cstdio>
#include <vector>
struct rgba { uint8_t r, g, b, a; };
static float inverse_sqrt(float x) { float y = std::bit_cast<float>(0x5F375A86u - (std::bit_cast<uint32_t>(x) >> 1)); return y * (1.5f - 0.5f * x * y * y); }
static int32_t order_key(float x) { int32_t bits = std::bit_cast<int32_t>(x); return bits ^ int32_t(uint32_t(bits >> 31) >> 1); }
int main() {
    const size_t n = 4000000; std::vector<float> values; std::vector<uint32_t> pixels; uint32_t seed = 12345;
    for (size_t i = 0; i < n; ++i) { seed = seed * 1664525u + 1013904223u; values.push_back(float(seed >> 8) * 0.001f + 0.5f); pixels.push_back(seed); }
    uint64_t exponents = 0; int64_t keys = 0; float inverse = 0.0f; uint32_t mixed = 0;
    for (uint32_t pass = 0; pass < 20; ++pass) {
        for (float v : values) exponents += (std::bit_cast<uint32_t>(v) >> 23) & 255;
        for (float v : values) keys += order_key(-v) >> 8;
        for (float v : values) inverse += inverse_sqrt(v);
        for (uint32_t p : pixels) { rgba c = std::bit_cast<rgba>(p); mixed ^= std::bit_cast<uint32_t>(rgba{c.b, c.g, c.r, 255}) + pass; }
    }
    std::printf("%llu %lld %lld %u\n", (unsigned long long)exponents, (long long)keys, (long long)inverse, mixed);
}
