// <cmath> and std::clamp.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t n = 1000000; std::vector<float> v; uint32_t seed = 12345;
    for (size_t i = 0; i < n; ++i) { seed = seed * 1664525u + 1013904223u; v.push_back(float(seed >> 8) * 0.0001f - 800.0f); }
    std::vector<float> out(n); double total = 0; uint64_t finite = 0;
    for (uint32_t round = 0; round < 40; ++round) {
        float shift = float(round) * 0.25f;
        for (size_t i = 0; i < n; ++i) out[i] = std::floor(v[i] + shift) + std::ceil(v[i]) - std::trunc(v[i]);
        total += out[size_t(round) * 100];
        for (size_t i = 0; i < n; ++i) out[i] = std::clamp(std::copysign(std::fmax(std::fmin(std::sqrt(std::fabs(v[i])), 20.0f), shift), v[i]), -15.0f, 18.0f);
        total += out[size_t(round) * 100];
        for (float x : v) if (std::isfinite(shift / x)) ++finite;
    }
    double series = 0, x = 0.999; for (uint32_t i = 0; i < 40000000; ++i) series = std::fma(series, x, 1.0);
    std::printf("%lld %llu %lld\n", (long long)(total * 100.0), (unsigned long long)finite, (long long)(series * 1000.0));
}
