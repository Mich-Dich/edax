// The same physics step on std::vector.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
struct contact { uint32_t a, b; float nx, ny, depth; };
int main() {
    const size_t count = 4000, columns = 96, rows = 128;
    std::vector<float> px, py, vx, vy; uint32_t seed = 1701;
    for (size_t i = 0; i < count; ++i) {
        seed = seed * 1664525u + 1013904223u;
        float jitter = float(seed >> 8) / 16777216.0f * 0.2f;
        px.push_back(8.0f + float(i % 80) * 0.95f + jitter); py.push_back(1.0f + float(i / 80) * 0.95f); vx.push_back(0.0f); vy.push_back(0.0f);
    }
    std::vector<uint32_t> cell_of(count, 0), order(count, 0), start(columns * rows + 1, 0);
    std::vector<contact> contacts; uint64_t touched = 0;
    const float dt = 1.0f / 60.0f;
    for (uint32_t step = 0; step < 240; ++step) {
        for (size_t i = 0; i < count; ++i) vy[i] -= 9.81f * dt;
        for (size_t c = 0; c < columns * rows + 1; ++c) start[c] = 0;
        for (size_t i = 0; i < count; ++i) {
            size_t cx = size_t(px[i]), cy = size_t(py[i]);
            if (cx >= columns) cx = columns - 1;
            if (cy >= rows) cy = rows - 1;
            cell_of[i] = uint32_t(cy * columns + cx); start[cy * columns + cx + 1] += 1;
        }
        for (size_t c = 0; c < columns * rows; ++c) start[c + 1] += start[c];
        for (size_t i = 0; i < count; ++i) { size_t c = cell_of[i]; order[start[c]] = uint32_t(i); start[c] += 1; }
        for (size_t back = columns * rows; back > 0; --back) start[back] = start[back - 1];
        start[0] = 0;
        contacts.clear();
        for (size_t i = 0; i < count; ++i) {
            size_t home = cell_of[i], hx = home % columns, hy = home / columns;
            for (size_t oy = 0; oy < 3; ++oy) for (size_t ox = 0; ox < 3; ++ox) {
                if (hx + ox < 1 || hy + oy < 1 || hx + ox > columns || hy + oy > rows) continue;
                size_t cell = (hy + oy - 1) * columns + hx + ox - 1;
                for (uint32_t k = start[cell]; k < start[cell + 1]; ++k) {
                    size_t j = order[k];
                    if (j <= i) continue;
                    float dx = px[j] - px[i], dy = py[j] - py[i], d2 = dx * dx + dy * dy;
                    if (d2 < 1.0f && d2 > 0.000001f) { float d = std::sqrt(d2); contacts.push_back({uint32_t(i), uint32_t(j), dx / d, dy / d, 1.0f - d}); }
                }
            }
        }
        touched += contacts.size();
        for (uint32_t round = 0; round < 8; ++round) {
            for (const contact& c : contacts) {
                size_t a = c.a, b = c.b;
                float along = (vx[b] - vx[a]) * c.nx + (vy[b] - vy[a]) * c.ny;
                if (along < 0.0f) {
                    float push = along * -0.6f;
                    vx[a] -= push * c.nx; vy[a] -= push * c.ny; vx[b] += push * c.nx; vy[b] += push * c.ny;
                }
            }
        }
        for (const contact& c : contacts) {
            size_t a = c.a, b = c.b; float apart = c.depth * 0.2f;
            px[a] -= c.nx * apart; py[a] -= c.ny * apart; px[b] += c.nx * apart; py[b] += c.ny * apart;
        }
        for (size_t i = 0; i < count; ++i) {
            px[i] += vx[i] * dt; py[i] += vy[i] * dt;
            if (px[i] < 0.5f) { px[i] = 0.5f; if (vx[i] < 0.0f) vx[i] = vx[i] * -0.5f; }
            if (px[i] > 95.5f) { px[i] = 95.5f; if (vx[i] > 0.0f) vx[i] = vx[i] * -0.5f; }
            if (py[i] < 0.5f) { py[i] = 0.5f; if (vy[i] < 0.0f) vy[i] = vy[i] * -0.5f; }
            if (py[i] > 127.5f) { py[i] = 127.5f; if (vy[i] > 0.0f) vy[i] = vy[i] * -0.5f; }
        }
    }
    long long sum = 0;
    for (size_t i = 0; i < count; ++i) sum += (long long)(px[i] * 100.0f) + (long long)(py[i] * 100.0f);
    std::printf("%llu %lld\n", (unsigned long long)touched, sum);
}
