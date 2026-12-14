// boost::container::small_vector<uint32_t, 8>.
#include <cstdint>
#include <cstdio>
#include <vector>
#include <boost/container/small_vector.hpp>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    uint32_t x = 2463534242u; uint64_t total = 0;
    for (int round = 0; round < 20; ++round) {
        std::vector<boost::container::small_vector<uint32_t, 8>> lists;
        for (uint32_t i = 0; i < 200000; ++i) {
            uint32_t n = next(x) % 13;
            boost::container::small_vector<uint32_t, 8> l;
            for (uint32_t j = 0; j < n; ++j) l.push_back(x >> (j & 15));
            lists.push_back(std::move(l));
        }
        for (auto& l : lists) for (size_t j = 0; j < l.size(); ++j) total += uint64_t(l[j] & 0xffff) * (j + 1);
    }
    std::printf("%llu\n", (unsigned long long)total);
}
