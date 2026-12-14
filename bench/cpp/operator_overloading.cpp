// The same types with C++ operators (std::complex is not used: its operator* checks for NaN).
#include <compare>
#include <cstdint>
#include <cstdio>
struct complex { double re = 0.0, im = 0.0;
    complex operator+(const complex& o) const { return {re + o.re, im + o.im}; }
    complex operator*(const complex& o) const { return {re * o.re - im * o.im, re * o.im + im * o.re}; }
    double norm() const { return re * re + im * im; } };
struct fixed { int64_t raw = 0;
    static fixed of(int64_t whole) { return {whole << 16}; }
    fixed operator+(const fixed& o) const { return {raw + o.raw}; }
    fixed operator-(const fixed& o) const { return {raw - o.raw}; }
    fixed operator*(const fixed& o) const { return {(raw * o.raw) >> 16}; }
    auto operator<=>(const fixed& o) const = default; };
int main() {
    uint64_t inside = 0, steps = 0;
    for (uint32_t y = 0; y < 800; ++y) for (uint32_t x = 0; x < 1200; ++x) {
        complex c{double(x) / 400.0 - 2.0, double(y) / 400.0 - 1.0}, z{}; uint32_t n = 0;
        while (n < 500 && z.norm() <= 4.0) { z = z * z + c; ++n; }
        steps += n; if (n == 500) ++inside;
    }
    fixed sum{}, step{3}, limit = fixed::of(300000), x{}; uint64_t rounds = 0;
    while (x < limit) { sum = sum + x * step - fixed{1}; x = x + fixed{997}; ++rounds; }
    std::printf("%llu %llu %lld %llu\n", (unsigned long long)inside, (unsigned long long)steps, (long long)sum.raw, (unsigned long long)rounds);
}
