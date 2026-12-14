// vector::at (checked, throws).
#include <cstdint>
#include <cstdio>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    const size_t n = 4000000; std::vector<float> a; std::vector<uint32_t> idx; uint32_t x = 2463534242u;
    for (size_t i = 0; i < n; ++i) { next(x); a.push_back(float(x % 1000) * 0.001f); idx.push_back(x % uint32_t(n)); }
    std::vector<float> out(n); double total = 0.0;
    for (int pass = 0; pass < 50; ++pass) {
        for (size_t i = 1; i < n - 1; ++i) out.at(i) = a.at(i - 1) * 0.25f + a.at(i) * 0.5f + a.at(i + 1) * 0.25f;
        float g = 0.0f; for (size_t i = 0; i < n; ++i) g += out.at(idx.at(i));
        total += g;
    }
    std::printf("%lld\n", (long long)total);
}
