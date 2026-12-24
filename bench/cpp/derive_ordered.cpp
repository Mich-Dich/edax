// A defaulted operator<=>.
#include <algorithm>
#include <compare>
#include <cstdint>
#include <cstdio>
#include <map>
#include <vector>
struct build_id { uint8_t major; uint16_t minor; uint32_t patch; int64_t stamp; auto operator<=>(const build_id&) const = default; };
int main() {
    std::vector<build_id> all; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 1000000; ++i) { seed = seed * 1664525u + 1013904223u; all.push_back({uint8_t((seed >> 28) % 4), uint16_t((seed >> 20) % 50), (seed >> 10) % 20, int64_t(seed % 64) - 32}); }
    uint64_t less = 0, same = 0;
    for (int pass = 0; pass < 20; ++pass) for (size_t i = 1; i < all.size(); ++i) if (all[i - 1] < all[i]) ++less;
    std::map<build_id, uint32_t> counts; for (size_t i = 0; i < 200000; ++i) counts[all[i]] += 1;
    std::sort(all.begin(), all.end());
    for (size_t i = 1; i < all.size(); ++i) if (all[i - 1] == all[i]) ++same;
    const build_id& m = all[500000];
    std::printf("%llu %zu %llu %u.%u.%u.%lld\n", (unsigned long long)less, counts.size(), (unsigned long long)same, m.major, m.minor, m.patch, (long long)m.stamp);
}
