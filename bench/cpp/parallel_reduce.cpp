// One std::thread per CPU per round, each reducing its share.
#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
struct stats { int64_t sum = 0, low = INT64_MAX, high = -INT64_MAX; };
int main() {
    std::vector<int64_t> data; data.reserve(100000000); uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 100000000; ++i) data.push_back(int64_t(next(x) % 2000001) - 1000000);
    unsigned n = std::thread::hardware_concurrency(); int64_t check = 0;
    for (int round = 0; round < 10; ++round) {
        std::vector<stats> part(n); std::vector<std::thread> ts; size_t per = (data.size() + n - 1) / n;
        for (unsigned t = 0; t < n; ++t) ts.emplace_back([&, t] { stats r; size_t from = t * per, to = std::min(data.size(), from + per);
            for (size_t i = from; i < to; ++i) { r.sum += data[i]; r.low = std::min(r.low, data[i]); r.high = std::max(r.high, data[i]); } part[t] = r; });
        for (auto& t : ts) t.join();
        stats s; for (auto& p : part) { s.sum += p.sum; s.low = std::min(s.low, p.low); s.high = std::max(s.high, p.high); }
        check += s.sum + s.low + s.high;
    }
    std::printf("%lld\n", (long long)check);
}
