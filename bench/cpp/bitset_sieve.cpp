// std::bitset<1 << 22> on the heap.
#include <bitset>
#include <cstdint>
#include <cstdio>
#include <memory>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    const size_t n = 4194304; auto composite = std::make_unique<std::bitset<4194304>>(); size_t primes = 0;
    for (int round = 0; round < 30; ++round) {
        composite->reset(); composite->set(0); composite->set(1);
        for (size_t p = 2; p * p < n; ++p) if (!composite->test(p)) for (size_t m = p * p; m < n; m += p) composite->set(m);
        primes = n - composite->count();
    }
    uint32_t x = 2463534242u; uint64_t found = 0;
    for (uint32_t i = 0; i < 10000000; ++i) if (!composite->test(size_t(next(x)) % n)) ++found;
    std::printf("%zu %llu\n", primes, (unsigned long long)found);
}
