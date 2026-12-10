// Without Boost: a vector of std::function handlers called in order.
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>
struct hit { uint32_t amount; };
struct world { uint64_t total = 0; };
int main() {
    std::vector<std::function<void(hit&, world&)>> handlers;
    for (uint64_t k = 0; k < 100; ++k) handlers.push_back([k](hit& e, world& w) { w.total += uint64_t(e.amount) ^ k; });
    world w;
    for (uint32_t i = 0; i < 1000000; ++i) { hit e{i & 255}; for (auto& h : handlers) h(e, w); }
    std::printf("%llu\n", (unsigned long long)w.total);
}
