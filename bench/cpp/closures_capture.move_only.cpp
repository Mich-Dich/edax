// std::move_only_function (C++23) holding the same lambdas.
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>
int main() {
    std::vector<std::move_only_function<uint64_t(uint64_t)>> fs;
    for (uint64_t k = 0; k < 1000; ++k) {
        std::array<uint64_t, 8> data; for (size_t i = 0; i < 8; ++i) data[i] = k * 8 + i;
        fs.push_back([data](uint64_t v) { uint64_t s = v; for (size_t i = 0; i < 8; ++i) s += data[i] ^ v; return s; });
    }
    uint64_t total = 0;
    for (uint64_t round = 0; round < 20000; ++round) for (auto& f : fs) total += f(round);
    std::printf("%llu\n", (unsigned long long)total);
}
