// std::unique_ptr with new and delete (the global heap, like Edax).
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
struct object { uint64_t data[8] = {}; };
int main() {
    std::vector<std::unique_ptr<object>> live;
    for (uint64_t i = 0; i < 10000; ++i) { auto o = std::make_unique<object>(); o->data[0] = i; live.push_back(std::move(o)); }
    uint32_t x = 2463534242u; uint64_t sum = 0;
    for (uint64_t i = 0; i < 10000000; ++i) {
        size_t slot = next(x) % 10000; sum += live[slot]->data[0];
        auto o = std::make_unique<object>(); o->data[0] = i; live[slot] = std::move(o);
    }
    std::printf("%llu\n", (unsigned long long)sum);
}
