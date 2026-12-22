// The same sorts with std::sort and lambdas that capture.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>
struct record { uint32_t id, key, group; };
static inline uint32_t gap(uint32_t a, uint32_t b) { return a > b ? a - b : b - a; }
int main() {
    std::vector<record> records; uint32_t seed = 2718;
    for (uint32_t i = 0; i < 600000; ++i) { seed = seed * 1664525u + 1013904223u; records.push_back({i, (seed >> 8) % 100000, (seed >> 10) % 16}); }
    uint64_t check = 0;
    for (uint32_t round = 0; round < 4; ++round) {
        uint32_t pivot = 12500 + round * 25000, first = round * 5 % 16;
        std::sort(records.begin(), records.end(), [pivot, first](const record& a, const record& b) {
            uint32_t ga = gap(a.key, pivot) / 64, gb = gap(b.key, pivot) / 64;
            if (ga != gb) return ga < gb;
            uint32_t oa = (a.group + 16 - first) % 16, ob = (b.group + 16 - first) % 16;
            if (oa != ob) return oa < ob;
            return a.id < b.id;
        });
        for (size_t k = 0; k < records.size(); k += 1009) check = check * 31 + records[k].id;
    }
    std::printf("%llu\n", (unsigned long long)check);
}
