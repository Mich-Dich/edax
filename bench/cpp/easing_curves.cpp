// The same easing formulas as std::math::ease, in C++.
#include <cstdint>
#include <cstdio>
static inline float in_out_quad(float t) { if (t < 0.5f) return 2.0f * t * t; float u = 2.0f - 2.0f * t; return 1.0f - u * u * 0.5f; }
static inline float in_out_cubic(float t) { if (t < 0.5f) return 4.0f * t * t * t; float u = 2.0f - 2.0f * t; return 1.0f - u * u * u * 0.5f; }
static inline float out_quart(float t) { float u = 1.0f - t; return 1.0f - u * u * u * u; }
static inline float in_quint(float t) { return t * t * t * t * t; }
static inline float out_back(float t) { float u = t - 1.0f; return 1.0f + 2.70158f * u * u * u + 1.70158f * u * u; }
static inline float out_bounce(float t) {
    if (t < 0.36363636363636365f) return 7.5625f * t * t;
    if (t < 0.7272727272727273f) { float a = t - 0.5454545454545454f; return 7.5625f * a * a + 0.75f; }
    if (t < 0.9090909090909091f) { float b = t - 0.8181818181818182f; return 7.5625f * b * b + 0.9375f; }
    float c = t - 0.9545454545454546f; return 7.5625f * c * c + 0.984375f; }
int main() {
    double sum = 0.0;
    for (uint32_t i = 0; i < 10000000; ++i) { float t = float(i % 100001) / 100000.0f; sum += double(in_out_quad(t) + in_out_cubic(t) + out_quart(t) + in_quint(t) + out_back(t) + out_bounce(t)); }
    std::printf("%lld\n", (long long)sum);
}
