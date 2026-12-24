// __builtin_*_overflow with std::optional, and saturation by clamping in a wider type.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <vector>
static int16_t add_sat(int16_t a, int16_t b) { return int16_t(std::clamp(int32_t(a) + b, -32768, 32767)); }
static int16_t sub_sat(int16_t a, int16_t b) { return int16_t(std::clamp(int32_t(a) - b, -32768, 32767)); }
static int32_t mul_sat(int32_t a, int32_t b) { return int32_t(std::clamp(int64_t(a) * b, int64_t(INT32_MIN), int64_t(INT32_MAX))); }
static std::optional<int32_t> scaled_sum(int32_t a, int32_t b, int32_t scale) {
    int32_t product, sum;
    if (__builtin_mul_overflow(b, scale, &product)) return std::nullopt;
    if (__builtin_add_overflow(a, product, &sum)) return std::nullopt;
    return sum;
}
int main() {
    const size_t n = 1000000; std::vector<int16_t> left, right; std::vector<int32_t> wide; uint32_t seed = 12345;
    for (size_t i = 0; i < n; ++i) {
        seed = seed * 1664525u + 1013904223u;
        left.push_back(int16_t(seed >> 8)); right.push_back(int16_t(seed >> 13)); wide.push_back(int32_t(seed));
    }
    int64_t mixed = 0; uint64_t lost = 0; uint32_t hash = 2166136261u;
    for (uint32_t pass = 0; pass < 60; ++pass) {
        for (size_t i = 0; i < n; ++i) left[i] = sub_sat(add_sat(left[i], right[i]), 100);
        mixed += left[size_t(pass) * 1000];
        int32_t total = 0;
        for (int32_t w : wide) {
            if (auto next = scaled_sum(total, w, 3)) total = *next;
            else { ++lost; total = mul_sat(total, 2) / 4; }
            hash = (hash ^ uint32_t(w)) * 16777619u;
        }
        mixed += total;
    }
    std::printf("%lld %llu %u\n", (long long)mixed, (unsigned long long)lost, hash);
}
