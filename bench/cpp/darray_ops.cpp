// std::vector: erase(remove_if), insert, erase, swap-and-pop, insert at the end, std::find,
// resize, and a moving loop.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    uint64_t check = 0; uint32_t seed = 12345;
    for (int round = 0; round < 10; ++round) {
        std::vector<uint32_t> a; for (uint32_t i = 0; i < 2000000; ++i) { seed = seed * 1664525u + 1013904223u; a.push_back(seed >> 8); }
        a.erase(std::remove_if(a.begin(), a.end(), [](uint32_t v) { return v % 3 == 0; }), a.end());
        check += a.size();
        std::vector<uint32_t> b; for (uint32_t i = 0; i < 100000; ++i) b.push_back(i);
        for (uint32_t k = 0; k < 2000; ++k) {
            seed = seed * 1664525u + 1013904223u; b.insert(b.begin() + (size_t(seed >> 8) % b.size()), k);
            seed = seed * 1664525u + 1013904223u; size_t r = size_t(seed >> 8) % b.size(); check += b[r]; b.erase(b.begin() + r);
        }
        for (uint32_t k = 0; k < 50000; ++k) { size_t i = size_t(k) % b.size(); uint32_t v = b[i]; b[i] = b.back(); b.pop_back(); check += v; }
        a.insert(a.end(), b.begin(), b.end());
        for (uint32_t k = 0; k < 200; ++k) if (std::find(b.begin(), b.end(), k * 7919) != b.end()) ++check;
        a.resize(1000000); a.resize(1200000, 7);
        for (uint32_t v : std::vector<uint32_t>(std::move(a))) check += v;
    }
    std::printf("%llu\n", (unsigned long long)check);
}
