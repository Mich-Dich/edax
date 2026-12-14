// The same sweep and prune with std::sort.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>
static inline float rnd(uint32_t& seed) { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.0f; }
struct body { float x0, x1, y0, y1, vx; };
int main() {
    std::vector<body> bodies; uint32_t seed = 12345;
    for (int i = 0; i < 100000; ++i) { float v[4]; for (int k = 0; k < 4; ++k) v[k] = rnd(seed); float x = v[0] * 2000.0f, y = v[1] * 2000.0f, s = v[2] * 4.0f + 1.0f; bodies.push_back({x, x + s, y, y + s, v[3] - 0.5f}); }
    uint64_t pairs = 0;
    for (int frame = 0; frame < 20; ++frame) {
        for (auto& b : bodies) { b.x0 += b.vx; b.x1 += b.vx; }
        std::sort(bodies.begin(), bodies.end(), [](const body& a, const body& b) { return a.x0 < b.x0; });
        for (size_t i = 0; i < bodies.size(); ++i) for (size_t j = i + 1; j < bodies.size() && bodies[j].x0 <= bodies[i].x1; ++j) if (bodies[j].y0 <= bodies[i].y1 && bodies[i].y0 <= bodies[j].y1) ++pairs;
    }
    std::printf("%llu\n", (unsigned long long)pairs);
}
