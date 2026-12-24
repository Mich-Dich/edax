// unsigned __int128 and __int128 (no overflow checks).
#include <cstdint>
#include <cstdio>
using u128 = unsigned __int128;
using i128 = __int128;
int main() {
    uint64_t seed = 88172645463325252ull, high = 0, digits = 0;
    auto next = [&] { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; };
    u128 sum = 0;
    for (uint32_t i = 0; i < 40000000; ++i) { next(); u128 wide = u128(seed) * u128(seed >> 3); sum += wide >> 40; high ^= uint64_t(wide >> 64); }
    for (uint32_t i = 0; i < 6000000; ++i) {
        next(); u128 value = (u128(seed >> 20) << 64) | seed; u128 by = u128(seed >> 9) + 1;
        digits ^= uint64_t(value / by) + uint64_t(value % by);
    }
    i128 level = 0;
    for (uint32_t i = 0; i < 20000000; ++i) { i128 target = i128(int64_t(i & 65535) - 32768) << 64; level += (target - level) >> 6; }
    std::printf("%llu %llu %llu %llu %lld\n", (unsigned long long)sum, (unsigned long long)(sum >> 64), (unsigned long long)high, (unsigned long long)digits, (long long)(level >> 32));
}
