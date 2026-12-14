// The same libc calls from C++ (where the compiler may know memcmp and strlen as builtins).
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
int main() {
    std::vector<char> text; std::vector<size_t> starts; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 100000; ++i) { seed = seed * 1664525u + 1013904223u; starts.push_back(text.size());
        std::string number = std::to_string(seed >> 4); text.insert(text.end(), number.begin(), number.end()); text.push_back(0); }
    std::vector<unsigned char> records;
    for (uint32_t i = 0; i < 4096 * 24; ++i) { seed = seed * 1664525u + 1013904223u; records.push_back((unsigned char)((seed >> 24) % 4)); }
    int64_t sum = 0, order = 0; uint64_t lengths = 0;
    for (int round = 0; round < 50; ++round) for (size_t s : starts) sum += std::atol(text.data() + s);
    for (uint32_t i = 0; i < 10000000; ++i) {
        size_t a = size_t(i % 4096) * 24, b = size_t((i * 2654435761u) % 4096) * 24;
        int c = std::memcmp(records.data() + a, records.data() + b, 24); order += (c > 0) - (c < 0);
        lengths += std::strlen(text.data() + starts[i % 100000]);
    }
    std::printf("%lld %lld %llu\n", (long long)sum, (long long)order, (unsigned long long)lengths);
}
