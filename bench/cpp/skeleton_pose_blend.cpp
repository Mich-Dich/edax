// The same crowd with the same hand-written vectors and quaternions.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
struct v3 { float x = 0.0f, y = 0.0f, z = 0.0f; };
struct q4 { float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f; };
static inline v3 cross(v3 a, v3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static inline v3 mix(v3 a, v3 b, float f) { return {a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, a.z + (b.z - a.z) * f}; }
static inline q4 mul(q4 a, q4 b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
static inline v3 rotate(q4 q, v3 v) {
    v3 u{q.x, q.y, q.z}; v3 c = cross(u, v); v3 t{c.x * 2.0f, c.y * 2.0f, c.z * 2.0f}; v3 d = cross(u, t);
    return {v.x + t.x * q.w + d.x, v.y + t.y * q.w + d.y, v.z + t.z * q.w + d.z};
}
static inline q4 nlerp(q4 a, q4 b, float f) {
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    float s = dot < 0.0f ? 0.0f - f : f, k = 1.0f - f;
    float x = a.x * k + b.x * s, y = a.y * k + b.y * s, z = a.z * k + b.z * s, w = a.w * k + b.w * s;
    float inv = 1.0f / std::sqrt(x * x + y * y + z * z + w * w);
    return {x * inv, y * inv, z * inv, w * inv};
}
int main() {
    const size_t bones = 64, keys = 32;
    std::vector<q4> rotation; std::vector<v3> position; uint32_t seed = 8086;
    for (size_t i = 0; i < 2 * bones * keys; ++i) {
        float r[7]; for (int k = 0; k < 7; ++k) { seed = seed * 1664525u + 1013904223u; r[k] = float(seed >> 8) / 16777216.0f; }
        rotation.push_back(nlerp(q4{}, q4{r[0] - 0.5f, r[1] - 0.5f, r[2] - 0.5f, r[3] + 0.5f}, 1.0f));
        position.push_back({r[4] - 0.5f, r[5] * 0.5f, r[6] - 0.5f});
    }
    std::vector<q4> world_rotation(bones); std::vector<v3> world_position(bones);
    long long sum = 0;
    for (size_t who = 0; who < 4000; ++who) {
        float weight = float(who % 11) / 10.0f;
        for (size_t frame = 0; frame < 30; ++frame) {
            size_t first = who * 7 + frame * 5, second = who * 3 + frame * 7;
            size_t ka = (first / 16) % (keys - 1), kb = (second / 16) % (keys - 1);
            float fa = float(first % 16) / 16.0f, fb = float(second % 16) / 16.0f;
            for (size_t b = 0; b < bones; ++b) {
                size_t a0 = b * keys + ka, b0 = (bones + b) * keys + kb;
                q4 ra = nlerp(rotation[a0], rotation[a0 + 1], fa), rb = nlerp(rotation[b0], rotation[b0 + 1], fb);
                q4 local_rotation = nlerp(ra, rb, weight);
                v3 local_position = mix(mix(position[a0], position[a0 + 1], fa), mix(position[b0], position[b0 + 1], fb), weight);
                if (b == 0) { world_rotation[0] = local_rotation; world_position[0] = local_position; }
                else {
                    size_t parent = (b - 1) / 2;
                    q4 pr = world_rotation[parent]; v3 moved = rotate(pr, local_position); v3 pp = world_position[parent];
                    world_rotation[b] = mul(pr, local_rotation);
                    world_position[b] = {pp.x + moved.x, pp.y + moved.y, pp.z + moved.z};
                }
            }
            v3 tip = world_position[bones - 1];
            sum += (long long)((tip.x + tip.y + tip.z) * 1000.0f);
        }
    }
    std::printf("%lld\n", sum);
}
