// Boost.SafeNumerics: safe<int64_t> checks every operation (throws on overflow).
#include <boost/safe_numerics/safe_integer.hpp>
#include <cstdint>
#include <cstdio>
#include <vector>
using safe64 = boost::safe_numerics::safe<int64_t>;
int main() {
    std::vector<int32_t> values;
    uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 10000000; ++i) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; values.push_back(int32_t(x % 2001) - 1000); }
    safe64 acc = 0;
    for (int64_t pass = 0; pass < 10; ++pass)
        for (int32_t v : values) { safe64 w = v; acc += w * w - w * 7 + pass; }
    std::printf("%lld\n", (long long)int64_t(acc));
}
