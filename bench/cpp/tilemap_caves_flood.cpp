// The same caves, flood fill and autotile masks on std::vector.
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t side = 2048;
    std::vector<uint8_t> tiles(side * side, 1); uint32_t seed = 555;
    for (size_t r = 1; r < side - 1; ++r) for (size_t c = 1; c < side - 1; ++c) { seed = seed * 1664525u + 1013904223u; tiles[r * side + c] = (seed >> 8) % 100 < 45 ? 1 : 0; }
    std::vector<uint8_t> next(side * side, 1);
    for (uint32_t round = 0; round < 6; ++round) {
        for (size_t r = 1; r < side - 1; ++r) for (size_t c = 1; c < side - 1; ++c) {
            size_t at = r * side + c;
            uint32_t walls = uint32_t(tiles[at - side - 1]) + tiles[at - side] + tiles[at - side + 1] + tiles[at - 1] + tiles[at + 1] + tiles[at + side - 1] + tiles[at + side] + tiles[at + side + 1];
            next[at] = (walls >= 5 || (walls == 4 && tiles[at] == 1)) ? 1 : 0;
        }
        for (size_t i = 0; i < side * side; ++i) tiles[i] = next[i];
    }
    std::vector<uint32_t> region(side * side, 0), stack; uint32_t regions = 0; uint64_t largest = 0;
    for (size_t start = 0; start < side * side; ++start) {
        if (tiles[start] != 0 || region[start] != 0) continue;
        ++regions; uint64_t size = 0; region[start] = regions; stack.push_back(uint32_t(start));
        while (!stack.empty()) {
            size_t at = stack.back(); stack.pop_back(); ++size;
            if (tiles[at - side] == 0 && region[at - side] == 0) { region[at - side] = regions; stack.push_back(uint32_t(at - side)); }
            if (tiles[at + side] == 0 && region[at + side] == 0) { region[at + side] = regions; stack.push_back(uint32_t(at + side)); }
            if (tiles[at - 1] == 0 && region[at - 1] == 0) { region[at - 1] = regions; stack.push_back(uint32_t(at - 1)); }
            if (tiles[at + 1] == 0 && region[at + 1] == 0) { region[at + 1] = regions; stack.push_back(uint32_t(at + 1)); }
        }
        if (size > largest) largest = size;
    }
    uint64_t check = 0;
    for (size_t r = 1; r < side - 1; ++r) for (size_t c = 1; c < side - 1; ++c) {
        size_t at = r * side + c;
        if (tiles[at] == 0) continue;
        uint64_t mask = uint64_t(tiles[at - side]) | (uint64_t(tiles[at + 1]) << 1) | (uint64_t(tiles[at + side]) << 2) | (uint64_t(tiles[at - 1]) << 3);
        check = check * 31 + mask;
    }
    std::printf("%u %llu %llu\n", regions, (unsigned long long)largest, (unsigned long long)check);
}
