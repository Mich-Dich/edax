// Without Boost: C++ has no reflection; the fields written out by hand.
#include <cstdint>
#include <cstdio>
#include <vector>
struct item { uint32_t id = 0; float weight = 0; int16_t delta = 0; float price = 0; uint8_t flags = 0; };
static double numeric_sum(const item& v) { return double(v.id) + double(v.weight) + double(v.delta) + double(v.price) + double(v.flags); }
int main() {
    std::vector<item> items;
    for (uint32_t i = 0; i < 1000000; ++i) items.push_back({i, float(i % 7), int16_t(int(i % 200) - 100), 0.5f, uint8_t(i)});
    double total = 0.0;
    for (int pass = 0; pass < 100; ++pass)
        for (auto& it : items) total += numeric_sum(it);
    std::printf("%llu\n", (unsigned long long)total);
}
