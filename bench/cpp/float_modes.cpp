// The three functions with associative maths (and -O3, which vectorizes them).
#include <cstdint>
#include <cstdio>
#include <vector>
#define RELAXED __attribute__((noinline, optimize("O3", "associative-math", "no-signed-zeros", "no-trapping-math")))
RELAXED float sum(const float* v, size_t n) { float s = 0; for (size_t i = 0; i < n; ++i) s += v[i]; return s; }
RELAXED float dot(const float* a, const float* b, size_t n) { float s = 0; for (size_t i = 0; i < n; ++i) s += a[i] * b[i]; return s; }
RELAXED float spread(const float* v, size_t n, float mean) { float s = 0; for (size_t i = 0; i < n; ++i) s += (v[i] - mean) * (v[i] - mean); return s; }
int main() {
    std::vector<float> a, b; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 1000000; ++i) { seed = seed * 1664525u + 1013904223u; a.push_back(float((seed >> 16) % 8)); b.push_back(float((seed >> 20) % 2)); }
    double total = 0;
    for (uint32_t round = 0; round < 300; ++round) { total += sum(a.data(), a.size()); total += dot(a.data(), b.data(), a.size()); total += spread(a.data(), a.size(), 3.5f); a[round] = 4.0f; }
    std::printf("%lld\n", (long long)(total / 1000.0));
}
