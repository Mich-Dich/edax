// std::variant with get_if and nested ifs, in the order of the patterns.
#include <cstdint>
#include <cstdio>
#include <variant>
#include <vector>
enum class mode : uint8_t { menu, playing, paused };
enum class button : uint8_t { left, right, middle };
struct key_press { uint32_t key; bool shift; }; struct click { button which; int32_t x, y; }; struct wheel { int32_t by; }; struct tick {};
using event = std::variant<key_press, click, wheel, tick>;
static int64_t score(mode m, const event& e) {
    switch (e.index()) {
        case 0: { const key_press& k = *std::get_if<0>(&e);
            if (m == mode::menu) return k.key <= 9 && !k.shift ? 1 : int64_t(k.key) + 2;
            if (m == mode::playing) return k.key > 90 ? (k.shift ? 40 : 20) : -1;
            return 0; }
        case 1: { const click& c = *std::get_if<1>(&e);
            if (m == mode::playing) { if (c.which == button::left && c.x > c.y) return c.x - c.y; if (c.which == button::right) return 7; return -1; }
            return m == mode::paused ? 0 : -1; }
        case 2: return int64_t(std::get_if<2>(&e)->by) * 3;
        default: return m == mode::paused ? 0 : 1;
    }
}
int main() {
    std::vector<event> events; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 2000000; ++i) {
        seed = seed * 1664525u + 1013904223u; uint32_t r = seed >> 8, k = r % 8;
        if (k <= 2) events.push_back(key_press{(r >> 4) % 128, (r >> 12) % 2 == 0});
        else if (k <= 5) events.push_back(click{button((r >> 4) % 3), int32_t((r >> 6) % 1920), int32_t((r >> 9) % 1080)});
        else if (k == 6) events.push_back(wheel{int32_t((r >> 4) % 7) - 3});
        else events.push_back(tick{});
    }
    int64_t total = 0; uint64_t far = 0;
    for (uint32_t pass = 0; pass < 25; ++pass) {
        uint32_t at = pass;
        for (const event& e : events) {
            uint32_t k = at % 5; mode m = k == 0 ? mode::menu : k == 4 ? mode::paused : mode::playing;
            total += score(m, e);
            if (auto* c = std::get_if<click>(&e); c && c->x > 1900) ++far;
            ++at;
        }
    }
    std::printf("%lld %llu\n", (long long)total, (unsigned long long)far);
}
