// boost::unordered_flat_map: iteration, copies, clear.
#include <boost/unordered/unordered_flat_map.hpp>
#include <cstdint>
#include <cstdio>
int main() {
    boost::unordered_flat_map<uint64_t, uint64_t> m; uint64_t x = 12345;
    for (uint64_t i = 0; i < 1000000; ++i) { x = x * 6364136223846793005ull + 1442695040888963407ull; m.insert_or_assign(x >> 20, i); }
    uint64_t sum = 0;
    for (int round = 0; round < 20; ++round) for (const auto& [k, v] : m) sum += k ^ v;
    for (int round = 0; round < 3; ++round) { boost::unordered_flat_map<uint64_t, uint64_t> copy = m; sum += copy.size(); }
    m.clear(); for (uint64_t i = 0; i < 1000000; ++i) m.insert_or_assign(i, i); sum += m.size();
    std::printf("%llu\n", (unsigned long long)sum);
}
