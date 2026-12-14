// GCC vector extensions: the same 4-wide code.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
typedef float f32x4 __attribute__((vector_size(16)));
int main() {
    const size_t n = 4000000; std::vector<float> xs, ys; uint32_t x = 2463534242u;
    for (size_t i = 0; i < n; ++i) { next(x); xs.push_back(float(x % 1000) * 0.001f); ys.push_back(float((x >> 10) % 1000) * 0.001f); }
    double total = 0.0; const f32x4 a = {0.999f, 0.999f, 0.999f, 0.999f};
    for (int pass = 0; pass < 200; ++pass) {
        f32x4 acc = {0, 0, 0, 0};
        for (size_t i = 0; i + 4 <= n; i += 4) {
            f32x4 vx, vy; std::memcpy(&vx, &xs[i], 16); std::memcpy(&vy, &ys[i], 16);
            f32x4 r = a * vx + vy; std::memcpy(&ys[i], &r, 16); acc = acc + r * vx;
        }
        total += double(acc[0] + acc[1] + acc[2] + acc[3]);
    }
    std::printf("%lld\n", (long long)total);
}
