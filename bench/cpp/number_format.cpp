// std::format_to into one std::string ({} is the shortest round-trip form, as std::to_chars).
#include <cstdint>
#include <cstdio>
#include <format>
#include <iterator>
#include <string>
int main() {
    std::string out; uint64_t x = 88172645463325252ull;
    for (uint32_t i = 0; i < 300000; ++i) {
        x ^= x << 13; x ^= x >> 7; x ^= x << 17;
        double v = double(x >> 11) / 9007199254740992.0 * 1000000.0;
        std::format_to(std::back_inserter(out), "{} {} {:x}\n", v, x % 1000000007, x >> 40);
    }
    uint64_t hash = 1469598103934665603ull; for (unsigned char c : out) hash = (hash ^ c) * 1099511628211ull;
    std::printf("%zu %llu\n", out.size(), (unsigned long long)hash);
}
