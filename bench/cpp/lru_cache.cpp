// std::list of keys plus std::unordered_map from key to list position (the textbook LRU).
#include <cstdint>
#include <cstdio>
#include <list>
#include <unordered_map>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    const size_t capacity = 100000; std::list<uint32_t> order; std::unordered_map<uint32_t, std::list<uint32_t>::iterator> where;
    uint32_t x = 2463534242u; uint64_t hits = 0;
    for (uint32_t i = 0; i < 10000000; ++i) {
        next(x); uint32_t key = x % 4 != 0 ? (x >> 4) % 75000 : (x >> 4) % 300000;
        auto it = where.find(key);
        if (it != where.end()) { order.splice(order.begin(), order, it->second); ++hits; continue; }
        if (order.size() < capacity) { order.push_front(key); }
        else { where.erase(order.back()); order.back() = key; order.splice(order.begin(), order, std::prev(order.end())); }
        where[key] = order.begin();
    }
    std::printf("%llu %u %u\n", (unsigned long long)hits, order.front(), order.back());
}
