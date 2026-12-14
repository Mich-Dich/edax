// std::from_chars for integers and doubles.
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    std::vector<std::string> ints, decimals; uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 4000000; ++i) { next(x); ints.push_back(std::to_string(int64_t(x) - 2147483648ll)); decimals.push_back(std::to_string((x >> 4) % 1000000) + "." + std::to_string(x % 1000)); }
    int64_t int_sum = 0; double float_sum = 0.0;
    for (auto& s : ints) { int64_t v; std::from_chars(s.data(), s.data() + s.size(), v); int_sum += v; }
    for (auto& s : decimals) { double v; std::from_chars(s.data(), s.data() + s.size(), v); float_sum += v; }
    std::printf("%lld %lld\n", (long long)int_sum, (long long)(float_sum + 0.5));
}
