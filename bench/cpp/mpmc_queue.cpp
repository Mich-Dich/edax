// A bounded queue on std::mutex and two std::condition_variables.
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>
struct queue {
    std::mutex m; std::condition_variable not_full, not_empty; std::deque<uint64_t> q; bool closed = false;
    void send(uint64_t v) { std::unique_lock g(m); not_full.wait(g, [&] { return q.size() < 1024; }); q.push_back(v); g.unlock(); not_empty.notify_one(); }
    bool receive(uint64_t& v) { std::unique_lock g(m); not_empty.wait(g, [&] { return !q.empty() || closed; }); if (q.empty()) return false;
        v = q.front(); q.pop_front(); g.unlock(); not_full.notify_one(); return true; }
    void close() { { std::lock_guard g(m); closed = true; } not_empty.notify_all(); } };
int main() {
    queue q; std::vector<std::thread> producers, consumers; std::vector<uint64_t> sums(3);
    for (uint64_t p = 0; p < 3; ++p) producers.emplace_back([&, p] { for (uint64_t i = 0; i < 2000000; ++i) q.send(i * 3 + p); });
    for (int c = 0; c < 3; ++c) consumers.emplace_back([&, c] { uint64_t v, s = 0; while (q.receive(v)) s += v; sums[c] = s; });
    for (auto& t : producers) t.join(); q.close(); for (auto& t : consumers) t.join();
    std::printf("%llu\n", (unsigned long long)(sums[0] + sums[1] + sums[2]));
}
