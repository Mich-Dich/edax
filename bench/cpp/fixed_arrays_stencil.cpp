// The same life on std::array<std::array<uint8_t, 66>, 66>.
#include <array>
#include <cstdint>
#include <cstdio>
struct boards { std::array<std::array<uint8_t, 66>, 66> now{}, next{}; };
int main() {
    boards b; uint32_t seed = 1234;
    for (size_t r = 1; r < 65; ++r) for (size_t c = 1; c < 65; ++c) { seed = seed * 1664525u + 1013904223u; b.now[r][c] = (seed >> 8) % 100 < 35 ? 1 : 0; }
    uint64_t alive = 0;
    for (uint32_t generation = 0; generation < 20000; ++generation) {
        for (size_t r = 1; r < 65; ++r) for (size_t c = 1; c < 65; ++c) {
            uint8_t around = uint8_t(b.now[r - 1][c - 1] + b.now[r - 1][c] + b.now[r - 1][c + 1] + b.now[r][c - 1] + b.now[r][c + 1] + b.now[r + 1][c - 1] + b.now[r + 1][c] + b.now[r + 1][c + 1]);
            b.next[r][c] = (around == 3 || (around == 2 && b.now[r][c] == 1)) ? 1 : 0;
        }
        for (size_t r = 1; r < 65; ++r) for (size_t c = 1; c < 65; ++c) { b.now[r][c] = b.next[r][c]; alive += b.next[r][c]; }
        if (generation % 500 == 499) {
            seed = seed * 1664525u + 1013904223u;
            size_t r = 1 + size_t(seed >> 8) % 60, c = 1 + size_t(seed >> 14) % 60;
            b.now[r][c + 1] = 1; b.now[r + 1][c + 2] = 1; b.now[r + 2][c] = 1; b.now[r + 2][c + 1] = 1; b.now[r + 2][c + 2] = 1;
        }
    }
    std::printf("%llu\n", (unsigned long long)alive);
}
