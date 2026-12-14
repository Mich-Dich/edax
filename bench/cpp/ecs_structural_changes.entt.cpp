// EnTT (set EDAX_BENCH_INCLUDE to the folder with entt/entt.hpp).
#include <entt/entt.hpp>
#include <cstdint>
#include <cstdio>
#include <vector>
struct position { float x, y; };
struct velocity { float x, y; };
struct burning { float heat; };
struct health { float value; };
int main() {
    entt::registry w; std::vector<entt::entity> all; uint32_t seed = 12345;
    auto spawn = [&](float r, float vx) { auto e = w.create(); w.emplace<position>(e, r * 100.0f, 0.0f); w.emplace<velocity>(e, vx, 1.0f); w.emplace<health>(e, 100.0f); return e; };
    for (int i = 0; i < 100000; ++i) { seed = seed * 1664525u + 1013904223u; float r = float(seed >> 8) / 16777216.0f; all.push_back(spawn(r, r - 0.5f)); }
    uint64_t spawned = 0;
    for (int frame = 0; frame < 100; ++frame) {
        for (uint32_t k = 0; k < 10000; ++k) {
            seed = seed * 1664525u + 1013904223u; size_t a = size_t(seed >> 8) % all.size(); w.emplace_or_replace<burning>(all[a], float(k % 10));
            seed = seed * 1664525u + 1013904223u; size_t b = size_t(seed >> 8) % all.size(); w.remove<burning>(all[b]);
        }
        for (int k = 0; k < 2000; ++k) {
            seed = seed * 1664525u + 1013904223u; size_t d = size_t(seed >> 8) % all.size();
            w.destroy(all[d]); float r = float(seed >> 8) / 16777216.0f; all[d] = spawn(r, 0.5f - r); ++spawned;
        }
        w.view<health, const burning>().each([](health& h, const burning& b) { h.value -= b.heat * 0.01f; });
        w.view<position, const velocity>().each([](position& p, const velocity& v) { p.x += v.x * 0.016f; p.y += v.y * 0.016f; });
    }
    long long sum = 0;
    w.view<const position, const health>().each([&](const position& p, const health& h) { sum += (long long)(p.x * 100.0f) + (long long)(p.y * 100.0f) + (long long)(h.value * 100.0f); });
    std::printf("%lld %zu %llu %zu\n", sum, size_t(w.storage<burning>().size()), (unsigned long long)spawned, size_t(w.view<position>().size()));
}
