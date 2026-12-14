// std::string_view::find from the last match on.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static size_t find_bmh(std::string_view text, std::string_view needle, size_t from) {
    auto it = std::search(text.begin() + from, text.end(), std::boyer_moore_horspool_searcher(needle.begin(), needle.end()));
    return it == text.end() ? std::string_view::npos : size_t(it - text.begin()); }
static uint64_t count(std::string_view text, std::string_view needle) {
    uint64_t found = 0; size_t from = 0;
    while (true) { size_t at = text.find(needle, from); if (at == std::string_view::npos) return found; ++found; from = at + 1; } }
int main() {
    std::string text; text.reserve(64000000); uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 64000000; ++i) { next(x); text.push_back(x % 16 == 0 ? ' ' : char(97 + (x >> 8) % 8)); }
    std::string_view t = text;
    std::printf("%llu %llu %llu\n", (unsigned long long)count(t, t.substr(1000, 4)), (unsigned long long)count(t, t.substr(5000000, 9)), (unsigned long long)count(t, t.substr(30000000, 17)));
}
