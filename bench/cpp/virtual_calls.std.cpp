// Virtual functions through std::unique_ptr.
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
struct shape { virtual ~shape() = default; virtual double area() const = 0; };
struct circle : shape { double r; explicit circle(double r) : r(r) {} double area() const override { return 3.0 * r * r; } };
struct square : shape { double side; explicit square(double s) : side(s) {} double area() const override { return side * side; } };
struct triangle : shape { double b, h; triangle(double b, double h) : b(b), h(h) {} double area() const override { return 0.5 * b * h; } };
int main() {
    std::vector<std::unique_ptr<shape>> shapes;
    uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 1000000; ++i) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        double v = double(x % 100);
        switch (x % 3) {
        case 0: shapes.push_back(std::make_unique<circle>(v)); break;
        case 1: shapes.push_back(std::make_unique<square>(v)); break;
        default: shapes.push_back(std::make_unique<triangle>(v, 2.0)); break;
        }
    }
    double total = 0.0;
    for (int pass = 0; pass < 100; ++pass)
        for (auto& s : shapes) total += s->area();
    std::printf("%llu\n", (unsigned long long)total);
}
