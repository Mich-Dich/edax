// boost::intrusive::list through the entries (no allocation per access) plus boost::unordered_flat_map.
#include <boost/intrusive/list.hpp>
#include <boost/unordered/unordered_flat_map.hpp>
#include <cstdint>
#include <cstdio>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
struct entry : boost::intrusive::list_base_hook<> { uint32_t key = 0; };
int main() {
    const size_t capacity = 100000; std::vector<entry> pool(capacity); size_t used = 0;
    boost::intrusive::list<entry> order; boost::unordered_flat_map<uint32_t, entry*> where;
    uint32_t x = 2463534242u; uint64_t hits = 0;
    for (uint32_t i = 0; i < 10000000; ++i) {
        next(x); uint32_t key = x % 4 != 0 ? (x >> 4) % 75000 : (x >> 4) % 300000;
        auto it = where.find(key);
        if (it != where.end()) { order.splice(order.begin(), order, order.iterator_to(*it->second)); ++hits; continue; }
        entry* e;
        if (used < capacity) { e = &pool[used++]; }
        else { e = &order.back(); order.pop_back(); where.erase(e->key); }
        e->key = key; order.push_front(*e); where[key] = e;
    }
    std::printf("%llu %u %u\n", (unsigned long long)hits, order.front().key, order.back().key);
}
