// The same smooth-normal computation in C++.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
static inline float rnd(uint32_t& seed) { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.0f; }
struct v3 { float x, y, z; }; static inline v3 operator+(v3 a, v3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; } static inline v3 operator-(v3 a, v3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; } static inline v3 operator*(v3 a, float k) { return {a.x * k, a.y * k, a.z * k}; } static inline float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; } static inline v3 cross(v3 a, v3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
int main() {
    const size_t side = 1000; std::vector<v3> pos; uint32_t seed = 12345;
    for (size_t z = 0; z < side; ++z) for (size_t x = 0; x < side; ++x) { float h = rnd(seed); pos.push_back({float(uint32_t(x)), h, float(uint32_t(z))}); }
    std::vector<uint32_t> idx;
    for (size_t z = 0; z + 1 < side; ++z) for (size_t x = 0; x + 1 < side; ++x) { uint32_t i = uint32_t(z * side + x), s = uint32_t(side); uint32_t t[6] = {i, i + s, i + 1, i + 1, i + s, i + s + 1}; idx.insert(idx.end(), t, t + 6); }
    std::vector<v3> nrm(pos.size()); double sum = 0.0;
    for (uint32_t round = 0; round < 5; ++round) {
        for (auto& n : nrm) n = {0.0f, 0.0f, 0.0f};
        for (size_t t = 0; t < idx.size(); t += 3) { size_t a = idx[t], b = idx[t + 1], c = idx[t + 2]; v3 n = cross(pos[b] - pos[a], pos[c] - pos[a]); nrm[a] = nrm[a] + n; nrm[b] = nrm[b] + n; nrm[c] = nrm[c] + n; }
        for (auto& v : nrm) { float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); v = v * (1.0f / len); }
        sum += double(nrm[size_t(round) * 1001].y);
    }
    std::printf("%lld\n", (long long)(sum * 100000.0));
}
