// A nullable std::unique_ptr and 0 as "no id": what the niches give Edax.
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
struct node { uint64_t value = 0, weight = 0; };
int main() {
    std::vector<std::unique_ptr<node>> slots; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 2000000; ++i) { seed = seed * 1664525u + 1013904223u;
        if ((seed >> 30) % 2 == 0) slots.push_back(std::make_unique<node>(node{uint64_t(seed >> 8), uint64_t(i)})); else slots.push_back(nullptr); }
    std::vector<uint32_t> ids; for (uint32_t i = 0; i < 4000000; ++i) ids.push_back(i % 7);
    uint64_t total = 0;
    for (int round = 0; round < 20; ++round) {
        for (auto& s : slots) { if (s) total += s->value ^ s->weight; else total += 1; }
        for (auto id : ids) if (id) total += id;
    }
    std::printf("%llu\n", (unsigned long long)total);
}
