// A slot map written here (C++'s standard library has none): slots with a generation, a free list.
#include <cstdint>
#include <cstdio>
#include <optional>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
struct handle { uint32_t index, generation; };
struct pool {
    struct slot { uint64_t value; uint32_t generation; bool used; };
    std::vector<slot> slots; std::vector<uint32_t> free_list; size_t count = 0;
    handle insert(uint64_t v) {
        uint32_t i; if (!free_list.empty()) { i = free_list.back(); free_list.pop_back(); } else { i = uint32_t(slots.size()); slots.push_back({0, 0, false}); }
        slots[i].value = v; slots[i].used = true; ++count; return {i, slots[i].generation}; }
    void remove(handle h) { slot& s = slots[h.index]; if (s.used && s.generation == h.generation) { s.used = false; ++s.generation; free_list.push_back(h.index); --count; } }
    const uint64_t* get(handle h) const { const slot& s = slots[h.index]; return s.used && s.generation == h.generation ? &s.value : nullptr; } };
int main() {
    pool p; std::vector<handle> hs;
    for (uint64_t i = 0; i < 1000000; ++i) hs.push_back(p.insert(i));
    for (size_t i = 0; i < 1000000; ++i) if (i % 2 == 1) p.remove(hs[i]);
    for (uint64_t i = 0; i < 500000; ++i) hs.push_back(p.insert(i * 3));
    uint32_t x = 2463534242u; uint64_t sum = 0, stale = 0;
    for (uint32_t i = 0; i < 10000000; ++i) { if (auto v = p.get(hs[size_t(next(x)) % hs.size()])) sum += *v; else ++stale; }
    std::printf("%zu %llu %llu\n", p.count, (unsigned long long)sum, (unsigned long long)stale);
}
