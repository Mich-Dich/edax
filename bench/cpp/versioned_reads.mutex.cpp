// A std::shared_ptr behind a std::shared_mutex (readers take a shared lock to copy it).
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <vector>
struct table { std::vector<uint64_t> values; uint64_t version = 0; };
static std::shared_ptr<const table> make_table(uint64_t version) { auto t = std::make_shared<table>(); t->version = version; for (uint64_t k = 0; k < 64; ++k) t->values.push_back(version * 64 + k); return t; }
int main() {
    std::shared_mutex lock; std::shared_ptr<const table> current = make_table(0); std::vector<std::thread> readers; std::vector<uint64_t> counts(2); uint64_t published = 0;
    for (uint64_t r = 0; r < 2; ++r) readers.emplace_back([&, r] { uint64_t reads = 0;
        for (uint64_t i = 0; i < 5000000; ++i) { std::shared_ptr<const table> t; { std::shared_lock g(lock); t = current; } if (t->values[(i + r) % 64] >= t->version * 64) ++reads; } counts[r] = reads; });
    for (uint64_t v = 1; v < 20001; ++v) { auto next = make_table(v); std::unique_lock g(lock); current = std::move(next); ++published; }
    uint64_t reads = 0; for (int r = 0; r < 2; ++r) { readers[r].join(); reads += counts[r]; }
    std::printf("%llu %llu\n", (unsigned long long)reads, (unsigned long long)published);
}
