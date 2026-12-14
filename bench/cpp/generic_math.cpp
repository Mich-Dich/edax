// The same generic vector template in C++.
#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>
template<class T, size_t N> struct vec {
    std::array<T, N> v{};
    T dot(const vec& o) const { T s = v[0] * o.v[0]; for (size_t i = 1; i < N; ++i) s += v[i] * o.v[i]; return s; }
    vec scaled(T k) const { vec r; for (size_t i = 0; i < N; ++i) r.v[i] = v[i] * k; return r; }
    vec plus(const vec& o) const { vec r; for (size_t i = 0; i < N; ++i) r.v[i] = v[i] + o.v[i]; return r; } };
template<class T> vec<T, 3> cross(const vec<T, 3>& a, const vec<T, 3>& b) {
    return vec<T, 3>{{a.v[1] * b.v[2] - a.v[2] * b.v[1], a.v[2] * b.v[0] - a.v[0] * b.v[2], a.v[0] * b.v[1] - a.v[1] * b.v[0]}}; }
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
template<class T> T run(uint32_t rounds) {
    std::vector<vec<T, 3>> ps; uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 2000000; ++i) { vec<T, 3> p; for (size_t k = 0; k < 3; ++k) p.v[k] = T(next(x) % 1000) - T(500); ps.push_back(p); }
    T acc = T(0);
    for (uint32_t r = 0; r < rounds; ++r) for (size_t i = 1; i < ps.size(); ++i) {
        vec<T, 3> c = cross(ps[i - 1], ps[i]); vec<T, 3> d = c.plus(ps[i].scaled(T(0.5))); acc += d.dot(ps[i - 1]) * T(0.001); }
    return acc; }
int main() { float a = run<float>(10); double b = run<double>(10); std::printf("%lld %lld\n", (long long)a, (long long)b); }
