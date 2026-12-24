// The same tests written as if and abort.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
struct grid {
    std::vector<uint16_t> tiles; uint32_t width, height;
    void check(uint32_t x, uint32_t y) const { if (!(x < width && y < height)) { std::fprintf(stderr, "tile (%u, %u) is outside of %u x %u\n", x, y, width, height); std::abort(); } }
    uint16_t at(uint32_t x, uint32_t y) const { check(x, y); return tiles[y * width + x]; }
    void put(uint32_t x, uint32_t y, uint16_t tile) { check(x, y); if (!(tile < 1000)) { std::fprintf(stderr, "tile %u is not in the atlas\n", tile); std::abort(); } tiles[y * width + x] = tile; }
};
int main() {
    grid g{std::vector<uint16_t>(512 * 512, 1), 512, 512}; uint64_t sum = 0;
    for (uint32_t pass = 0; pass < 150; ++pass) {
        for (uint32_t y = 1; y < 511; ++y) for (uint32_t x = 1; x < 511; ++x) {
            uint16_t around = uint16_t(g.at(x - 1, y) + g.at(x, y - 1));
            g.put(x, y, uint16_t(uint16_t(around + uint16_t(x + pass)) % 1000));
        }
        sum += g.at(pass, 300);
    }
    std::printf("%llu\n", (unsigned long long)sum);
}
