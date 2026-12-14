// A plain loop with four partial sums (what the vector code computes), left to -O2.
#include <cstdint>
#include <cstdio>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    const size_t n = 4000000; std::vector<float> xs, ys; uint32_t x = 2463534242u;
    for (size_t i = 0; i < n; ++i) { next(x); xs.push_back(float(x % 1000) * 0.001f); ys.push_back(float((x >> 10) % 1000) * 0.001f); }
    double total = 0.0;
    for (int pass = 0; pass < 200; ++pass) {
        float acc[4] = {0, 0, 0, 0};
        for (size_t i = 0; i + 4 <= n; i += 4)
            for (int k = 0; k < 4; ++k) { float r = 0.999f * xs[i + k] + ys[i + k]; ys[i + k] = r; acc[k] += r * xs[i + k]; }
        total += double(acc[0] + acc[1] + acc[2] + acc[3]);
    }
    std::printf("%lld\n", (long long)total);
}
