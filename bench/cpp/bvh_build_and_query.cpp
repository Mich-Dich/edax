// The same BVH (median split, 4 per leaf, std::sort) and the same box and triangle tests in C++.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <vector>
static inline float rnd(uint32_t& seed) { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.0f; }
struct v3 { float x, y, z; };
static inline v3 operator-(v3 a, v3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline v3 operator*(v3 a, v3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
static inline float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline v3 cross(v3 a, v3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static inline v3 vmin(v3 a, v3 b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
static inline v3 vmax(v3 a, v3 b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
struct box { v3 lo, hi; };
static std::optional<float> hit_box(v3 o, v3 d, const box& b) {
    v3 inv{1.0f / d.x, 1.0f / d.y, 1.0f / d.z}; v3 t0 = (b.lo - o) * inv, t1 = (b.hi - o) * inv; v3 a = vmin(t0, t1), c = vmax(t0, t1);
    float enter = std::max(std::max(a.x, a.y), a.z), leave = std::min(std::min(c.x, c.y), c.z);
    if (leave < std::max(enter, 0.0f)) return std::nullopt; return std::max(enter, 0.0f); }
static std::optional<float> hit_tri(v3 o, v3 dir, v3 a, v3 b, v3 c) {
    v3 e1 = b - a, e2 = c - a, p = cross(dir, e2); float det = dot(e1, p); if (std::fabs(det) < 0.00000001f) return std::nullopt;
    float inv = 1.0f / det; v3 s = o - a; float u = dot(s, p) * inv; if (u < 0.0f || u > 1.0f) return std::nullopt;
    v3 q = cross(s, e1); float v = dot(dir, q) * inv; if (v < 0.0f || u + v > 1.0f) return std::nullopt;
    float t = dot(e2, q) * inv; if (t < 0.0f) return std::nullopt; return t; }
struct node { box b; uint32_t first = 0, count = 0; };
struct bvh {
    std::vector<node> nodes; std::vector<uint32_t> order;
    const std::vector<v3>* corners; const std::vector<v3>* centers;
    void build(const std::vector<v3>& cs, const std::vector<v3>& ce) { corners = &cs; centers = &ce; nodes.clear(); order.clear(); for (uint32_t i = 0; i < ce.size(); ++i) order.push_back(i); nodes.push_back({}); split(0, 0, uint32_t(ce.size())); }
    void split(size_t at, uint32_t from, uint32_t to) {
        const float inf = std::numeric_limits<float>::infinity(); box b{{inf, inf, inf}, {-inf, -inf, -inf}};
        for (uint32_t i = from; i < to; ++i) { size_t t = size_t(order[i]) * 3; const auto& c = *corners; b.lo = vmin(b.lo, vmin(vmin(c[t], c[t + 1]), c[t + 2])); b.hi = vmax(b.hi, vmax(vmax(c[t], c[t + 1]), c[t + 2])); }
        nodes[at].b = b;
        if (to - from <= 4) { nodes[at].first = from; nodes[at].count = to - from; return; }
        v3 size = b.hi - b.lo; int axis = (size.x >= size.y && size.x >= size.z) ? 0 : (size.y >= size.z ? 1 : 2);
        const auto& ce = *centers;
        std::sort(order.begin() + from, order.begin() + to, [&](uint32_t p, uint32_t q) { return axis == 0 ? ce[p].x < ce[q].x : axis == 1 ? ce[p].y < ce[q].y : ce[p].z < ce[q].z; });
        uint32_t mid = from + (to - from) / 2; size_t left = nodes.size(); nodes.push_back({}); nodes.push_back({});
        nodes[at].first = uint32_t(left); nodes[at].count = 0; split(left, from, mid); split(left + 1, mid, to); }
    std::optional<float> nearest(v3 o, v3 d) const {
        float best = 1000000000.0f; bool any = false; uint32_t stack[64]; size_t top = 1; stack[0] = 0;
        while (top > 0) { const node n = nodes[stack[--top]]; auto hb = hit_box(o, d, n.b); if (!hb || *hb > best) continue;
            if (n.count > 0) { for (uint32_t i = n.first; i < n.first + n.count; ++i) { size_t t = size_t(order[i]) * 3; const auto& c = *corners; if (auto h = hit_tri(o, d, c[t], c[t + 1], c[t + 2])) { if (*h < best) best = *h; any = true; } } }
            else { stack[top] = n.first; stack[top + 1] = n.first + 1; top += 2; } }
        if (any) return best; return std::nullopt; } };
int main() {
    uint32_t seed = 12345; std::vector<v3> corners, centers;
    for (int i = 0; i < 100000; ++i) { float c[3]; for (int k = 0; k < 3; ++k) c[k] = rnd(seed) * 100.0f - 50.0f;
        for (int k = 0; k < 3; ++k) { float d[3]; for (int j = 0; j < 3; ++j) d[j] = rnd(seed) * 2.0f - 1.0f; corners.push_back({c[0] + d[0], c[1] + d[1], c[2] + d[2]}); }
        centers.push_back({c[0], c[1], c[2]}); }
    bvh tree; for (int round = 0; round < 3; ++round) tree.build(corners, centers);
    uint64_t hits = 0; double total = 0.0;
    for (int i = 0; i < 200000; ++i) { float ox = rnd(seed) * 100.0f - 50.0f, oy = rnd(seed) * 100.0f - 50.0f;
        if (auto d = tree.nearest({ox, oy, -100.0f}, {0.0f, 0.0f, 1.0f})) { ++hits; total += double(*d); } }
    std::printf("%zu %llu %lld\n", tree.nodes.size(), (unsigned long long)hits, (long long)(total * 10.0));
}
