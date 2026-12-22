// The same sprite batch on std::vector.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
struct vertex { float x = 0, y = 0, u = 0, v = 0; uint32_t color = 0; };
struct sprite { float x, y, vx, vy, cos, sin, half_w, half_h; uint32_t color, frame; };
int main() {
    const size_t count = 200000;
    std::vector<sprite> sprites; uint32_t seed = 4711;
    for (size_t i = 0; i < count; ++i) {
        float r[8]; for (int k = 0; k < 8; ++k) { seed = seed * 1664525u + 1013904223u; r[k] = float(seed >> 8) / 16777216.0f; }
        float dx = r[4] - 0.5f, dy = r[5] + 0.01f, length = std::sqrt(dx * dx + dy * dy);
        sprites.push_back({r[0] * 1920.0f, r[1] * 1080.0f, r[2] * 4.0f - 2.0f, r[3] * 4.0f - 2.0f, dx / length, dy / length, 4.0f + r[6] * 28.0f, 4.0f + r[7] * 28.0f, seed, (seed >> 8) % 64});
    }
    std::vector<vertex> vertices(count * 4);
    long long sum = 0;
    for (uint32_t frame = 0; frame < 150; ++frame) {
        for (size_t i = 0; i < count; ++i) {
            sprite s = sprites[i];
            s.x += s.vx; s.y += s.vy;
            if (s.x < 0.0f || s.x > 1920.0f) s.vx = 0.0f - s.vx;
            if (s.y < 0.0f || s.y > 1080.0f) s.vy = 0.0f - s.vy;
            sprites[i] = s;
            float ax = s.cos * s.half_w, ay = s.sin * s.half_w, bx = (0.0f - s.sin) * s.half_h, by = s.cos * s.half_h;
            float u0 = float(s.frame % 8) * 0.125f, v0 = float(s.frame / 8) * 0.125f;
            size_t at = i * 4;
            vertices[at] = {s.x - ax - bx, s.y - ay - by, u0, v0, s.color};
            vertices[at + 1] = {s.x + ax - bx, s.y + ay - by, u0 + 0.125f, v0, s.color};
            vertices[at + 2] = {s.x + ax + bx, s.y + ay + by, u0 + 0.125f, v0 + 0.125f, s.color};
            vertices[at + 3] = {s.x - ax + bx, s.y - ay + by, u0, v0 + 0.125f, s.color};
        }
        for (size_t k = 0; k < vertices.size(); k += 101) sum += (long long)((vertices[k].x + vertices[k].y + vertices[k].u) * 16.0f);
    }
    std::printf("%lld\n", sum);
}
