// FNV-1a by hand.
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
static uint64_t step(uint64_t h, uint64_t v) { return (h ^ v) * 1099511628211ull; }
static uint64_t bytes(uint64_t h, const unsigned char* p, size_t n) { for (size_t i = 0; i < n; ++i) h = step(h, p[i]); return h; }
int main() {
    const uint64_t start = 14695981039346656037ull; uint64_t h = start;
    for (uint32_t i = 0; i < 60000000; ++i) h = step(h, i);
    std::vector<std::string> names; for (uint32_t i = 0; i < 100000; ++i) names.push_back("textures/deck_planks_" + std::to_string(i * 7919u) + ".ktx2");
    for (int round = 0; round < 40; ++round) for (const std::string& n : names) h ^= bytes(start, reinterpret_cast<const unsigned char*>(n.data()), n.size());
    std::vector<unsigned char> data(16000000); for (size_t i = 0; i < data.size(); ++i) data[i] = (unsigned char)(i * 31);
    h = bytes(h, data.data(), data.size());
    std::printf("%llx\n", (unsigned long long)h);
}
