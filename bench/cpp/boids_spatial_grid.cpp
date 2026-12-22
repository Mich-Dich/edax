// The same flock with the same cell lists on std::vector.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t count = 20000, columns = 32;
    std::vector<float> px, py, vx, vy; uint32_t seed = 777;
    for (size_t i = 0; i < count; ++i) {
        float r[4]; for (int k = 0; k < 4; ++k) { seed = seed * 1664525u + 1013904223u; r[k] = float(seed >> 8) / 16777216.0f; }
        px.push_back(r[0] * 255.9f); py.push_back(r[1] * 255.9f); vx.push_back(r[2] * 2.0f - 1.0f); vy.push_back(r[3] * 2.0f - 1.0f);
    }
    std::vector<float> nvx(count, 0.0f), nvy(count, 0.0f);
    std::vector<uint32_t> cell_of(count, 0), order(count, 0), start(columns * columns + 1, 0);
    uint64_t seen = 0;
    for (uint32_t step = 0; step < 30; ++step) {
        for (size_t c = 0; c < columns * columns + 1; ++c) start[c] = 0;
        for (size_t i = 0; i < count; ++i) {
            size_t cx = size_t(px[i] / 8.0f), cy = size_t(py[i] / 8.0f);
            if (cx >= columns) cx = columns - 1;
            if (cy >= columns) cy = columns - 1;
            cell_of[i] = uint32_t(cy * columns + cx); start[cy * columns + cx + 1] += 1;
        }
        for (size_t c = 0; c < columns * columns; ++c) start[c + 1] += start[c];
        for (size_t i = 0; i < count; ++i) { size_t c = cell_of[i]; order[start[c]] = uint32_t(i); start[c] += 1; }
        for (size_t c = columns * columns; c > 0; --c) start[c] = start[c - 1];
        start[0] = 0;
        for (size_t i = 0; i < count; ++i) {
            size_t home = cell_of[i], hx = home % columns, hy = home / columns;
            float mx = 0.0f, my = 0.0f, ax = 0.0f, ay = 0.0f, sx = 0.0f, sy = 0.0f; uint32_t near = 0;
            for (size_t oy = 0; oy < 3; ++oy) for (size_t ox = 0; ox < 3; ++ox) {
                size_t cell = ((hy + oy + columns - 1) % columns) * columns + (hx + ox + columns - 1) % columns;
                for (uint32_t k = start[cell]; k < start[cell + 1]; ++k) {
                    size_t j = order[k];
                    if (j == i) continue;
                    float dx = px[j] - px[i], dy = py[j] - py[i], d2 = dx * dx + dy * dy;
                    if (d2 < 64.0f) {
                        ++near; mx += px[j]; my += py[j]; ax += vx[j]; ay += vy[j];
                        if (d2 < 4.0f) { sx -= dx; sy -= dy; }
                    }
                }
            }
            float wx = vx[i], wy = vy[i];
            if (near > 0) {
                float inv = 1.0f / float(near);
                wx += (mx * inv - px[i]) * 0.01f + (ax * inv - vx[i]) * 0.05f + sx * 0.05f;
                wy += (my * inv - py[i]) * 0.01f + (ay * inv - vy[i]) * 0.05f + sy * 0.05f;
            }
            float speed2 = wx * wx + wy * wy;
            if (speed2 > 4.0f) { float k = 2.0f / std::sqrt(speed2); wx *= k; wy *= k; }
            nvx[i] = wx; nvy[i] = wy; seen += near;
        }
        for (size_t i = 0; i < count; ++i) {
            vx[i] = nvx[i]; vy[i] = nvy[i]; px[i] += vx[i]; py[i] += vy[i];
            if (px[i] < 0.0f) px[i] += 256.0f;
            if (px[i] >= 256.0f) px[i] -= 256.0f;
            if (py[i] < 0.0f) py[i] += 256.0f;
            if (py[i] >= 256.0f) py[i] -= 256.0f;
        }
    }
    long long sum = 0;
    for (size_t i = 0; i < count; ++i) sum += (long long)(px[i] * 16.0f) + (long long)(py[i] * 16.0f);
    std::printf("%llu %lld\n", (unsigned long long)seen, sum);
}
