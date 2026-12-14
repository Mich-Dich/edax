// The same hierarchy with hand-written vectors and quaternions (the same formulas as std::math).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
struct v3 { float x, y, z; };
static inline v3 operator+(v3 a, v3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline v3 operator*(v3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
static inline v3 cross(v3 a, v3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
struct q4 { float x, y, z, w; };
static inline q4 operator*(q4 a, q4 b) { return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z}; }
static inline v3 operator*(q4 q, v3 v) { v3 u{q.x, q.y, q.z}; v3 t = cross(u, v) * 2.0f; return v + t * q.w + cross(u, t); }
static inline q4 normalize(q4 q) { float k = 1.0f / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w); return {q.x * k, q.y * k, q.z * k, q.w * k}; }
struct node { uint32_t parent; v3 position; q4 rotation; float scale; };
struct world_transform { v3 position; q4 rotation; float scale; };
int main() {
    std::vector<node> nodes; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 100000; ++i) {
        float r[8]; for (int k = 0; k < 8; ++k) { seed = seed * 1664525u + 1013904223u; r[k] = float(seed >> 8) / 16777216.0f; }
        uint32_t parent = i % 1000 == 0 ? 0xffffffffu : (seed >> 8) % i;
        nodes.push_back({parent, {r[0] * 2.0f - 1.0f, r[1] * 2.0f - 1.0f, r[2] * 2.0f - 1.0f}, normalize({r[3] - 0.5f, r[4] - 0.5f, r[5] - 0.5f, r[6] + 0.5f}), 0.9f + r[7] * 0.2f});
    }
    q4 turn = normalize({0.0f, 0.01f, 0.0f, 1.0f});
    std::vector<world_transform> world(nodes.size()); long long sum = 0;
    for (uint32_t frame = 0; frame < 100; ++frame) {
        for (int k = 0; k < 1000; ++k) { seed = seed * 1664525u + 1013904223u; size_t i = size_t(seed >> 8) % nodes.size(); nodes[i].rotation = normalize(nodes[i].rotation * turn); }
        for (size_t i = 0; i < nodes.size(); ++i) {
            const node& n = nodes[i];
            if (n.parent == 0xffffffffu) world[i] = {n.position, n.rotation, n.scale};
            else { world_transform p = world[n.parent]; world[i] = {p.position + p.rotation * (n.position * p.scale), p.rotation * n.rotation, p.scale * n.scale}; }
        }
        sum += (long long)(world[size_t(frame) * 997].position.x * 1000.0f);
    }
    for (auto& t : world) sum += (long long)((t.position.x + t.position.y + t.position.z) * 100.0f);
    std::printf("%lld\n", sum);
}
