// The same height field on std::vector<float>.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t side = 768;
    std::vector<float> height(side * side, 0.0f), other(side * side, 0.0f); uint32_t seed = 1066;
    for (size_t i = 0; i < side * side; ++i) { seed = seed * 1664525u + 1013904223u; height[i] = float(seed >> 8) / 16777216.0f * 40.0f; }
    for (uint32_t pass = 0; pass < 4; ++pass) {
        for (size_t r = 1; r < side - 1; ++r) for (size_t c = 1; c < side - 1; ++c) {
            size_t at = r * side + c;
            other[at] = (height[at] * 4.0f + height[at - 1] + height[at + 1] + height[at - side] + height[at + side]) * 0.125f;
        }
        for (size_t r = 1; r < side - 1; ++r) for (size_t c = 1; c < side - 1; ++c) height[r * side + c] = other[r * side + c];
    }
    uint64_t slides = 0;
    for (uint32_t round = 0; round < 40; ++round) {
        for (size_t i = 0; i < side * side; ++i) other[i] = 0.0f;
        for (size_t r = 1; r < side - 1; ++r) for (size_t c = 1; c < side - 1; ++c) {
            size_t at = r * side + c; float here = height[at];
            size_t low = at - side;
            if (height[at + side] < height[low]) low = at + side;
            if (height[at - 1] < height[low]) low = at - 1;
            if (height[at + 1] < height[low]) low = at + 1;
            float drop = here - height[low];
            if (drop > 0.6f) { float moved = (drop - 0.6f) * 0.25f; other[at] -= moved; other[low] += moved; ++slides; }
        }
        for (size_t i = 0; i < side * side; ++i) height[i] += other[i];
    }
    long long sum = 0;
    for (size_t r = 1; r < side - 1; ++r) for (size_t c = 1; c < side - 1; ++c) {
        size_t at = r * side + c;
        float nx = height[at - 1] - height[at + 1], nz = height[at - side] - height[at + side];
        float inv = 1.0f / std::sqrt(nx * nx + 4.0f + nz * nz);
        sum += (long long)((nx * inv + 2.0f * inv) * 1000.0f);
    }
    std::printf("%llu %lld\n", (unsigned long long)slides, sum);
}
