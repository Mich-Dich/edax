// boost::function.
#include <boost/function.hpp>
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    std::vector<boost::function<uint64_t(uint64_t)>> handlers;
    for (uint64_t i = 0; i < 1000; ++i) handlers.push_back([k = i](uint64_t x) { return (x ^ k) + 1; });
    uint64_t acc = 0;
    for (int pass = 0; pass < 20000; ++pass)
        for (auto& h : handlers) acc = h(acc);
    std::printf("%llu\n", (unsigned long long)acc);
}
