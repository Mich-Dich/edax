// Templates with nested `using element`.
#include <cstdint>
#include <cstdio>
#include <optional>
struct numbers { using element = uint32_t; uint32_t at = 0, end = 0; std::optional<uint32_t> next() { if (at >= end) return std::nullopt; return ++at; } };
template<class S> struct squares { using element = uint64_t; S from; std::optional<uint64_t> next() { if (auto v = from.next()) return uint64_t(*v) * uint64_t(*v); return std::nullopt; } };
template<class S> struct odd_only { using element = typename S::element; S from; std::optional<element> next() { while (auto v = from.next()) if (*v & 1) return *v; return std::nullopt; } };
template<class S> typename S::element fold(S& items, typename S::element start) { auto out = start; while (auto v = items.next()) out = (out ^ *v) * 31; return out; }
int main() {
    uint64_t total = 0;
    for (uint32_t round = 0; round < 20; ++round) {
        odd_only<squares<numbers>> s{{{0, 10000000 + round}}};
        total = total * 7 + fold(s, uint64_t(1));
    }
    std::printf("%llu\n", (unsigned long long)total);
}
