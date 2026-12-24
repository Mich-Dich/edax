// std::vector, pushed one by one from empty.
#include <cstdint>
#include <cstdio>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    uint64_t sum = 0; uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 3000000; ++i) {
        next(x);
        std::vector<uint32_t> xs; for (uint32_t k = 0; k < x % 40; ++k) xs.push_back(k ^ x);
        std::vector<uint64_t> ys; for (uint32_t k = 0; k < x % 13; ++k) ys.push_back(k ^ x);
        if (!xs.empty()) sum += xs[xs.size() / 2];
        if (!ys.empty()) sum += ys[ys.size() / 2];
    }
    for (int round = 0; round < 10; ++round) {
        std::vector<std::vector<uint32_t>> lists;
        for (int i = 0; i < 50000; ++i) lists.emplace_back();
        for (uint32_t i = 0; i < 1000000; ++i) lists[next(x) % 50000].push_back(i);
        for (auto& list : lists) { sum += list.size(); if (!list.empty()) sum += list.back(); }
    }
    std::printf("%llu\n", (unsigned long long)sum);
}
