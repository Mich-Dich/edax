// C++20 concepts on operators; meters is a struct with operators.
#include <concepts>
#include <cstdint>
#include <cstdio>
#include <vector>
struct vec2 { float x = 0, y = 0; vec2 operator+(const vec2& o) const { return {x + o.x, y + o.y}; } vec2 operator*(float k) const { return {x * k, y * k}; } float size() const { return x * x + y * y; } };
struct meters { float v = 0; meters operator+(meters o) const { return {v + o.v}; } meters operator*(float k) const { return {v * k}; } meters& operator+=(meters o) { v += o.v; return *this; } meters& operator*=(float k) { v *= k; return *this; } };
template<class V> concept blendable = requires(V a, V b, float k) { { a + b } -> std::same_as<V>; { a * k } -> std::same_as<V>; };
template<blendable V> V bezier(V a, V b, V c, V d, float t) { float s = 1.0f - t; return a * (s * s * s) + b * (3.0f * s * s * t) + c * (3.0f * s * t * t) + d * (t * t * t); }
template<class M> float total_size(const std::vector<M>& items) { float sum = 0; for (const M& m : items) sum += m.size(); return sum; }
int main() {
    float plain = 0, sizes = 0; meters length; std::vector<vec2> points; points.reserve(1000);
    for (uint32_t round = 0; round < 40000; ++round) {
        float k = float(round % 17); points.clear();
        for (uint32_t i = 0; i < 1000; ++i) {
            float t = float(i) * 0.001f;
            plain += bezier(0.0f, k, 2.0f, 1.0f, t);
            length += bezier(meters{k}, meters{3.0f}, meters{1.0f}, meters{2.0f}, t);
            points.push_back(bezier(vec2{k, 0}, vec2{1, 2}, vec2{3, k}, vec2{1, 1}, t));
        }
        sizes += total_size(points); plain *= 0.5f; length *= 0.5f;
    }
    std::printf("%lld %lld %lld\n", (long long)(plain * 100.0f), (long long)(length.v * 100.0f), (long long)sizes);
}
