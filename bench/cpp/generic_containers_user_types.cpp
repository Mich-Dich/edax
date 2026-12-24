// std::vector, std::unordered_map and std::optional of a move-only class with clone().
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <unordered_map>
#include <utility>
#include <vector>
static std::atomic<uint64_t> alive{0};
struct texture {
    uint32_t id = 0; std::vector<uint8_t> pixels; bool held = false;
    explicit texture(uint32_t n) : id(n), pixels(32, uint8_t(n)), held(true) { alive.fetch_add(1, std::memory_order_relaxed); }
    texture(texture&& o) noexcept : id(o.id), pixels(std::move(o.pixels)), held(std::exchange(o.held, false)) {}
    texture& operator=(texture&& o) noexcept { if (held) alive.fetch_sub(1, std::memory_order_relaxed); id = o.id; pixels = std::move(o.pixels); held = std::exchange(o.held, false); return *this; }
    texture clone() const { texture t(id); t.pixels = pixels; return t; }
    ~texture() { if (held) alive.fetch_sub(1, std::memory_order_relaxed); }
};
int main() {
    uint64_t total = 0;
    for (uint32_t round = 0; round < 6; ++round) {
        std::vector<texture> list; for (uint32_t i = 0; i < 500000; ++i) list.push_back(texture((i ^ round) * 2654435761u));
        std::unordered_map<uint32_t, texture> by_id;
        while (!list.empty()) { texture t = std::move(list.back()); list.pop_back(); uint32_t id = t.id; by_id.insert_or_assign(id, std::move(t)); }
        for (uint32_t i = 0; i < 500000; ++i) { uint32_t id = i * 2654435761u;
            if (i % 2 == 0) { auto it = by_id.find(id); if (it != by_id.end()) { texture t = std::move(it->second); by_id.erase(it); total += t.pixels[3]; } }
            else if (i % 5 == 0) { auto it = by_id.find(id); if (it != by_id.end()) list.push_back(it->second.clone()); }
        }
        total += alive.load(std::memory_order_relaxed);
    }
    std::printf("%llu %llu\n", (unsigned long long)total, (unsigned long long)alive.load(std::memory_order_relaxed));
}
