// The same voxel walk on std::vector.
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t side = 128;
    std::vector<uint8_t> solid(side * side * side, 0); uint32_t seed = 7;
    for (size_t i = 0; i < side * side * side; ++i) { seed = seed * 1664525u + 1013904223u; if ((seed >> 8) % 100 < 4) solid[i] = 1; }
    uint64_t hits = 0, steps = 0, check = 0;
    for (uint32_t ray = 0; ray < 1500000; ++ray) {
        float r[6];
        for (int k = 0; k < 6; ++k) { seed = seed * 1664525u + 1013904223u; r[k] = float(seed >> 8) / 16777216.0f; }
        float ox = r[0] * 126.0f + 1.0f, oy = r[1] * 126.0f + 1.0f, oz = r[2] * 126.0f + 1.0f;
        float dx = r[3] * 2.0f - 1.0f, dy = r[4] * 2.0f - 1.0f, dz = r[5] * 2.0f - 1.0f;
        if (dx > -0.001f && dx < 0.001f) dx = 0.001f;
        if (dy > -0.001f && dy < 0.001f) dy = 0.001f;
        if (dz > -0.001f && dz < 0.001f) dz = 0.001f;
        int32_t x = int32_t(ox), y = int32_t(oy), z = int32_t(oz);
        int32_t sx = dx > 0.0f ? 1 : -1, sy = dy > 0.0f ? 1 : -1, sz = dz > 0.0f ? 1 : -1;
        float tdx = dx > 0.0f ? 1.0f / dx : 1.0f / (0.0f - dx);
        float tdy = dy > 0.0f ? 1.0f / dy : 1.0f / (0.0f - dy);
        float tdz = dz > 0.0f ? 1.0f / dz : 1.0f / (0.0f - dz);
        float tx = dx > 0.0f ? (float(x + 1) - ox) * tdx : (ox - float(x)) * tdx;
        float ty = dy > 0.0f ? (float(y + 1) - oy) * tdy : (oy - float(y)) * tdy;
        float tz = dz > 0.0f ? (float(z + 1) - oz) * tdz : (oz - float(z)) * tdz;
        uint32_t n = 0;
        while (n < 200) {
            if (tx < ty && tx < tz) { x += sx; tx += tdx; } else if (ty < tz) { y += sy; ty += tdy; } else { z += sz; tz += tdz; }
            if (x < 0 || y < 0 || z < 0 || x >= 128 || y >= 128 || z >= 128) break;
            ++n;
            size_t at = (size_t(z) * side + size_t(y)) * side + size_t(x);
            if (solid[at] != 0) { ++hits; check += at; break; }
        }
        steps += n;
    }
    std::printf("%llu %llu %llu\n", (unsigned long long)hits, (unsigned long long)steps, (unsigned long long)check);
}
