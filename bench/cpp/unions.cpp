// A C++ union read through the member written last.
#include <cstdint>
#include <cstdio>
#include <vector>
struct four { uint8_t a, b, c, d; };
union cell { uint32_t word; float number; four bytes; };
int main() {
    const size_t n = 4000000; std::vector<cell> cells; std::vector<uint8_t> tags; uint32_t seed = 12345;
    for (size_t i = 0; i < n; ++i) {
        seed = seed * 1664525u + 1013904223u; uint8_t tag = uint8_t((seed >> 28) % 3); tags.push_back(tag); cell c;
        if (tag == 0) c.word = seed >> 8; else if (tag == 1) c.number = float(seed >> 20); else c.bytes = four{uint8_t(seed), 1, 2, uint8_t(seed >> 9)};
        cells.push_back(c);
    }
    uint64_t words = 0; double numbers = 0.0;
    for (uint32_t pass = 0; pass < 20; ++pass) for (size_t i = 0; i < n; ++i) {
        cell& c = cells[i];
        switch (tags[i]) {
            case 0: { uint32_t w = c.word; words += w; c.word = w ^ pass; break; }
            case 1: { float v = c.number; numbers += v; c.number = v + 1.0f; break; }
            default: { four b = c.bytes; words += uint64_t(b.a) + b.d; c.bytes = four{b.d, b.a, b.b, b.c}; }
        }
    }
    std::printf("%llu %lld\n", (unsigned long long)words, (long long)numbers);
}
