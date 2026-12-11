// Without Boost: a bounded queue on std::mutex and two std::condition_variables.
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
struct channel {
    std::mutex m; std::condition_variable not_full, not_empty; std::deque<uint64_t> q; size_t cap = 1024;
    void send(uint64_t v) { std::unique_lock l(m); not_full.wait(l, [&] { return q.size() < cap; }); q.push_back(v); l.unlock(); not_empty.notify_one(); }
    uint64_t receive() { std::unique_lock l(m); not_empty.wait(l, [&] { return !q.empty(); }); uint64_t v = q.front(); q.pop_front(); l.unlock(); not_full.notify_one(); return v; }
};
int main() {
    channel ch;
    std::thread a([&] { for (uint64_t i = 0; i < 2000000; ++i) ch.send(i); });
    std::thread b([&] { for (uint64_t i = 0; i < 2000000; ++i) ch.send(i * 2); });
    uint64_t sum = 0;
    for (int n = 0; n < 4000000; ++n) sum += ch.receive();
    a.join(); b.join();
    std::printf("%llu\n", (unsigned long long)sum);
}
