// std::weak_ptr::lock on std::shared_ptr.
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    std::vector<std::shared_ptr<uint64_t>> owners; std::vector<std::weak_ptr<uint64_t>> cache;
    for (uint64_t i = 0; i < 100000; ++i) { auto p = std::make_shared<uint64_t>(i); cache.push_back(p); owners.push_back(std::move(p)); }
    uint32_t x = 2463534242u; uint64_t sum = 0, gone = 0;
    for (uint64_t i = 0; i < 10000000; ++i) {
        size_t slot = next(x) % 100000;
        if (auto p = cache[slot].lock()) sum += *p; else { ++gone; cache[slot] = owners[slot]; }
        if (i % 1000 == 0) for (size_t k = 0; k < 2000; ++k) owners[(slot + k * 50) % 100000] = std::make_shared<uint64_t>(i + k);
    }
    std::printf("%llu %llu\n", (unsigned long long)sum, (unsigned long long)gone);
}
