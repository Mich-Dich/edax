// A function template over the concrete shape types (static dispatch, no virtual).
#include <cstdint>
#include <cstdio>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
struct circle { double r; double area() const { return 3.0 * r * r; } };
struct rect { double w, h; double area() const { return w * h; } };
template<class S> double total_area(const std::vector<S>& items) { double t = 0.0; for (auto& s : items) t += s.area(); return t; }
int main() {
    std::vector<circle> circles; std::vector<rect> rects; uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 1000000; ++i) { next(x); circles.push_back({double(x % 100)}); rects.push_back({double(x % 37), double(x % 53)}); }
    double total = 0.0; for (int pass = 0; pass < 50; ++pass) total += total_area(circles) + total_area(rects);
    std::printf("%llu\n", (unsigned long long)total);
}
