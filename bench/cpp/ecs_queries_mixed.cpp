// Plain C++: one struct per entity with every component and a bit per component it has.
#include <cstdint>
#include <cstdio>
#include <vector>
struct entity { float px, py, vx, vy, health, armor, target; uint32_t frozen; uint8_t has; };
enum : uint8_t { VEL = 1, HEALTH = 2, ARMOR = 4, TARGET = 8, FROZEN = 16 };
int main() {
    std::vector<entity> es; es.reserve(1000000); uint32_t seed = 12345;
    for (uint32_t i = 0; i < 1000000; ++i) {
        seed = seed * 1664525u + 1013904223u; float r = float(seed >> 8) / 16777216.0f;
        entity e{r * 100.0f, r * 50.0f, 0, 0, 100.0f, 0, 0, 0, 0}; uint32_t kind = i % 12;
        if (kind != 0) { e.vx = r - 0.5f; e.vy = 0.25f; e.has |= VEL; }
        if (kind % 2 == 1) { e.health = 50.0f + r * 50.0f; e.has |= HEALTH; }
        if (kind % 3 == 1) { e.armor = r * 10.0f; e.has |= ARMOR; }
        if (kind % 4 == 3) { e.target = 0.0f; e.has |= TARGET; }
        if (kind == 5 || kind == 10) { e.frozen = i; e.has |= FROZEN; }
        es.push_back(e);
    }
    for (int frame = 0; frame < 100; ++frame) {
        for (auto& e : es) if ((e.has & (VEL | FROZEN)) == VEL) { e.px += e.vx * 0.016f; e.py += e.vy * 0.016f; }
        for (auto& e : es) if ((e.has & (VEL | HEALTH | ARMOR)) == (VEL | HEALTH | ARMOR)) e.health -= (e.vx * e.vx + e.vy * e.vy) / (1.0f + e.armor) + e.py * 0.00001f;
        for (auto& e : es) if ((e.has & (HEALTH | ARMOR | TARGET)) == (HEALTH | ARMOR | TARGET)) e.target += e.health * 0.001f + e.armor * 0.0001f;
        for (auto& e : es) if ((e.has & (VEL | HEALTH | ARMOR | TARGET)) == (VEL | HEALTH | ARMOR | TARGET)) e.px += (e.target - e.health * 0.0001f) * 0.00001f + e.armor * 0.000001f + e.vy * 0.0f;
    }
    long long sum = 0;
    for (auto& e : es) { sum += (long long)(e.px * 100.0f) + (long long)(e.py * 100.0f); if (e.has & HEALTH) sum += (long long)(e.health * 100.0f); if (e.has & TARGET) sum += (long long)(e.target * 100.0f); }
    std::printf("%lld %zu\n", sum, es.size());
}
