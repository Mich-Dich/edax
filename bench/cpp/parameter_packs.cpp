// A variadic template with a fold expression.
#include <bit>
#include <cstdint>
#include <cstdio>
#include <type_traits>
static inline uint64_t mix_one(uint64_t h, uint64_t v) { return (h ^ v) * 1099511628211ull; }
template<class T> static inline uint64_t as_u64(const T& v) {
    if constexpr (std::is_same_v<T, double>) return std::bit_cast<uint64_t>(v);
    else if constexpr (std::is_same_v<T, bool>) return v ? 1 : 0;
    else return uint64_t(v);
}
template<class... A> static inline uint64_t mix(uint64_t seed, const A&... values) { uint64_t h = seed; ((h = mix_one(h, as_u64(values))), ...); return h; }
int main() {
    uint64_t h = 14695981039346656037ull;
    for (uint32_t i = 0; i < 20000000; ++i) {
        uint8_t small = uint8_t(i); double x = double(i) * 0.5; bool odd = i % 2 == 1;
        h = mix(h, i, small, x, odd); h = mix(h, small, i, odd, x, h, i);
    }
    std::printf("%llu\n", (unsigned long long)h);
}
