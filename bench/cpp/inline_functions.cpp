// std::function (32 bytes of captures are over libstdc++'s inline buffer of 16).
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>
using callback = std::function<uint64_t(uint64_t)>;
static callback make(uint64_t k) {
    uint64_t a = k, b = k * 3, c = k ^ 0xFF, d = k + 7;
    if (k % 2 == 0) return [a, b, c, d](uint64_t v) { return (a ^ v) + (b & v) + c + d; };
    return [a, b, c, d](uint64_t v) { return (a & v) + (b ^ v) + (c | d); };
}
int main() {
    std::vector<callback> all; for (uint64_t k = 0; k < 200000; ++k) all.push_back(make(k));
    uint64_t total = 0;
    for (uint64_t pass = 0; pass < 100; ++pass) {
        for (const callback& f : all) total += f(pass);
        for (size_t i = 0; i < 20000; ++i) all[i * 10] = make(i + pass);
    }
    std::printf("%llu\n", (unsigned long long)total);
}
