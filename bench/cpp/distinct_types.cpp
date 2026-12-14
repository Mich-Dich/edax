// Plain floats (C++ has no zero-cost distinct types without writing a class for each).
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    float dt = 0.001f; std::vector<float> height, v; uint32_t seed = 12345;
    for (int i = 0; i < 20000; ++i) { seed = seed * 1664525u + 1013904223u; height.push_back(float(seed >> 8) / 16777216.0f * 100.0f + 1.0f); v.push_back(0.0f); }
    uint64_t bounces = 0;
    for (int step = 0; step < 20000; ++step) for (size_t i = 0; i < height.size(); ++i) {
        v[i] = v[i] - 9.81f * dt; height[i] = height[i] + v[i] * dt;
        if (height[i] < 0.0f) { height[i] = -height[i]; v[i] = -v[i] * 0.9f; ++bounces; }
    }
    double total = 0.0; for (float h : height) total += double(h);
    std::printf("%llu %lld\n", (unsigned long long)bounces, (long long)(total * 1000.0));
}
