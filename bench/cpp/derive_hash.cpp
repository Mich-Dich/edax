// std::unordered_map with a std::hash specialization written by hand (boost-style hash_combine).
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <unordered_map>
struct key { uint32_t a = 0, b = 0; std::string tag; bool operator==(const key&) const = default; };
static inline size_t combine(size_t h, size_t v) { return h ^ (v + 0x9e3779b97f4a7c15ull + (h << 12) + (h >> 4)); }
template<> struct std::hash<key> { size_t operator()(const key& k) const { return combine(combine(std::hash<uint32_t>{}(k.a), std::hash<uint32_t>{}(k.b)), std::hash<std::string>{}(k.tag)); } };
static key make_key(uint32_t i) { return key{i % 1000, i / 1000, i % 3 == 0 ? "red" : "blue"}; }
int main() {
    std::unordered_map<key, uint64_t> m;
    for (uint32_t i = 0; i < 500000; ++i) m.insert_or_assign(make_key(i * 3), i);
    uint64_t found = 0;
    for (uint32_t i = 0; i < 2000000; ++i) { auto it = m.find(make_key(i % 1000000 * 3 + (i & 1))); found += it != m.end() ? it->second : 1; }
    std::printf("%llu %zu\n", (unsigned long long)found, m.size());
}
