// Virtual functions, a base call and dynamic_cast.
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
struct shape { double scale = 1.0; virtual ~shape() = default; virtual double area() const = 0;
    virtual double weight() const { return area() * scale; } double scaled_area() const { return area() * scale + 1.0; } };
struct circle final : shape { double radius = 0.0; double area() const override { return 3.0 * radius * radius; } };
struct polygon : shape { double side = 0.0; uint32_t sides = 3; double area() const override { return side * side * double(sides) * 0.25; }
    double weight() const override { return shape::weight() + 0.5; } };
struct square final : polygon { double area() const override { return side * side; } };
int main() {
    std::vector<std::unique_ptr<shape>> all; all.reserve(1000000); uint32_t seed = 12345;
    for (uint32_t i = 0; i < 1000000; ++i) {
        seed = seed * 1664525u + 1013904223u; double v = double(seed >> 8) / 16777216.0 + 0.5; uint32_t kind = (seed >> 28) % 3;
        if (kind == 0) { auto c = std::make_unique<circle>(); c->radius = v; c->scale = 2.0; all.push_back(std::move(c)); }
        else if (kind == 1) { auto p = std::make_unique<polygon>(); p->side = v; p->sides = 5 + i % 4; all.push_back(std::move(p)); }
        else { auto q = std::make_unique<square>(); q->side = v; q->scale = 0.5; all.push_back(std::move(q)); }
    }
    double total = 0.0; uint64_t polygons = 0;
    for (int round = 0; round < 40; ++round) for (auto& s : all) {
        total += s->area() + s->weight() + s->scaled_area();
        if (auto* p = dynamic_cast<polygon*>(s.get())) polygons += p->sides;
    }
    std::printf("%lld %llu\n", (long long)total, (unsigned long long)polygons);
}
