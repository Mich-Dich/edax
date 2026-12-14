// Plain arithmetic, no overflow checks (does less than Edax: not counted as the fastest).
#include <cstdint>
#include <cstdio>
int main() {
    uint64_t longest = 0, at = 0, hash = 0;
    for (uint64_t start = 1; start <= 3000000; ++start) {
        uint64_t n = start, steps = 0;
        while (n != 1) { n = (n & 1) == 0 ? n / 2 : 3 * n + 1; ++steps; }
        if (steps > longest) { longest = steps; at = start; }
        hash = (hash * 31 + steps) % 1000000007;
    }
    std::printf("%llu %llu %llu\n", (unsigned long long)at, (unsigned long long)longest, (unsigned long long)hash);
}
