// std::tuple of references, structured bindings.
#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <tuple>
#include <vector>
struct world {
    std::vector<float> positions, speeds;
    std::tuple<std::vector<float>&, const std::vector<float>&> positions_and_speeds() { return {positions, speeds}; }
    std::tuple<float, float> bounds() const { float lo = FLT_MAX, hi = -FLT_MAX; for (float p : positions) { lo = p < lo ? p : lo; hi = p > hi ? p : hi; } return {lo, hi}; }
};
int main() {
    world w; std::vector<std::tuple<uint32_t, double>> scores; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 1000000; ++i) { seed = seed * 1664525u + 1013904223u; w.positions.push_back(float(seed >> 20)); w.speeds.push_back(float((seed >> 8) & 15) * 0.125f); scores.emplace_back(i, double(seed >> 24)); }
    double total = 0;
    for (uint32_t pass = 0; pass < 60; ++pass) {
        { auto [positions, speeds] = w.positions_and_speeds(); for (size_t i = 0; i < positions.size(); ++i) positions[i] += speeds[i]; }
        auto [lo, hi] = w.bounds(); total += double(hi - lo);
        for (auto& [id, score] : scores) { score = score * 0.5 + double(id & 7); id ^= pass; }
        for (const auto& [id, score] : scores) if (id % 4 == 0) total += score;
    }
    std::printf("%lld\n", (long long)total);
}
