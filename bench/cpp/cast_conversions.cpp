// The same conversions with std::clamp, static_cast and a range test.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t n = 1000000; std::vector<float> colour; std::vector<int32_t> numbers; std::vector<double> exact; uint32_t seed = 12345;
    for (size_t i = 0; i < n; ++i) {
        seed = seed * 1664525u + 1013904223u;
        colour.push_back(float(seed >> 16) / 128.0f - 100.0f); numbers.push_back(int32_t(seed) >> 14); exact.push_back(double(seed) * 0.1);
    }
    std::vector<uint8_t> bytes(n); std::vector<int16_t> shorts(n); std::vector<float> narrow(n); uint64_t fits = 0, sum = 0;
    for (uint32_t pass = 0; pass < 60; ++pass) {
        for (size_t i = 0; i < n; ++i) { float v = colour[i]; bytes[i] = v != v ? 0 : uint8_t(int32_t(std::clamp(v, 0.0f, 255.0f))); }
        for (size_t i = 0; i < n; ++i) shorts[i] = int16_t(std::clamp(numbers[i], -32768, 32767));
        for (size_t i = 0; i < n; ++i) narrow[i] = float(exact[i]) + float(numbers[i]);
        for (int32_t v : numbers) if (v >= 0 && v <= 255) fits += uint64_t(v);
        size_t at = size_t(pass) * 777; numbers[at] += 1;
        sum += uint64_t(bytes[at]) + uint64_t(uint16_t(shorts[at])) + uint64_t(std::fabs(narrow[at]));
    }
    std::printf("%llu %llu\n", (unsigned long long)fits, (unsigned long long)sum);
}
