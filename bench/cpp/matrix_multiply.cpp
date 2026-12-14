// Hand-written column-major 4x4 matrices (the same arithmetic as std::math and GLM).
#include <cstdint>
#include <cstdio>
#include <vector>

static inline float rnd(uint32_t& seed) { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.0f; }
struct m4 { float c[4][4]; }; static m4 mul(const m4& a, const m4& b) { m4 r; for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) r.c[j][i] = a.c[0][i] * b.c[j][0] + a.c[1][i] * b.c[j][1] + a.c[2][i] * b.c[j][2] + a.c[3][i] * b.c[j][3]; return r; }
int main() {
    uint32_t seed = 12345; std::vector<m4> a, b;
    for (uint32_t i = 0; i < 1000000; ++i) { float v[16]; for (int k = 0; k < 16; ++k) v[k] = rnd(seed) - 0.5f; m4 m; for (int k = 0; k < 16; ++k) m.c[k / 4][k % 4] = v[k]; if (i % 2 == 0) a.push_back(m); else b.push_back(m); }
    double trace = 0.0;
    for (int pass = 0; pass < 20; ++pass) for (size_t i = 0; i < a.size(); ++i) { m4 p = mul(a[i], b[i]); trace += double(p.c[0][0] + p.c[1][1] + p.c[2][2] + p.c[3][3]); }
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
