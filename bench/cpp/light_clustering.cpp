// The same light clusters on std::vector.
#include <cstdint>
#include <cstdio>
#include <vector>
static size_t bound(float v, float scale, size_t limit) {
    float t = v * scale;
    if (t < 0.0f) return 0;
    size_t i = size_t(t);
    return i >= limit ? limit - 1 : i;
}
int main() {
    const size_t tx = 64, ty = 36, tz = 24, clusters = tx * ty * tz, lights = 20000;
    std::vector<float> x(lights), y(lights), z(lights), reach(lights);
    std::vector<uint32_t> start(clusters + 1, 0), lists; uint32_t seed = 1618; uint64_t placed = 0, check = 0;
    for (uint32_t frame = 0; frame < 30; ++frame) {
        for (size_t i = 0; i < lights; ++i) {
            float r[4]; for (int k = 0; k < 4; ++k) { seed = seed * 1664525u + 1013904223u; r[k] = float(seed >> 8) / 16777216.0f; }
            x[i] = r[0]; y[i] = r[1]; z[i] = r[2]; reach[i] = 0.01f + r[3] * 0.05f;
        }
        for (size_t c = 0; c < clusters + 1; ++c) start[c] = 0;
        for (size_t i = 0; i < lights; ++i) {
            size_t x0 = bound(x[i] - reach[i], 64.0f, tx), x1 = bound(x[i] + reach[i], 64.0f, tx), y0 = bound(y[i] - reach[i], 36.0f, ty), y1 = bound(y[i] + reach[i], 36.0f, ty);
            size_t z0 = bound(z[i] - reach[i], 24.0f, tz), z1 = bound(z[i] + reach[i], 24.0f, tz);
            for (size_t cz = z0; cz <= z1; ++cz) for (size_t cy = y0; cy <= y1; ++cy) for (size_t cx = x0; cx <= x1; ++cx) start[(cz * ty + cy) * tx + cx + 1] += 1;
        }
        for (size_t c = 0; c < clusters; ++c) start[c + 1] += start[c];
        lists.resize(start[clusters], 0);
        for (size_t i = 0; i < lights; ++i) {
            size_t x0 = bound(x[i] - reach[i], 64.0f, tx), x1 = bound(x[i] + reach[i], 64.0f, tx), y0 = bound(y[i] - reach[i], 36.0f, ty), y1 = bound(y[i] + reach[i], 36.0f, ty);
            size_t z0 = bound(z[i] - reach[i], 24.0f, tz), z1 = bound(z[i] + reach[i], 24.0f, tz);
            for (size_t cz = z0; cz <= z1; ++cz) for (size_t cy = y0; cy <= y1; ++cy) for (size_t cx = x0; cx <= x1; ++cx) { size_t c = (cz * ty + cy) * tx + cx; lists[start[c]] = uint32_t(i); start[c] += 1; }
        }
        placed += lists.size();
        for (size_t k = 0; k < lists.size(); k += 17) check = check * 31 + lists[k];
    }
    std::printf("%llu %llu\n", (unsigned long long)placed, (unsigned long long)check);
}
