// output: not compared (std::hash<std::string_view> is another hash function; both print whether the sum is not 0)
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
int main() {
    std::string text; text.reserve(70000);
    uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 65536 + 256; ++i) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; text.push_back(char(97 + x % 26)); }
    std::string_view all = text; std::hash<std::string_view> hash;
    uint64_t sum = 0; size_t at = 0;
    for (uint32_t i = 0; i < 20000000; ++i) { sum += hash(all.substr(at, 8)); at = (at + 13) & 65535; }
    for (uint32_t i = 0; i < 8000000; ++i) { sum += hash(all.substr(at, 24)); at = (at + 29) & 65535; }
    for (uint32_t i = 0; i < 2000000; ++i) { sum += hash(all.substr(at, 200)); at = (at + 211) & 65535; }
    std::printf("%s\n", sum != 0 ? "true" : "false");
}
