// __attribute__((packed)) and alignas.
#include <cstdint>
#include <cstdio>
#include <vector>
struct __attribute__((packed)) record { uint32_t id; uint16_t kind; uint64_t size; };
struct alignas(32) wide_record { uint32_t id = 0; uint16_t kind = 0; uint64_t size = 0; };
int main() {
    std::vector<record> records; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 3000000; ++i) { seed = seed * 1664525u + 1013904223u; records.push_back(record{i, uint16_t(seed >> 9), uint64_t(seed) * 3}); }
    uint64_t total = 0, hash = 0;
    for (uint32_t pass = 0; pass < 20; ++pass) {
        for (record& r : records) { r.size += r.kind; r.kind = uint16_t(r.kind ^ uint16_t(r.id)); total += r.size; }
        for (record r : records) { wide_record w{r.id, r.kind, r.size}; hash = (hash ^ w.size ^ w.kind ^ w.id) * 1099511628211ull; }
    }
    std::printf("%llu %llu %zu %zu\n", (unsigned long long)total, (unsigned long long)hash, sizeof(record), alignof(wide_record));
}
