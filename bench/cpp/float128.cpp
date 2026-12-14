// GCC's __float128 with libquadmath's sqrtq.
#include <cstdint>
#include <cstdio>
#include <quadmath.h>
#include <cstdlib>
int main() {
    __float128 sum = 0, roots = 0;
    for (uint32_t k = 1; k < 3000001; ++k) { __float128 x = k; sum += 1 / (x * x); if (k % 64 == 0) roots += sqrtq(x); }
    __float128 pi = strtoflt128("3.14159265358979323846264338327950288", nullptr), gap = pi * pi / 6 - sum;
    std::printf("%lld %lld\n", (long long)(double)(gap * (__float128)1.0e12), (long long)(double)roots);
}
