// The same gamma-2 conversion and tables in C++.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    std::vector<uint8_t> px; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 8000000u * 4; ++i) { seed = seed * 1664525u + 1013904223u; px.push_back(uint8_t(seed >> 24)); }
    float to_linear[256]; for (int i = 0; i < 256; ++i) { float c = float(uint32_t(i)) / 255.0f; to_linear[i] = c * c; }
    uint8_t to_srgb[4096]; for (int i = 0; i < 4096; ++i) { float l = float(uint32_t(i)) / 4095.0f; to_srgb[i] = uint8_t(std::sqrt(l) * 255.0f + 0.5f); }
    uint64_t sum = 0;
    for (int round = 0; round < 5; ++round) for (size_t i = 0; i < px.size(); ++i) {
        float c = float(px[i]) / 255.0f, lin = c * c * 0.9f; uint8_t direct = uint8_t(std::sqrt(lin) * 255.0f + 0.5f);
        float l2 = to_linear[px[i]] * 0.9f; uint8_t table = to_srgb[size_t(l2 * 4095.0f + 0.5f)]; sum += direct + table; }
    std::printf("%llu\n", (unsigned long long)sum);
}
