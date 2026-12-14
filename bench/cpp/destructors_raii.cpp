// The same with C++ destructors.
#include <cstdint>
#include <cstdio>
#include <vector>
static uint64_t dropped = 0;
struct item { uint64_t id = 0, weight = 0; ~item() { dropped += id ^ weight; } };
[[gnu::noinline]] static uint64_t use(const item& x) { return x.id + x.weight; }
int main() {
    uint64_t used = 0;
    for (uint64_t i = 0; i < 100000000; ++i) { item x{i, i % 13}; used += use(x); }
    std::vector<item> many; many.reserve(1000000);
    for (uint64_t round = 0; round < 30; ++round) { for (uint64_t i = 0; i < 1000000; ++i) many.emplace_back(i + round, 7); many.clear(); }
    std::printf("%llu %llu\n", (unsigned long long)used, (unsigned long long)dropped);
}
