// C++ exceptions (the usual way without a library), 1% thrown through three levels.
#include <cstdint>
#include <cstdio>
#include <stdexcept>
struct too_big : std::exception {};
__attribute__((noinline)) static uint32_t leaf(uint32_t x) { if (x % 100 == 7) throw too_big{}; return x & 1023; }
__attribute__((noinline)) static uint32_t middle(uint32_t x) { return leaf(x) + 1; }
__attribute__((noinline)) static uint32_t top(uint32_t x) { return middle(x) * 2; }
int main() {
    uint64_t sum = 0, failed = 0;
    for (uint32_t i = 0; i < 20000000; ++i) {
        try { sum += top(i); } catch (const too_big&) { ++failed; }
    }
    std::printf("%llu %llu\n", (unsigned long long)sum, (unsigned long long)failed);
}
