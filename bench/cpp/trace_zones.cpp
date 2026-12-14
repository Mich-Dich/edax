// A hand-written recorder like a small Tracy: each zone writes its site and its begin and end time
// (steady_clock) to a per-thread buffer, which a collector moves to a capture; a flag turns it off.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>
struct record { uint32_t site; uint32_t depth; uint64_t begin, end; };
static std::atomic<bool> enabled{false};
thread_local std::vector<record> pending; thread_local uint32_t depth = 0;
static inline uint64_t now() { return uint64_t(std::chrono::steady_clock::now().time_since_epoch().count()); }
struct zone {
    uint32_t site; uint64_t begin; bool on;
    explicit zone(uint32_t s) : site(s), begin(0), on(enabled.load(std::memory_order_relaxed)) { if (on) { begin = now(); ++depth; } }
    ~zone() { if (on) { --depth; pending.push_back({site, depth, begin, now()}); } }
};
struct capture { std::vector<record> zones; void collect() { zones.insert(zones.end(), pending.begin(), pending.end()); pending.clear(); } };
[[gnu::noinline]] static uint64_t work(uint64_t x) { zone z(1); return x * 6364136223846793005ull + 1442695040888963407ull; }
int main() {
    capture c; enabled = true; uint64_t x = 1;
    for (uint32_t i = 0; i < 2500000; ++i) { zone outer(0); x = work(x); if (i % 8192 == 0) c.collect(); }
    c.collect(); size_t recorded = c.zones.size(); enabled = false;
    for (uint32_t i = 0; i < 5000000; ++i) { zone outer(0); x = work(x); }
    std::printf("%zu %llu\n", recorded, (unsigned long long)x);
}
