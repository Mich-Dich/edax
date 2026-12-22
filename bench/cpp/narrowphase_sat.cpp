// The same separating axis test in C++.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
struct box { float x, y, ax, ay, hw, hh; };
static inline float absolute(float v) { return v < 0.0f ? 0.0f - v : v; }
static inline float overlap(const box& a, const box& b, float nx, float ny) {
    float ra = absolute(a.ax * nx + a.ay * ny) * a.hw + absolute(a.ax * ny - a.ay * nx) * a.hh;
    float rb = absolute(b.ax * nx + b.ay * ny) * b.hw + absolute(b.ax * ny - b.ay * nx) * b.hh;
    float between = absolute((b.x - a.x) * nx + (b.y - a.y) * ny);
    return ra + rb - between;
}
int main() {
    std::vector<box> boxes; uint32_t seed = 1492;
    for (uint32_t i = 0; i < 4096; ++i) {
        float r[6]; for (int k = 0; k < 6; ++k) { seed = seed * 1664525u + 1013904223u; r[k] = float(seed >> 8) / 16777216.0f; }
        float dx = r[2] - 0.5f, dy = r[3] + 0.01f, length = std::sqrt(dx * dx + dy * dy);
        boxes.push_back({r[0] * 40.0f, r[1] * 40.0f, dx / length, dy / length, 0.5f + r[4] * 2.0f, 0.5f + r[5] * 2.0f});
    }
    uint64_t touching = 0; long long depth = 0;
    for (uint32_t pair = 0; pair < 20000000; ++pair) {
        seed = seed * 1664525u + 1013904223u;
        const box& a = boxes[(seed >> 8) & 4095]; const box& b = boxes[(seed >> 20) & 4095];
        float least = overlap(a, b, a.ax, a.ay);
        if (least <= 0.0f) continue;
        float second = overlap(a, b, 0.0f - a.ay, a.ax);
        if (second <= 0.0f) continue;
        if (second < least) least = second;
        float third = overlap(a, b, b.ax, b.ay);
        if (third <= 0.0f) continue;
        if (third < least) least = third;
        float fourth = overlap(a, b, 0.0f - b.ay, b.ax);
        if (fourth <= 0.0f) continue;
        if (fourth < least) least = fourth;
        ++touching; depth += (long long)(least * 1000.0f);
    }
    std::printf("%llu %lld\n", (unsigned long long)touching, depth);
}
