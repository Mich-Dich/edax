// boost::context::fiber: 10k fibers with 16 KB stacks, resumed round-robin.
#include <boost/context/fiber.hpp>
#include <boost/context/fixedsize_stack.hpp>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>
namespace ctx = boost::context;
int main() {
    std::vector<ctx::fiber> fibers;
    for (int k = 0; k < 10000; ++k)
        fibers.emplace_back(std::allocator_arg, ctx::fixedsize_stack(16384), [](ctx::fiber&& back) { for (int i = 0; i < 100; ++i) back = std::move(back).resume(); return std::move(back); });
    uint64_t switches = 0; bool any = true;
    while (any) { any = false; for (auto& f : fibers) { if (!f) continue; f = std::move(f).resume(); if (f) { ++switches; any = true; } } }
    std::printf("%llu\n", (unsigned long long)switches);
}
