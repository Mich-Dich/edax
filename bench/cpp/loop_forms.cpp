// for, while and range-for; the last loop moves each element out.
#include <cstdint>
#include <cstdio>
#include <vector>
struct item { uint32_t weight = 0; std::vector<uint32_t> parts; };
int main() {
    uint64_t total = 0;
    for (uint32_t round = 0; round < 2000000; ++round) for (int b = 0; b <= 255; ++b) total += uint8_t(b ^ uint8_t(round));
    for (uint32_t n = 2; n < 30000; ++n) { bool prime = true; for (uint32_t d = 2; d < n; ++d) { if (d * d > n) break; if (n % d == 0) { prime = false; break; } } if (!prime) continue; total += n; }
    for (uint64_t start = 1; start < 300000; ++start) { uint64_t n = start; uint32_t steps = 0; while (n != 1 && steps < 500) { if (n < start) break; n = n & 1 ? n * 3 + 1 : n / 2; ++steps; } total += steps; }
    for (uint32_t round = 0; round < 20; ++round) {
        std::vector<item> items;
        for (uint32_t i = 0; i < 20000; ++i) { item one{i, {}}; for (uint32_t k = 0; k < i % 8; ++k) one.parts.push_back(k + round); items.push_back(std::move(one)); }
        for (item& it : items) it.weight += uint32_t(it.parts.size());
        for (const item& it : items) for (uint32_t p : it.parts) total += uint64_t(p * it.weight);
        for (item& held : items) { item it = std::move(held); total += it.weight; }
    }
    std::printf("%llu\n", (unsigned long long)total);
}
