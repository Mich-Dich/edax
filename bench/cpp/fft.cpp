// The same iterative radix-2 FFT in C++.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
struct plan {
    size_t n; std::vector<double> c, s; std::vector<size_t> rev;
    plan(size_t n_, unsigned bits) : n(n_) {
        for (size_t i = 0; i < n / 2; ++i) { double a = -6.283185307179586 * double(i) / double(n); c.push_back(std::cos(a)); s.push_back(std::sin(a)); }
        for (size_t i = 0; i < n; ++i) { size_t r = 0; for (unsigned b = 0; b < bits; ++b) r |= ((i >> b) & 1) << (bits - 1 - b); rev.push_back(r); }
    }
    void run(std::vector<double>& re, std::vector<double>& im, bool inverse) const {
        for (size_t i = 0; i < n; ++i) { size_t j = rev[i]; if (j > i) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); } }
        double sign = inverse ? -1.0 : 1.0;
        for (size_t size = 2; size <= n; size *= 2) { size_t half = size / 2, step = n / size;
            for (size_t start = 0; start < n; start += size) for (size_t k = 0; k < half; ++k) {
                double wr = c[k * step], wi = s[k * step] * sign; size_t a = start + k, b = a + half;
                double xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
                re[b] = re[a] - xr; im[b] = im[a] - xi; re[a] = re[a] + xr; im[a] = im[a] + xi; } }
        if (inverse) { double scale = 1.0 / double(n); for (size_t i = 0; i < n; ++i) { re[i] = re[i] * scale; im[i] = im[i] * scale; } }
    }
};
int main() {
    const size_t n = 4096; plan p(n, 12); std::vector<double> re, im; uint32_t seed = 12345;
    for (size_t i = 0; i < n; ++i) { seed = seed * 1664525u + 1013904223u; re.push_back(double(seed >> 8) / 16777216.0 - 0.5); im.push_back(0.0); }
    double peak = 0.0;
    for (uint32_t round = 0; round < 2000; ++round) { p.run(re, im, false); peak += std::fabs(re[round % 64 + 1]) + std::fabs(im[round % 64 + 1]); p.run(re, im, true); }
    double sum = 0.0; for (size_t i = 0; i < n; ++i) sum += re[i] * double(i % 7 + 1);
    std::printf("%lld %lld\n", (long long)(peak * 1000.0), (long long)(sum * 1000.0));
}
