// boost::heap::d_ary_heap with 4 children per node (min-heap).
#include <cstdint>
#include <cstdio>
#include <functional>
#include <queue>
#include <vector>
#include <boost/heap/d_ary_heap.hpp>
using HEAP = boost::heap::d_ary_heap<uint64_t, boost::heap::arity<4>, boost::heap::compare<std::greater<uint64_t>>>;
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    const size_t side = 1000, nodes = side * side;
    std::vector<uint8_t> weight(nodes); uint32_t x = 2463534242u;
    for (size_t i = 0; i < nodes; ++i) weight[i] = uint8_t(next(x) % 9) + 1;
    std::vector<uint64_t> dist(nodes, 0xffffffffffffull);
    HEAP heap; dist[0] = 0; heap.push(0);
    while (!heap.empty()) {
        uint64_t top = heap.top(); heap.pop();
        uint64_t d = top >> 20; size_t at = top & 0xfffff;
        if (d > dist[at]) continue;
        size_t r = at / side, c = at % side;
        for (int k = 0; k < 4; ++k) {
            if ((k == 0 && r == 0) || (k == 1 && r + 1 == side) || (k == 2 && c == 0) || (k == 3 && c + 1 == side)) continue;
            size_t n = k == 0 ? at - side : k == 1 ? at + side : k == 2 ? at - 1 : at + 1;
            uint64_t nd = d + weight[n];
            if (nd < dist[n]) { dist[n] = nd; heap.push((nd << 20) | n); }
        }
    }
    uint64_t sum = 0; for (auto d : dist) sum += d;
    std::printf("%llu %llu\n", (unsigned long long)dist[nodes - 1], (unsigned long long)sum);
}
