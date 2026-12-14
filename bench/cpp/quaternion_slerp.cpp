// The same slerp, nlerp and rotation as std::math, written in C++ (GLM's slerp uses other thresholds).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
static inline float rnd(uint32_t& seed) { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.0f; }
struct v3 { float x, y, z; }; static inline v3 operator+(v3 a, v3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; } static inline v3 operator-(v3 a, v3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; } static inline v3 operator*(v3 a, float k) { return {a.x * k, a.y * k, a.z * k}; } static inline float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; } static inline v3 cross(v3 a, v3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
struct q4 { float x, y, z, w; };
static inline float dot(q4 a, q4 b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
static inline q4 scale(q4 q, float k) { return {q.x * k, q.y * k, q.z * k, q.w * k}; }
static inline q4 normalize(q4 q) { return scale(q, 1.0f / std::sqrt(dot(q, q))); }
static q4 nlerp(q4 a, q4 b, float t) { float s = 1.0f - t, k = dot(a, b) < 0.0f ? -t : t; return normalize({a.x * s + b.x * k, a.y * s + b.y * k, a.z * s + b.z * k, a.w * s + b.w * k}); }
static q4 slerp(q4 a, q4 b, float t) {
    float d = dot(a, b), sign = 1.0f; if (d < 0.0f) { d = -d; sign = -1.0f; }
    if (d > 0.9995f) { float s = 1.0f - t, k = t * sign; return normalize({a.x * s + b.x * k, a.y * s + b.y * k, a.z * s + b.z * k, a.w * s + b.w * k}); }
    float theta = std::acos(d), r = 1.0f / std::sin(theta), wa = std::sin((1.0f - t) * theta) * r, wb = std::sin(t * theta) * r * sign;
    return {a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb}; }
static v3 rotate(q4 q, v3 v) { v3 u{q.x, q.y, q.z}; v3 t = cross(u, v) * 2.0f; return v + t * q.w + cross(u, t); }
int main() {
    uint32_t seed = 12345; std::vector<q4> from, to;
    for (uint32_t i = 0; i < 1000000; ++i) { float v[8]; for (int k = 0; k < 8; ++k) v[k] = rnd(seed) - 0.5f; from.push_back(normalize({v[0], v[1], v[2], v[3]})); to.push_back(normalize({v[4], v[5], v[6], v[7]})); }
    double sum = 0.0; v3 p{1.0f, 2.0f, 3.0f};
    for (int step = 0; step < 4; ++step) { float t = float(step) * 0.25f + 0.1f;
        for (size_t i = 0; i < from.size(); ++i) { q4 s = slerp(from[i], to[i], t); q4 q = nlerp(from[i], to[i], t); v3 r = rotate(s, p); sum += double(r.x + r.y + r.z + q.w); } }
    std::printf("%lld\n", (long long)(sum * 100.0));
}
