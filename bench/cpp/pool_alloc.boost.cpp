// boost::object_pool would free in O(n); a boost::pool<> of 64-byte chunks with malloc/free instead.
#include <boost/pool/pool.hpp>
#include <cstdint>
#include <cstdio>
#include <new>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
struct object { uint64_t data[8] = {}; };
int main() {
    boost::pool<> pool(sizeof(object)); std::vector<object*> live;
    for (uint64_t i = 0; i < 10000; ++i) { auto o = new (pool.malloc()) object(); o->data[0] = i; live.push_back(o); }
    uint32_t x = 2463534242u; uint64_t sum = 0;
    for (uint64_t i = 0; i < 10000000; ++i) {
        size_t slot = next(x) % 10000; sum += live[slot]->data[0];
        pool.free(live[slot]); auto o = new (pool.malloc()) object(); o->data[0] = i; live[slot] = o;
    }
    std::printf("%llu\n", (unsigned long long)sum);
}
