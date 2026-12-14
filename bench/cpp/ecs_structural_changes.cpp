// Plain C++: entities in a slot array with a bit for the burning component, and a free list.
#include <cstdint>
#include <cstdio>
#include <vector>
struct entity { float px, py, vx, vy, health, heat; bool burning, alive; };
int main() {
    std::vector<entity> es; std::vector<uint32_t> all, free_slots; uint32_t seed = 12345;
    auto spawn = [&](float r, float vx) { entity e{r * 100.0f, 0.0f, vx, 1.0f, 100.0f, 0.0f, false, true};
        if (!free_slots.empty()) { uint32_t s = free_slots.back(); free_slots.pop_back(); es[s] = e; return s; } es.push_back(e); return uint32_t(es.size() - 1); };
    for (int i = 0; i < 100000; ++i) { seed = seed * 1664525u + 1013904223u; float r = float(seed >> 8) / 16777216.0f; all.push_back(spawn(r, r - 0.5f)); }
    uint64_t spawned = 0;
    for (int frame = 0; frame < 100; ++frame) {
        for (uint32_t k = 0; k < 10000; ++k) {
            seed = seed * 1664525u + 1013904223u; size_t a = size_t(seed >> 8) % all.size(); es[all[a]].burning = true; es[all[a]].heat = float(k % 10);
            seed = seed * 1664525u + 1013904223u; size_t b = size_t(seed >> 8) % all.size(); es[all[b]].burning = false;
        }
        for (int k = 0; k < 2000; ++k) {
            seed = seed * 1664525u + 1013904223u; size_t d = size_t(seed >> 8) % all.size();
            es[all[d]].alive = false; free_slots.push_back(all[d]);
            float r = float(seed >> 8) / 16777216.0f; all[d] = spawn(r, 0.5f - r); ++spawned;
        }
        for (auto& e : es) if (e.alive && e.burning) e.health -= e.heat * 0.01f;
        for (auto& e : es) if (e.alive) { e.px += e.vx * 0.016f; e.py += e.vy * 0.016f; }
    }
    long long sum = 0; size_t burning = 0, count = 0;
    for (auto& e : es) if (e.alive) { sum += (long long)(e.px * 100.0f) + (long long)(e.py * 100.0f) + (long long)(e.health * 100.0f); burning += e.burning; ++count; }
    std::printf("%lld %zu %llu %zu\n", sum, burning, (unsigned long long)spawned, count);
}
