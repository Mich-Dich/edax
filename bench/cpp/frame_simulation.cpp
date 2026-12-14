// The same frame in plain C++: objects in vectors, the same frustum test, std::sort, a command list.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
static inline float rnd(uint32_t& seed) { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.0f; }
struct v3 { float x, y, z; }; static inline v3 operator+(v3 a, v3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; } static inline v3 operator-(v3 a, v3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; } static inline v3 operator*(v3 a, float k) { return {a.x * k, a.y * k, a.z * k}; } static inline float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; } static inline v3 cross(v3 a, v3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
struct m4 { float c[4][4]; };
static m4 mul(const m4& a, const m4& b) { m4 r; for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) r.c[j][i] = a.c[0][i] * b.c[j][0] + a.c[1][i] * b.c[j][1] + a.c[2][i] * b.c[j][2] + a.c[3][i] * b.c[j][3]; return r; }
static v3 normalize(v3 v) { return v * (1.0f / std::sqrt(dot(v, v))); }
static m4 perspective(float fov, float aspect, float n, float f) { float k = 1.0f / std::tan(fov * 0.5f); m4 m{}; m.c[0][0] = k / aspect; m.c[1][1] = k; m.c[2][2] = f / (n - f); m.c[2][3] = -1.0f; m.c[3][2] = n * f / (n - f); m.c[3][3] = 0.0f; return m; }
static m4 look_at(v3 eye, v3 target, v3 up) { v3 f = normalize(target - eye), s = normalize(cross(f, up)), u = cross(s, f); m4 m{};
    m.c[0][0] = s.x; m.c[0][1] = u.x; m.c[0][2] = -f.x; m.c[1][0] = s.y; m.c[1][1] = u.y; m.c[1][2] = -f.y; m.c[2][0] = s.z; m.c[2][1] = u.z; m.c[2][2] = -f.z;
    m.c[3][0] = -dot(s, eye); m.c[3][1] = -dot(u, eye); m.c[3][2] = dot(f, eye); m.c[3][3] = 1.0f; return m; }
struct plane { v3 n; float d; };
static plane fp(float x, float y, float z, float w) { float r = 1.0f / std::sqrt(x * x + y * y + z * z); return {{x * r, y * r, z * r}, w * r}; }
struct box { v3 lo, hi; };
static inline float outside_by(const plane& p, v3 c, v3 e) { return dot(p.n, c) + p.d + std::fabs(p.n.x) * e.x + std::fabs(p.n.y) * e.y + std::fabs(p.n.z) * e.z; }
struct draw { uint32_t material, id; };
int main() {
    uint32_t seed = 12345; std::vector<v3> pos, vel; std::vector<float> ext; std::vector<uint32_t> mat, ids;
    for (uint32_t i = 0; i < 200000; ++i) {
        float r[6]; for (int k = 0; k < 6; ++k) r[k] = rnd(seed);
        pos.push_back({r[0] * 200.0f - 100.0f, r[1] * 20.0f - 10.0f, r[2] * 200.0f - 100.0f}); vel.push_back({r[3] - 0.5f, 0.0f, r[4] - 0.5f});
        ext.push_back(0.5f + r[5]); mat.push_back((seed >> 8) % 64); ids.push_back(i);
    }
    std::vector<uint64_t> keys; std::vector<draw> commands; uint64_t hash = 0, changes = 0;
    for (uint32_t frame = 0; frame < 60; ++frame) {
        for (size_t i = 0; i < pos.size(); ++i) pos[i] = pos[i] + vel[i] * 0.016f;
        float a = float(frame) * 0.1f; v3 eye{0.0f, 2.0f, 0.0f}, target{std::sin(a) * 10.0f, 2.0f, std::cos(a) * 10.0f};
        m4 m = mul(perspective(70.0f * 0.017453292519943295f, 1.6f, 0.5f, 120.0f), look_at(eye, target, {0.0f, 1.0f, 0.0f}));
        plane ps[6] = {fp(m.c[0][3] + m.c[0][0], m.c[1][3] + m.c[1][0], m.c[2][3] + m.c[2][0], m.c[3][3] + m.c[3][0]), fp(m.c[0][3] - m.c[0][0], m.c[1][3] - m.c[1][0], m.c[2][3] - m.c[2][0], m.c[3][3] - m.c[3][0]),
                       fp(m.c[0][3] + m.c[0][1], m.c[1][3] + m.c[1][1], m.c[2][3] + m.c[2][1], m.c[3][3] + m.c[3][1]), fp(m.c[0][3] - m.c[0][1], m.c[1][3] - m.c[1][1], m.c[2][3] - m.c[2][1], m.c[3][3] - m.c[3][1]),
                       fp(m.c[0][2], m.c[1][2], m.c[2][2], m.c[3][2]), fp(m.c[0][3] - m.c[0][2], m.c[1][3] - m.c[1][2], m.c[2][3] - m.c[2][2], m.c[3][3] - m.c[3][2])};
        keys.clear();
        for (size_t i = 0; i < pos.size(); ++i) {
            v3 e{ext[i], ext[i], ext[i]}; v3 lo = pos[i] - e, hi = pos[i] + e; v3 c = (lo + hi) * 0.5f, h = (hi - lo) * 0.5f;
            bool in = true; for (auto& p : ps) if (!(outside_by(p, c, h) >= 0.0f)) { in = false; break; }
            if (in) keys.push_back(uint64_t(mat[i]) << 32 | ids[i]);
        }
        std::sort(keys.begin(), keys.end());
        commands.clear(); uint32_t bound = 0xffffffffu;
        for (uint64_t k : keys) { uint32_t material = uint32_t(k >> 32); if (material != bound) { bound = material; ++changes; } commands.push_back({material, uint32_t(k)}); }
        for (const draw& d : commands) hash = hash * 31 + uint64_t(d.id ^ d.material);
    }
    std::printf("%llu %llu\n", (unsigned long long)hash, (unsigned long long)changes);
}
