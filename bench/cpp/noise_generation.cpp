// std::math::noise::perlin ported to C++ (the same hashes, gradients and fade).
#include <cstdint>
#include <cstdio>
static const float g2[16] = {1.0f, 1.0f, -1.0f, 1.0f, 1.0f, -1.0f, -1.0f, -1.0f, 1.4142135623730951f, 0.0f, -1.4142135623730951f, 0.0f, 0.0f, 1.4142135623730951f, 0.0f, -1.4142135623730951f};
static inline int32_t floor_i(float x) { int32_t i = int32_t(x); return float(i) > x ? i - 1 : i; }
static inline float fade(float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }
static inline uint32_t corner(uint32_t h) { return h * 0x27D4EB2Du; }
static inline float grad(uint32_t h, float x, float y) { size_t i = (h >> 28) & 14; return g2[i] * x + g2[i + 1] * y; }
static float perlin(float px, float py, uint32_t seed) {
    int32_t ix = floor_i(px), iy = floor_i(py); float fx = px - float(ix), fy = py - float(iy);
    uint32_t x0 = uint32_t(ix) * 501125321u, y0 = uint32_t(iy) * 1136930381u, x1 = x0 + 501125321u, y1 = y0 + 1136930381u;
    float u = fade(fx), v = fade(fy);
    float a = grad(corner(seed ^ x0 ^ y0), fx, fy), b = grad(corner(seed ^ x1 ^ y0), fx - 1.0f, fy);
    float c = grad(corner(seed ^ x0 ^ y1), fx, fy - 1.0f), d = grad(corner(seed ^ x1 ^ y1), fx - 1.0f, fy - 1.0f);
    float low = a + (b - a) * u, high = c + (d - c) * u; return low + (high - low) * v; }
int main() {
    double sum = 0.0;
    for (uint32_t frame = 0; frame < 8; ++frame) { float s = 0.0f;
        for (uint32_t y = 0; y < 1024; ++y) for (uint32_t x = 0; x < 1024; ++x) s += perlin(float(x) * 0.0137f, float(y) * 0.0137f, frame);
        sum += double(s); }
    std::printf("%lld\n", (long long)(sum * 1000.0));
}
