// std::exchange, std::swap and moves.
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>
struct slot { std::string name; std::vector<uint32_t> pending; std::optional<uint64_t> job; };
int main() {
    std::vector<slot> slots; for (uint32_t i = 0; i < 1000; ++i) slots.push_back(slot{"slot number " + std::to_string(i) + " with a long name", {}, {}});
    uint32_t seed = 12345; uint64_t total = 0; std::string spare = "a spare name that lives on the heap";
    for (uint32_t i = 0; i < 20000000; ++i) {
        seed = seed * 1664525u + 1013904223u; size_t at = (seed >> 12) % 1000; slot& s = slots[at];
        switch ((seed >> 24) % 4) {
            case 0: s.pending.push_back(i); break;
            case 1: { std::vector<uint32_t> done = std::exchange(s.pending, {}); total += done.size(); break; }
            case 2: spare = std::exchange(s.name, std::move(spare)); break;
            default: if (auto old = std::exchange(s.job, uint64_t(i))) total += *old & 1;
        }
        if (i % 64 == 0) std::swap(spare, slots[(at + 1) % 1000].name);
    }
    for (const slot& s : slots) total += s.name.size() + s.pending.size();
    std::printf("%llu %zu\n", (unsigned long long)total, spare.size());
}
