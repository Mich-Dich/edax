// target_clones on plain loops, vectorized by GCC (-O3 for the two functions).
#include <cstdint>
#include <cstdio>
#include <vector>
__attribute__((target_clones("default", "arch=x86-64-v2", "arch=x86-64-v3"), optimize("O3")))
void gain(float* samples, size_t n, float by) { for (size_t i = 0; i < n; ++i) { float v = samples[i] * by; samples[i] = v < 1.0f ? v : 1.0f; } }
__attribute__((target_clones("default", "arch=x86-64-v2", "arch=x86-64-v3"), optimize("O3")))
int64_t energy(const int32_t* values, size_t n) { uint32_t sum = 0; for (size_t i = 0; i < n; ++i) sum += uint32_t(values[i] ^ (values[i] >> 3)) + uint32_t(values[i] & 255); return int32_t(sum); }
int main() {
    std::vector<float> samples; std::vector<int32_t> numbers; uint32_t seed = 12345;
    for (int i = 0; i < 4096; ++i) { seed = seed * 1664525u + 1013904223u; samples.push_back(float(seed >> 16) / 65536.0f); numbers.push_back(int32_t(seed)); }
    int64_t total = 0;
    for (uint32_t round = 0; round < 200000; ++round) {
        gain(samples.data(), samples.size(), round % 2 == 0 ? 1.25f : 0.8f); numbers[round & 4095] = int32_t(round);
        total += energy(numbers.data(), numbers.size());
    }
    std::printf("%lld %lld\n", (long long)(samples[17] * 1000.0f), (long long)total);
}
