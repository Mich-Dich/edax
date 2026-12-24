// Rvalue-qualified methods returning the object by move.
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>
struct query {
    std::vector<std::pair<uint32_t, uint32_t>> filters; uint32_t most = 0;
    query where(uint32_t c, uint32_t v) && { filters.emplace_back(c, v); return std::move(*this); }
    query limit(uint32_t n) && { most = n; return std::move(*this); }
    uint64_t finish() && { uint64_t h = most; for (auto [c, v] : filters) h = h * 31 + (c ^ v); return h; }
};
struct ticket { uint64_t id; explicit ticket(uint64_t i) : id(i) {} ticket(ticket&&) = default; uint64_t redeem() && { return id & 15; } };
static ticket stamp(ticket t) { return ticket(std::move(t).redeem() + 1); }
int main() {
    uint64_t total = 0;
    for (uint32_t i = 0; i < 10000000; ++i) total += query{}.where(1, i).where(2, i >> 3).limit(i & 63).where(3, 7).finish();
    for (uint64_t i = 0; i < 20000000; ++i) total += stamp(ticket(i)).redeem();
    std::printf("%llu\n", (unsigned long long)total);
}
