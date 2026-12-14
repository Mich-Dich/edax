// std::pmr::string in a std::pmr::vector on a std::pmr::monotonic_buffer_resource, released per round.
#include <cstdint>
#include <cstdio>
#include <memory_resource>
#include <string>
#include <string_view>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    std::pmr::monotonic_buffer_resource arena(1 << 27);
    const std::string_view letters = "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklm";
    uint32_t x = 2463534242u; uint64_t total = 0;
    for (int round = 0; round < 20; ++round) {
        {
            std::pmr::vector<std::pmr::string> words(&arena); words.reserve(1000000);
            for (uint32_t i = 0; i < 1000000; ++i) { size_t n = 8 + next(x) % 57; words.emplace_back(letters.substr(0, n)); }
            for (auto& w : words) total += w.size();
        }
        arena.release();
    }
    std::printf("%llu\n", (unsigned long long)total);
}
