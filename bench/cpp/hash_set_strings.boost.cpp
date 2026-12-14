// boost::unordered_flat_set<std::string>.
#include <cstdint>
#include <cstdio>
#include <string>
#include <boost/unordered/unordered_flat_set.hpp>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static std::string word(uint32_t v) { std::string s; s.push_back(char('a' + v % 26)); v /= 26; while (v > 0) { s.push_back(char('a' + v % 26)); v /= 26; } s.push_back('x'); return s; }
int main() {
    boost::unordered_flat_set<std::string> seen; uint32_t x = 2463534242u; uint64_t fresh = 0;
    for (uint32_t i = 0; i < 2000000; ++i) { if (seen.insert(word(next(x) % 100000)).second) ++fresh; }
    uint64_t length = 0; for (auto& w : seen) length += w.size();
    std::printf("%llu %zu %llu\n", (unsigned long long)fresh, seen.size(), (unsigned long long)length);
}
