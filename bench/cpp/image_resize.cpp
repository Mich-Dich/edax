// The same fixed-point bilinear resize in C++.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>
static void resize(const std::vector<uint8_t>& src, size_t sw, size_t sh, std::vector<uint8_t>& dst, size_t dw, size_t dh) {
    dst.resize(dw * dh * 4);
    for (size_t y = 0; y < dh; ++y) { size_t fy = (y * (sh - 1) * 256) / (dh - 1), y0 = fy / 256, y1 = std::min(y0 + 1, sh - 1); uint32_t wy = fy % 256;
        for (size_t x = 0; x < dw; ++x) { size_t fx = (x * (sw - 1) * 256) / (dw - 1), x0 = fx / 256, x1 = std::min(x0 + 1, sw - 1); uint32_t wx = fx % 256;
            for (size_t c = 0; c < 4; ++c) { uint32_t a = src[(y0 * sw + x0) * 4 + c], b = src[(y0 * sw + x1) * 4 + c], d = src[(y1 * sw + x0) * 4 + c], e = src[(y1 * sw + x1) * 4 + c];
                uint32_t top = a * (256 - wx) + b * wx, bottom = d * (256 - wx) + e * wx; dst[(y * dw + x) * 4 + c] = uint8_t((top * (256 - wy) + bottom * wy) >> 16); } } } }
int main() {
    const size_t w = 1920, h = 1080; std::vector<uint8_t> src; uint32_t seed = 12345;
    for (size_t i = 0; i < w * h * 4; ++i) { seed = seed * 1664525u + 1013904223u; src.push_back(uint8_t(seed >> 24)); }
    std::vector<uint8_t> small, large; uint64_t sum = 0;
    for (uint32_t round = 0; round < 5; ++round) { resize(src, w, h, small, 1280, 720); resize(src, w, h, large, 2560, 1440); sum += small[size_t(round) * 4099] + large[size_t(round) * 8191]; }
    for (uint8_t b : small) sum += b; for (uint8_t b : large) sum += b;
    std::printf("%llu\n", (unsigned long long)sum);
}
