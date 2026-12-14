// Möller–Trumbore as in std::math::intersect_triangle, in C++.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <vector>
static inline float rnd(uint32_t& seed) { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.0f; }
struct v3 { float x, y, z; }; static inline v3 operator+(v3 a, v3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; } static inline v3 operator-(v3 a, v3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; } static inline v3 operator*(v3 a, float k) { return {a.x * k, a.y * k, a.z * k}; } static inline float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; } static inline v3 cross(v3 a, v3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static std::optional<float> hit(v3 o, v3 dir, v3 a, v3 b, v3 c) {
    v3 e1 = b - a, e2 = c - a, p = cross(dir, e2); float det = dot(e1, p); if (std::fabs(det) < 0.00000001f) return std::nullopt;
    float inv = 1.0f / det; v3 s = o - a; float u = dot(s, p) * inv; if (u < 0.0f || u > 1.0f) return std::nullopt;
    v3 q = cross(s, e1); float v = dot(dir, q) * inv; if (v < 0.0f || u + v > 1.0f) return std::nullopt;
    float t = dot(e2, q) * inv; if (t < 0.0f) return std::nullopt; return t; }
int main() {
    uint32_t seed = 12345; std::vector<v3> corners;
    for (int i = 0; i < 60000; ++i) { float v[3]; for (int k = 0; k < 3; ++k) v[k] = rnd(seed) * 20.0f - 10.0f; corners.push_back({v[0], v[1], v[2]}); }
    uint64_t hits = 0; double nearest_sum = 0.0;
    for (int r = 0; r < 2000; ++r) {
        float ox = rnd(seed) * 10.0f - 5.0f, oy = rnd(seed) * 10.0f - 5.0f; v3 o{ox, oy, -20.0f}, dir{0.0f, 0.0f, 1.0f};
        float best = 1000000.0f; bool any = false;
        for (size_t t = 0; t < corners.size(); t += 3) if (auto d = hit(o, dir, corners[t], corners[t + 1], corners[t + 2])) { if (*d < best) best = *d; any = true; }
        if (any) { ++hits; nearest_sum += double(best); }
    }
    std::printf("%llu %lld\n", (unsigned long long)hits, (long long)(nearest_sum * 100.0));
}
