// boost::unordered_flat_map with a hash written with boost::hash_combine.
#include <boost/container_hash/hash.hpp>
#include <boost/unordered/unordered_flat_map.hpp>
#include <cstdint>
#include <cstdio>
#include <string>
struct key { uint32_t a = 0, b = 0; std::string tag; bool operator==(const key&) const = default; };
struct key_hash { size_t operator()(const key& k) const { size_t h = 0; boost::hash_combine(h, k.a); boost::hash_combine(h, k.b); boost::hash_combine(h, k.tag); return h; } };
static key make_key(uint32_t i) { return key{i % 1000, i / 1000, i % 3 == 0 ? "red" : "blue"}; }
int main() {
    boost::unordered_flat_map<key, uint64_t, key_hash> m;
    for (uint32_t i = 0; i < 500000; ++i) m.insert_or_assign(make_key(i * 3), i);
    uint64_t found = 0;
    for (uint32_t i = 0; i < 2000000; ++i) { auto it = m.find(make_key(i % 1000000 * 3 + (i & 1))); found += it != m.end() ? it->second : 1; }
    std::printf("%llu %zu\n", (unsigned long long)found, m.size());
}
