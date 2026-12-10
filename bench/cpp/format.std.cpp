// std::format (C++20).
#include <cstdint>
#include <cstdio>
#include <format>
#include <string>
int main() {
    size_t total = 0;
    for (uint32_t i = 0; i < 2000000; ++i) {
        double x = double(i) * 0.37;
        std::string line = std::format("item {} costs {:.2f} id {:x}", i, x, i);
        total += line.size();
    }
    std::printf("%zu\n", total);
}
