// Boost.Coroutine2's pull_type: a stackful generator.
#include <boost/coroutine2/coroutine.hpp>
#include <cstdint>
#include <cstdio>
using coro = boost::coroutines2::coroutine<uint64_t>;
int main() {
    coro::pull_type numbers([](coro::push_type& out) {
        uint64_t x = 88172645463325252ull;
        for (uint64_t i = 0; i < 50000000; ++i) {
            x ^= x << 13; x ^= x >> 7; x ^= x << 17;
            out(x & 1023);
        }
    });
    uint64_t sum = 0;
    for (uint64_t v : numbers) sum += v;
    std::printf("%llu\n", (unsigned long long)sum);
}
