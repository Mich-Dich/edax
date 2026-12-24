// A class template with virtual functions and std::optional.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <vector>
template<class T> struct source {
    virtual ~source() = default;
    virtual std::optional<T> next() = 0;
    virtual T next_or(T fallback) { return next().value_or(fallback); }
    virtual void skip(uint32_t count) { for (uint32_t i = 0; i < count; ++i) (void)next(); }
};
struct counter final : source<uint64_t> { uint64_t at = 0, end; explicit counter(uint64_t e) : end(e) {}
    std::optional<uint64_t> next() override { if (at == end) return std::nullopt; return ++at; } };
struct random_source final : source<uint64_t> { uint64_t state; uint32_t left; random_source(uint64_t s, uint32_t l) : state(s), left(l) {}
    std::optional<uint64_t> next() override { if (left == 0) return std::nullopt; --left; state ^= state << 13; state ^= state >> 7; state ^= state << 17; return state & 1023; }
    void skip(uint32_t count) override { left = count > left ? 0 : left - count; } };
struct every_other final : source<uint64_t> { std::unique_ptr<source<uint64_t>> from; explicit every_other(std::unique_ptr<source<uint64_t>> f) : from(std::move(f)) {}
    std::optional<uint64_t> next() override { from->skip(1); return from->next(); } };
static uint64_t drain(source<uint64_t>& s) {
    uint64_t sum = 0; s.skip(3); sum += s.next_or(7);
    while (auto v = s.next()) sum += *v;
    return sum + s.next_or(5);
}
int main() {
    uint64_t total = 0;
    for (uint64_t round = 0; round < 60; ++round) {
        std::vector<std::unique_ptr<source<uint64_t>>> all;
        all.push_back(std::make_unique<counter>(400000 + round));
        all.push_back(std::make_unique<random_source>(round + 1, 400000));
        all.push_back(std::make_unique<every_other>(std::make_unique<counter>(600000)));
        for (auto& s : all) total += drain(*s);
    }
    std::printf("%llu\n", (unsigned long long)total);
}
