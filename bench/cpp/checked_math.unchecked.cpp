// For reference: plain C++ arithmetic, no checks (overflow is undefined behaviour).
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    std::vector<int32_t> values;
    uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 10000000; ++i) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; values.push_back(int32_t(x % 2001) - 1000); }
    int64_t acc = 0;
    for (int64_t pass = 0; pass < 10; ++pass)
        for (int32_t v : values) { int64_t w = v; acc += w * w - w * 7 + pass; }
    std::printf("%lld\n", (long long)acc);
}
