// std::nth_element for the median of 2M numbers, then for the record with the median key.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>
struct record { uint32_t key, id; };
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    uint32_t x = 2463534242u; uint64_t check = 0;
    for (int round = 0; round < 20; ++round) {
        std::vector<uint32_t> v; v.reserve(2000000);
        for (uint32_t i = 0; i < 2000000; ++i) v.push_back(next(x));
        std::nth_element(v.begin(), v.begin() + 1000000, v.end());
        check = check * 31 + v[1000000];
    }
    for (int round = 0; round < 10; ++round) {
        std::vector<record> v; v.reserve(1000000);
        for (uint32_t i = 0; i < 1000000; ++i) v.push_back(record{next(x), i});
        std::nth_element(v.begin(), v.begin() + 500000, v.end(), [](const record& a, const record& b) { return a.key < b.key; });
        check = check * 31 + v[500000].key;
    }
    std::printf("%llu\n", (unsigned long long)check);
}
