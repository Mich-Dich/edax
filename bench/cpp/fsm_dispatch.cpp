// The same data machine in C++: transitions in a table, conditions tested in order (the rules of
// std::fsm::machine::choose_now).
#include <cstdint>
#include <cstdio>
#include <optional>
#include <vector>
enum class compare : uint8_t { is_set, is_not_set, greater, less, at_least, at_most };
struct condition { uint32_t value; compare test; float than; };
struct transition { int from; uint32_t to; std::vector<condition> conditions; std::vector<uint32_t> consumes; };
static bool holds(const condition& c, const float* v) {
    float x = v[c.value];
    switch (c.test) { case compare::is_set: return x != 0.0f; case compare::is_not_set: return x == 0.0f; case compare::greater: return x > c.than;
        case compare::less: return x < c.than; case compare::at_least: return x >= c.than; case compare::at_most: return x <= c.than; }
    return false; }
struct machine {
    std::vector<transition> all; std::vector<std::vector<uint32_t>> from_state; std::vector<uint32_t> any;
    machine(size_t states, std::vector<transition> t) : all(std::move(t)), from_state(states) { for (uint32_t i = 0; i < all.size(); ++i) { if (all[i].from < 0) any.push_back(i); else from_state[all[i].from].push_back(i); } }
    bool all_hold(const transition& t, const float* v) const { for (auto& c : t.conditions) if (!holds(c, v)) return false; return true; }
    std::optional<size_t> choose_now(uint32_t state, const float* v) const {
        for (uint32_t i : from_state[state]) if (all_hold(all[i], v)) return i;
        for (uint32_t i : any) { if (all[i].to == state) continue; if (all_hold(all[i], v)) return i; }
        return std::nullopt; }
    uint32_t take(size_t t, float* v) const { for (uint32_t c : all[t].consumes) v[c] = 0.0f; return all[t].to; }
};
int main() {
    std::vector<transition> ways = {
        {0, 1, {{0, compare::greater, 0.1f}}, {}}, {0, 3, {{1, compare::less, 2.0f}}, {}}, {1, 0, {{0, compare::at_most, 0.1f}}, {}},
        {1, 2, {{0, compare::greater, 0.6f}}, {}}, {1, 3, {{1, compare::less, 2.0f}}, {}}, {2, 1, {{0, compare::at_most, 0.6f}}, {}},
        {2, 3, {{1, compare::less, 2.0f}}, {}}, {3, 0, {{1, compare::at_least, 2.0f}}, {}},
        {4, 0, {{3, compare::is_not_set, 0.0f}, {2, compare::greater, 0.0f}}, {}}, {-1, 5, {{2, compare::at_most, 0.0f}}, {}},
        {-1, 4, {{3, compare::is_set, 0.0f}, {2, compare::greater, 0.0f}}, {3}}};
    machine m(6, ways);
    const size_t n = 10000; std::vector<uint32_t> states(n, 0); std::vector<float> values;
    for (size_t i = 0; i < n; ++i) { values.push_back(0.0f); values.push_back(10.0f); values.push_back(100.0f); values.push_back(0.0f); }
    uint32_t seed = 12345; uint64_t taken = 0, respawned = 0;
    for (int step = 0; step < 500; ++step) for (size_t i = 0; i < n; ++i) {
        seed = seed * 1664525u + 1013904223u; uint32_t r = seed >> 8; float* v = &values[i * 4];
        v[0] = float(r & 1023) / 1023.0f; v[1] = float((r >> 10) & 1023) / 64.0f;
        if (((r >> 20) & 63) == 0) { v[3] = 1.0f; v[2] = v[2] - 9.0f; }
        if (auto t = m.choose_now(states[i], v)) { states[i] = m.take(*t, v); ++taken; }
        if (states[i] == 5) { states[i] = 0; v[2] = 100.0f; ++respawned; }
    }
    uint64_t count[6] = {}; for (uint32_t s : states) ++count[s];
    std::printf("%llu %llu %llu %llu %llu %llu %llu\n", (unsigned long long)taken, (unsigned long long)respawned, (unsigned long long)count[0], (unsigned long long)count[1], (unsigned long long)count[2], (unsigned long long)count[3], (unsigned long long)count[4]);
}
