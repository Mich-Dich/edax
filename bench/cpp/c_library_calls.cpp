// dlopen and dlsym.
#include <cstdint>
#include <cstdio>
#include <dlfcn.h>
int main() {
    void* libm = dlopen("libm.so.6", RTLD_NOW);
    auto cosine = reinterpret_cast<double (*)(double)>(dlsym(libm, "cos"));
    auto hypot = reinterpret_cast<double (*)(double, double)>(dlsym(libm, "hypot"));
    double total = 0.0;
    for (uint32_t i = 0; i < 30000000; ++i) { double x = double(i % 10000) * 0.001; total += cosine(x) + hypot(x, 1.5); }
    std::printf("%lld\n", (long long)(total * 1000.0));
}
