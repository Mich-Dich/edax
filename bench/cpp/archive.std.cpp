// Without a library: the fields written by hand into a byte vector (lengths before strings).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
struct record { uint32_t id = 0; float x = 0, y = 0, z = 0; std::string name; };
template <class T> static void put(std::vector<uint8_t>& b, const T& v) { auto at = b.size(); b.resize(at + sizeof v); std::memcpy(&b[at], &v, sizeof v); }
template <class T> static T get(const uint8_t*& p) { T v; std::memcpy(&v, p, sizeof v); p += sizeof v; return v; }
int main() {
    std::vector<record> list;
    for (uint32_t i = 0; i < 200000; ++i) list.push_back({i, float(i % 100), 1.5f, -2.0f, "node" + std::to_string(i % 1000)});
    uint64_t check = 0;
    for (int round = 0; round < 5; ++round) {
        std::vector<uint8_t> bytes;
        put<uint64_t>(bytes, list.size());
        for (auto& r : list) {
            put(bytes, r.id); put(bytes, r.x); put(bytes, r.y); put(bytes, r.z);
            put<uint32_t>(bytes, uint32_t(r.name.size()));
            bytes.insert(bytes.end(), r.name.begin(), r.name.end());
        }
        const uint8_t* p = bytes.data();
        std::vector<record> back(get<uint64_t>(p));
        for (auto& r : back) {
            r.id = get<uint32_t>(p); r.x = get<float>(p); r.y = get<float>(p); r.z = get<float>(p);
            uint32_t n = get<uint32_t>(p); r.name.assign(reinterpret_cast<const char*>(p), n); p += n;
        }
        for (auto& r : back) check += uint64_t(r.id) + r.name.size() + uint64_t(r.x);
    }
    std::printf("%llu\n", (unsigned long long)check);
}
