// The same pyramid (each texel the farthest of the 2x2 under it; an odd last row or column takes
// the texel left over), with the level offsets kept in a table.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>
struct pyramid {
    std::vector<float> depths; std::vector<uint32_t> w, h; std::vector<size_t> offset;
    float at(uint32_t level, uint32_t x, uint32_t y) const { return depths[offset[level] + size_t(std::min(y, h[level] - 1)) * w[level] + std::min(x, w[level] - 1)]; }
    static pyramid build(const std::vector<float>& depth, uint32_t width, uint32_t height) {
        pyramid p; uint32_t lw = width, lh = height; size_t start = 0;
        while (true) { p.w.push_back(lw); p.h.push_back(lh); p.offset.push_back(start); start += size_t(lw) * lh; if (lw == 1 && lh == 1) break; lw = std::max(1u, (lw + 1) / 2); lh = std::max(1u, (lh + 1) / 2); }
        p.depths.reserve(start); p.depths.insert(p.depths.end(), depth.begin(), depth.begin() + size_t(width) * height);
        for (uint32_t level = 1; level < p.w.size(); ++level) {
            uint32_t cw = p.w[level], ch = p.h[level], sw = p.w[level - 1], sh = p.h[level - 1];
            for (uint32_t y = 0; y < ch; ++y) for (uint32_t x = 0; x < cw; ++x) {
                uint32_t x1 = x == cw - 1 ? sw - 1 : std::min(x * 2 + 1, sw - 1), y1 = y == ch - 1 ? sh - 1 : std::min(y * 2 + 1, sh - 1);
                float far = 0.0f;
                for (uint32_t sy = std::min(y * 2, sh - 1); sy <= y1; ++sy) for (uint32_t sx = std::min(x * 2, sw - 1); sx <= x1; ++sx) far = std::max(far, p.at(level - 1, sx, sy));
                p.depths.push_back(far);
            }
        }
        return p;
    }
};
int main() {
    std::vector<float> depth; uint32_t seed = 12345;
    for (uint32_t y = 0; y < 1080; ++y) for (uint32_t x = 0; x < 1920; ++x) { seed = seed * 1664525u + 1013904223u; depth.push_back(float((x / 64 + y / 32) % 17) / 17.0f + float(seed >> 24) / 4096.0f); }
    double sum = 0.0; uint64_t texels = 0;
    for (uint32_t round = 0; round < 30; ++round) {
        pyramid p = pyramid::build(depth, 1920, 1080); texels += p.depths.size();
        for (uint32_t level = 1; level < p.w.size(); ++level) sum += double(p.at(level, 0, 0)) + double(p.at(level, round, round / 2));
    }
    std::printf("%llu %lld\n", (unsigned long long)texels, (long long)(sum * 1000.0));
}
