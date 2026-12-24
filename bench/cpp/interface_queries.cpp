// Several abstract bases and dynamic_cast across them.
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
struct module { virtual ~module() = default; virtual uint32_t id() const = 0; };
struct updater { virtual ~updater() = default; virtual uint64_t update(uint64_t frame) = 0; };
struct painter { virtual ~painter() = default; virtual uint64_t paint() const = 0; };
struct physics final : module, updater { uint32_t number; uint64_t steps = 0; explicit physics(uint32_t n) : number(n) {} uint32_t id() const override { return number; } uint64_t update(uint64_t f) override { steps += f; return steps & 15; } };
struct sprite final : module, painter { uint32_t number; explicit sprite(uint32_t n) : number(n) {} uint32_t id() const override { return number; } uint64_t paint() const override { return number & 7; } };
struct widget final : module, updater, painter { uint32_t number; uint64_t seen = 0; explicit widget(uint32_t n) : number(n) {} uint32_t id() const override { return number; } uint64_t update(uint64_t f) override { seen ^= f; return seen & 3; } uint64_t paint() const override { return 5; } };
struct plain final : module { uint32_t number; explicit plain(uint32_t n) : number(n) {} uint32_t id() const override { return number; } };
int main() {
    std::vector<std::unique_ptr<module>> all; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 200000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        switch ((seed >> 12) % 4) {
            case 0: all.push_back(std::make_unique<physics>(i)); break;
            case 1: all.push_back(std::make_unique<sprite>(i)); break;
            case 2: all.push_back(std::make_unique<widget>(i)); break;
            default: all.push_back(std::make_unique<plain>(i));
        }
    }
    uint64_t total = 0;
    for (uint64_t frame = 0; frame < 25; ++frame) for (auto& m : all) {
        total += m->id() & 1;
        if (auto* u = dynamic_cast<updater*>(m.get())) total += u->update(frame);
        if (auto* p = dynamic_cast<painter*>(m.get())) total += p->paint(); else total += 1;
    }
    std::printf("%llu\n", (unsigned long long)total);
}
