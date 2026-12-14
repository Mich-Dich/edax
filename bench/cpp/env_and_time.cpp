// std::chrono::steady_clock::now().
#include <chrono>
#include <cstdint>
#include <cstdio>
int main() {
    uint64_t steady = 0; auto last = std::chrono::steady_clock::now();
    for (uint32_t i = 0; i < 20000000; ++i) { auto now = std::chrono::steady_clock::now(); if (now >= last) ++steady; last = now; }
    std::printf("%llu\n", (unsigned long long)steady);
}
