// Boost.Variant2: the shapes stored by value, dispatched with visit (compared with an Edax enum and match).
#include <boost/variant2/variant.hpp>
#include <cstdint>
#include <cstdio>
#include <vector>
struct circle { double r; double area() const { return 3.0 * r * r; } };
struct square { double side; double area() const { return side * side; } };
struct triangle { double b, h; double area() const { return 0.5 * b * h; } };
using shape = boost::variant2::variant<circle, square, triangle>;
int main() {
    std::vector<shape> shapes;
    uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 1000000; ++i) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        double v = double(x % 100);
        switch (x % 3) {
        case 0: shapes.push_back(circle{v}); break;
        case 1: shapes.push_back(square{v}); break;
        default: shapes.push_back(triangle{v, 2.0}); break;
        }
    }
    double total = 0.0;
    for (int pass = 0; pass < 100; ++pass)
        for (auto& s : shapes) total += boost::variant2::visit([](auto& v) { return v.area(); }, s);
    std::printf("%llu\n", (unsigned long long)total);
}
