// The same flow fields and agents on std::vector.
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t side = 512;
    std::vector<uint8_t> wall(side * side, 1); uint32_t seed = 9001;
    for (size_t r = 1; r < side - 1; ++r) for (size_t c = 1; c < side - 1; ++c) { seed = seed * 1664525u + 1013904223u; wall[r * side + c] = (seed >> 8) % 100 < 20 ? 1 : 0; }
    std::vector<uint32_t> distance(side * side, 0), queue, agents; std::vector<uint8_t> direction(side * side, 4);
    uint64_t arrived = 0, walked = 0, reached = 0;
    for (uint32_t round = 0; round < 4; ++round) {
        size_t goal;
        for (;;) { seed = seed * 1664525u + 1013904223u; goal = size_t(seed >> 8) % (side * side); if (wall[goal] == 0) break; }
        for (size_t i = 0; i < side * side; ++i) distance[i] = 0xffffffffu;
        queue.clear(); queue.push_back(uint32_t(goal)); distance[goal] = 0;
        for (size_t head = 0; head < queue.size(); ++head) {
            size_t at = queue[head]; uint32_t next = distance[at] + 1;
            if (wall[at - side] == 0 && distance[at - side] == 0xffffffffu) { distance[at - side] = next; queue.push_back(uint32_t(at - side)); }
            if (wall[at + side] == 0 && distance[at + side] == 0xffffffffu) { distance[at + side] = next; queue.push_back(uint32_t(at + side)); }
            if (wall[at - 1] == 0 && distance[at - 1] == 0xffffffffu) { distance[at - 1] = next; queue.push_back(uint32_t(at - 1)); }
            if (wall[at + 1] == 0 && distance[at + 1] == 0xffffffffu) { distance[at + 1] = next; queue.push_back(uint32_t(at + 1)); }
        }
        reached += queue.size();
        for (size_t r = 1; r < side - 1; ++r) for (size_t c = 1; c < side - 1; ++c) {
            size_t at = r * side + c; uint32_t best = distance[at]; uint8_t way = 4;
            if (distance[at - side] < best) { best = distance[at - side]; way = 0; }
            if (distance[at + side] < best) { best = distance[at + side]; way = 1; }
            if (distance[at - 1] < best) { best = distance[at - 1]; way = 2; }
            if (distance[at + 1] < best) { best = distance[at + 1]; way = 3; }
            direction[at] = way;
        }
        agents.clear();
        while (agents.size() < 50000) { seed = seed * 1664525u + 1013904223u; size_t at = size_t(seed >> 8) % (side * side); if (wall[at] == 0) agents.push_back(uint32_t(at)); }
        for (uint32_t step = 0; step < 200; ++step) for (size_t a = 0; a < agents.size(); ++a) {
            size_t at = agents[a]; uint8_t way = direction[at];
            if (way == 4) continue;
            size_t to = way == 0 ? at - side : way == 1 ? at + side : way == 2 ? at - 1 : at + 1;
            agents[a] = uint32_t(to); ++walked;
        }
        for (uint32_t at : agents) if (size_t(at) == goal) ++arrived;
    }
    std::printf("%llu %llu %llu\n", (unsigned long long)reached, (unsigned long long)walked, (unsigned long long)arrived);
}
