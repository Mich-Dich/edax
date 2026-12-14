// The same recursive functions in C++.
#include <cstdint>
#include <cstdio>
static uint64_t fib(uint32_t n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static uint64_t ackermann(uint64_t m, uint64_t n) { if (m == 0) return n + 1; if (n == 0) return ackermann(m - 1, 1); return ackermann(m - 1, ackermann(m, n - 1)); }
static uint64_t walk(uint32_t depth, uint64_t id) { if (depth == 0) return id & 7; return walk(depth - 1, id * 2) + walk(depth - 1, id * 2 + 1) + 1; }
int main() {
    uint64_t a = fib(32), b = 0; for (uint64_t n = 0; n < 300; ++n) b += ackermann(2, n);
    uint64_t c = ackermann(3, 8), d = walk(22, 1);
    std::printf("%llu %llu %llu %llu\n", (unsigned long long)a, (unsigned long long)b, (unsigned long long)c, (unsigned long long)d);
}
