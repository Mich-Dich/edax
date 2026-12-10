// Boost.Context's fiber: the same 2M suspends.
#include <boost/context/fiber.hpp>
#include <cstdint>
#include <cstdio>
namespace ctx = boost::context;
int main() {
    ctx::fiber f{[](ctx::fiber&& back) {
        for (uint32_t i = 0; i < 2000000; ++i) back = std::move(back).resume();
        return std::move(back);
    }};
    uint64_t rounds = 0;
    for (;;) {
        f = std::move(f).resume();
        if (!f) break;
        ++rounds;
    }
    std::printf("%llu\n", (unsigned long long)rounds);
}
