// Boost.Pool: a pool of particle-sized blocks per frame, all released when it is destroyed.
#include <boost/pool/pool.hpp>
#include <cstdint>
#include <cstdio>
#include <new>
#include <vector>
struct particle { float x, y; uint32_t id; };
int main() {
    uint64_t sum = 0;
    for (uint32_t f = 0; f < 2000; ++f) {
        boost::pool<> pool(sizeof(particle), 10000);
        std::vector<particle*> live; live.reserve(10000);
        for (uint32_t i = 0; i < 10000; ++i) live.push_back(new (pool.malloc()) particle{1.0f, 2.0f, i ^ f});
        for (particle* p : live) sum += p->id;
    }
    std::printf("%llu\n", (unsigned long long)sum);
}
