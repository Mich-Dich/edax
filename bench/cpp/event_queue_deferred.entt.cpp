// entt::dispatcher's queue (enqueue, then update) with listeners that fill inboxes; posts from the
// threads into the second one are guarded by a mutex, since the dispatcher isn't thread-safe. Set EDAX_BENCH_INCLUDE
// to the folder with entt/entt.hpp.
#include <entt/entt.hpp>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>
struct damage { uint32_t target, amount; };
struct heal { uint32_t target, amount; };
struct inboxes {
    std::deque<damage> hits, log, arrivals; std::deque<heal> heals;
    void on_hit(const damage& d) { hits.push_back(d); }
    void on_log(const damage& d) { log.push_back(d); }
    void on_heal(const heal& h) { heals.push_back(h); }
    void on_arrival(const damage& d) { arrivals.push_back(d); }
};
int main() {
    entt::dispatcher r; inboxes in; std::mutex lock;
    r.sink<damage>().connect<&inboxes::on_hit>(in); r.sink<damage>().connect<&inboxes::on_log>(in); r.sink<heal>().connect<&inboxes::on_heal>(in);
    uint64_t hit_sum = 0, log_count = 0, heal_sum = 0; uint32_t seed = 12345;
    for (int frame = 0; frame < 200; ++frame) {
        for (uint32_t k = 0; k < 10000; ++k) { seed = seed * 1664525u + 1013904223u;
            if ((seed >> 30) == 0) r.enqueue<heal>(k, (seed >> 8) & 255); else r.enqueue<damage>(k, (seed >> 8) & 255); }
        r.update();
        while (!in.hits.empty()) { hit_sum += in.hits.front().amount; in.hits.pop_front(); }
        while (!in.log.empty()) { ++log_count; in.log.pop_front(); }
        while (!in.heals.empty()) { heal_sum += in.heals.front().amount + in.heals.front().target % 3; in.heals.pop_front(); }
    }
    entt::dispatcher r2; r2.sink<damage>().connect<&inboxes::on_arrival>(in);
    std::atomic<uint32_t> done{0}; std::vector<std::thread> ts;
    for (uint32_t t = 0; t < 2; ++t) ts.emplace_back([&, t] { for (uint32_t k = 0; k < 500000; ++k) { std::lock_guard<std::mutex> g(lock); r2.enqueue<damage>(t, k & 255); } done.fetch_add(1, std::memory_order_release); });
    uint64_t cross = 0; bool last = false;
    while (!last) {
        last = done.load(std::memory_order_acquire) == 2;
        { std::lock_guard<std::mutex> g(lock); r2.update(); }
        while (!in.arrivals.empty()) { cross += in.arrivals.front().amount; in.arrivals.pop_front(); }
    }
    for (auto& t : ts) t.join();
    std::printf("%llu %llu %llu %llu\n", (unsigned long long)hit_sum, (unsigned long long)log_count, (unsigned long long)heal_sum, (unsigned long long)cross);
}
