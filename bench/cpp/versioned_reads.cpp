// std::atomic<std::shared_ptr<const table>> (C++20).
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>
struct table { std::vector<uint64_t> values; uint64_t version = 0; };
static std::shared_ptr<const table> make_table(uint64_t version) { auto t = std::make_shared<table>(); t->version = version; for (uint64_t k = 0; k < 64; ++k) t->values.push_back(version * 64 + k); return t; }
int main() {
    std::atomic<std::shared_ptr<const table>> current{make_table(0)}; std::vector<std::thread> readers; std::vector<uint64_t> counts(2); uint64_t published = 0;
    for (uint64_t r = 0; r < 2; ++r) readers.emplace_back([&, r] { uint64_t reads = 0;
        for (uint64_t i = 0; i < 5000000; ++i) { auto t = current.load(); if (t->values[(i + r) % 64] >= t->version * 64) ++reads; } counts[r] = reads; });
    for (uint64_t v = 1; v < 20001; ++v) { current.store(make_table(v)); ++published; }
    uint64_t reads = 0; for (int r = 0; r < 2; ++r) { readers[r].join(); reads += counts[r]; }
    std::printf("%llu %llu\n", (unsigned long long)reads, (unsigned long long)published);
}
