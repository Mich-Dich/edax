// A typeid compare before each call, then a direct call.
#include <cstdint>
#include <cstdio>
#include <memory>
#include <typeinfo>
#include <vector>
struct component { virtual ~component() = default; virtual uint64_t update(uint64_t frame) = 0; virtual uint64_t weight() const = 0; };
struct mover final : component { uint64_t at = 0, speed = 1; uint64_t update(uint64_t f) override { at = (at + speed * f) & 0xFFFFF; return at; } uint64_t weight() const override { return at & 7; } };
struct spinner final : component { uint64_t angle = 0; uint64_t update(uint64_t f) override { angle = (angle ^ f) + 3; return angle & 255; } uint64_t weight() const override { return 2; } };
struct timer final : component { uint64_t left = 1000; uint64_t update(uint64_t) override { left = left == 0 ? 1000 : left - 1; return left; } uint64_t weight() const override { return left % 3; } };
int main() {
    std::vector<std::unique_ptr<component>> all; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 1000000; ++i) {
        seed = seed * 1664525u + 1013904223u; uint32_t r = (seed >> 12) % 20;
        if (r == 0) { auto s = std::make_unique<spinner>(); s->angle = i; all.push_back(std::move(s)); }
        else if (r == 1) { auto t = std::make_unique<timer>(); t->left = i % 1000; all.push_back(std::move(t)); }
        else { auto m = std::make_unique<mover>(); m->speed = r; all.push_back(std::move(m)); }
    }
    uint64_t total = 0;
    for (uint64_t frame = 0; frame < 80; ++frame) for (auto& c : all) {
        if (typeid(*c) == typeid(mover)) { mover& m = static_cast<mover&>(*c); total += m.update(frame); total += m.weight(); }
        else { total += c->update(frame); total += c->weight(); }
    }
    std::printf("%llu\n", (unsigned long long)total);
}
