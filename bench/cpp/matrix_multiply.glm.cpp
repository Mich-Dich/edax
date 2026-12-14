// GLM 4x4 matrices.
#include <cstdint>
#include <cstdio>
#include <vector>
#include <glm/glm.hpp>
static inline float rnd(uint32_t& seed) { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.0f; }

int main() {
    uint32_t seed = 12345; std::vector<glm::mat4> a, b;
    for (uint32_t i = 0; i < 1000000; ++i) { float v[16]; for (int k = 0; k < 16; ++k) v[k] = rnd(seed) - 0.5f; glm::mat4 m; for (int k = 0; k < 16; ++k) m[k / 4][k % 4] = v[k]; if (i % 2 == 0) a.push_back(m); else b.push_back(m); }
    double trace = 0.0;
    for (int pass = 0; pass < 20; ++pass) for (size_t i = 0; i < a.size(); ++i) { glm::mat4 p = a[i] * b[i]; trace += double(p[0][0] + p[1][1] + p[2][2] + p[3][3]); }
    const size_t n = 256; std::vector<float> x, y, z;
    for (size_t i = 0; i < n * n; ++i) { x.push_back(rnd(seed) - 0.5f); y.push_back(rnd(seed) - 0.5f); z.push_back(0.0f); }
    double big = 0.0;
    for (int round = 0; round < 4; ++round) {
        for (auto& e : z) e = 0.0f;
        for (size_t i = 0; i < n; ++i) for (size_t k = 0; k < n; ++k) { float xik = x[i * n + k]; for (size_t j = 0; j < n; ++j) z[i * n + j] = z[i * n + j] + xik * y[k * n + j]; }
        for (size_t i = 0; i < n; ++i) big += z[i * n + i];
    }
    std::printf("%lld %lld\n", (long long)(trace * 1000.0), (long long)(big * 1000.0));
}
