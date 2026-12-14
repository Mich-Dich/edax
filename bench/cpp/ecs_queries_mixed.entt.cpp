// EnTT views (set EDAX_BENCH_INCLUDE to the folder with entt/entt.hpp).
#include <entt/entt.hpp>
#include <cstdint>
#include <cstdio>
struct position { float x, y; };
struct velocity { float x, y; };
struct health { float value; };
struct armor { float value; };
struct target { float value; };
struct frozen { uint32_t since; };
int main() {
    entt::registry w; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 1000000; ++i) {
        seed = seed * 1664525u + 1013904223u; float r = float(seed >> 8) / 16777216.0f;
        auto e = w.create(); w.emplace<position>(e, r * 100.0f, r * 50.0f); uint32_t kind = i % 12;
        if (kind != 0) w.emplace<velocity>(e, r - 0.5f, 0.25f);
        if (kind % 2 == 1) w.emplace<health>(e, 50.0f + r * 50.0f);
        if (kind % 3 == 1) w.emplace<armor>(e, r * 10.0f);
        if (kind % 4 == 3) w.emplace<target>(e, 0.0f);
        if (kind == 5 || kind == 10) w.emplace<frozen>(e, i);
    }
    for (int frame = 0; frame < 100; ++frame) {
        w.view<position, const velocity>(entt::exclude<frozen>).each([](position& p, const velocity& v) { p.x += v.x * 0.016f; p.y += v.y * 0.016f; });
        w.view<const position, const velocity, health, const armor>().each([](const position& p, const velocity& v, health& h, const armor& a) { h.value -= (v.x * v.x + v.y * v.y) / (1.0f + a.value) + p.y * 0.00001f; });
        w.view<const health, const armor, target>().each([](const health& h, const armor& a, target& t) { t.value += h.value * 0.001f + a.value * 0.0001f; });
        w.view<position, const velocity, const health, const armor, const target>().each([](position& p, const velocity& v, const health& h, const armor& a, const target& t) { p.x += (t.value - h.value * 0.0001f) * 0.00001f + a.value * 0.000001f + v.y * 0.0f; });
    }
    long long sum = 0;
    w.view<const position>().each([&](const position& p) { sum += (long long)(p.x * 100.0f) + (long long)(p.y * 100.0f); });
    w.view<const health>().each([&](const health& h) { sum += (long long)(h.value * 100.0f); });
    w.view<const target>().each([&](const target& t) { sum += (long long)(t.value * 100.0f); });
    std::printf("%lld %zu\n", sum, size_t(w.view<entt::entity>().size()));
}
