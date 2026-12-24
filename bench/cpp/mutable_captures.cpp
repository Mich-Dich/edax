// mutable lambdas; std::erase_if.
#include <cstdint>
#include <cstdio>
#include <vector>
template<class F, class G> uint64_t run(F filter, G limiter, uint32_t count) {
    uint64_t total = 0; uint32_t seed = 12345;
    for (uint32_t i = 0; i < count; ++i) { seed = seed * 1664525u + 1013904223u; total += limiter(filter(seed >> 12)); }
    return total;
}
int main() {
    uint64_t total = run([last = 0u](uint32_t v) mutable { last = (last * 3 + v) / 4; return last; },
        [peak = 0u, quiet = 0u](uint32_t v) mutable { if (v > peak) { peak = v; quiet = 0; } else ++quiet; if (quiet > 100) peak -= peak >> 4; return peak - v / 2; }, 100000000);
    for (uint32_t round = 0; round < 40; ++round) {
        std::vector<uint32_t> numbers; for (uint32_t i = 0; i < 250000; ++i) numbers.push_back(i ^ round);
        uint32_t seen = 0; size_t kept = 0;
        for (uint32_t v : numbers) { ++seen; if ((seen + v) % 3 != 0) numbers[kept++] = v; }
        numbers.resize(kept); total += numbers.size();
    }
    std::printf("%llu\n", (unsigned long long)total);
}
