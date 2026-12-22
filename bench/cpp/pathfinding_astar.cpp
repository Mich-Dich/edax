// The same A* with std::priority_queue (smallest key first) and the same (f, cell) keys.
#include <cstdint>
#include <cstdio>
#include <functional>
#include <queue>
#include <vector>
static uint64_t distance(size_t a, size_t b, size_t side) {
    size_t ar = a / side, ac = a % side, br = b / side, bc = b % side;
    return uint64_t((ar > br ? ar - br : br - ar) + (ac > bc ? ac - bc : bc - ac));
}
int main() {
    const size_t side = 512;
    std::vector<uint8_t> wall(side * side, 0);
    uint32_t seed = 2024;
    for (size_t i = 0; i < side * side; ++i) { seed = seed * 1664525u + 1013904223u; if ((seed >> 8) % 100 < 28) wall[i] = 1; }
    std::vector<uint32_t> cost(side * side, 0), stamp(side * side, 0);
    uint64_t total = 0, found = 0, expanded = 0;
    for (uint32_t query = 1; query < 301; ++query) {
        size_t from, to;
        for (;;) { seed = seed * 1664525u + 1013904223u; from = size_t(seed >> 8) % (side * side); if (!wall[from]) break; }
        for (;;) { seed = seed * 1664525u + 1013904223u; to = size_t(seed >> 8) % (side * side); if (!wall[to]) break; }
        std::priority_queue<uint64_t, std::vector<uint64_t>, std::greater<uint64_t>> open;
        cost[from] = 0; stamp[from] = query;
        open.push((distance(from, to, side) << 32) | uint64_t(from));
        while (!open.empty()) {
            uint64_t top = open.top(); open.pop();
            size_t at = size_t(top & 0xffffffffu);
            uint64_t here = cost[at];
            if ((top >> 32) > here + distance(at, to, side)) continue;
            ++expanded;
            if (at == to) { total += here; ++found; break; }
            size_t r = at / side, c = at % side;
            for (uint32_t k = 0; k < 4; ++k) {
                if ((k == 0 && r == 0) || (k == 1 && r + 1 == side) || (k == 2 && c == 0) || (k == 3 && c + 1 == side)) continue;
                size_t next = k == 0 ? at - side : k == 1 ? at + side : k == 2 ? at - 1 : at + 1;
                if (wall[next]) continue;
                uint32_t step = cost[at] + 1;
                if (stamp[next] != query || step < cost[next]) {
                    stamp[next] = query; cost[next] = step;
                    open.push(((uint64_t(step) + distance(next, to, side)) << 32) | uint64_t(next));
                }
            }
        }
    }
    std::printf("%llu %llu %llu\n", (unsigned long long)total, (unsigned long long)found, (unsigned long long)expanded);
}
