// A router in plain C++: posts go into a mutex-guarded queue; deliver swaps it out and copies each
// event into every inbox (a deque) of its type.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <variant>
#include <vector>
struct damage { uint32_t target, amount; };
struct heal { uint32_t target, amount; };
using event = std::variant<damage, heal>;
struct router {
    std::mutex lock; std::vector<event> pending, delivering;
    std::vector<std::deque<damage>*> damage_inboxes; std::vector<std::deque<heal>*> heal_inboxes;
    template<class E> void post(E e) { std::lock_guard<std::mutex> g(lock); pending.push_back(e); }
    size_t deliver() {
        { std::lock_guard<std::mutex> g(lock); std::swap(pending, delivering); }
        for (const event& e : delivering) {
            if (auto d = std::get_if<damage>(&e)) { for (auto* in : damage_inboxes) in->push_back(*d); }
            else { const heal& h = std::get<heal>(e); for (auto* in : heal_inboxes) in->push_back(h); }
        }
        size_t n = delivering.size(); delivering.clear(); return n;
    }
};
int main() {
    router r; std::deque<damage> hits, log; std::deque<heal> heals;
    r.damage_inboxes = {&hits, &log}; r.heal_inboxes = {&heals};
    uint64_t hit_sum = 0, log_count = 0, heal_sum = 0; uint32_t seed = 12345;
    for (int frame = 0; frame < 200; ++frame) {
        for (uint32_t k = 0; k < 10000; ++k) { seed = seed * 1664525u + 1013904223u;
            if ((seed >> 30) == 0) r.post(heal{k, (seed >> 8) & 255}); else r.post(damage{k, (seed >> 8) & 255}); }
        r.deliver();
        while (!hits.empty()) { hit_sum += hits.front().amount; hits.pop_front(); }
        while (!log.empty()) { ++log_count; log.pop_front(); }
        while (!heals.empty()) { heal_sum += heals.front().amount + heals.front().target % 3; heals.pop_front(); }
    }
    router r2; std::deque<damage> arrivals; r2.damage_inboxes = {&arrivals};
    std::atomic<uint32_t> done{0}; std::vector<std::thread> ts;
    for (uint32_t t = 0; t < 2; ++t) ts.emplace_back([&r2, &done, t] { for (uint32_t k = 0; k < 500000; ++k) r2.post(damage{t, k & 255}); done.fetch_add(1, std::memory_order_release); });
    uint64_t cross = 0; bool last = false;
    while (!last) {
        last = done.load(std::memory_order_acquire) == 2; r2.deliver();
        while (!arrivals.empty()) { cross += arrivals.front().amount; arrivals.pop_front(); }
    }
    for (auto& t : ts) t.join();
    std::printf("%llu %llu %llu %llu\n", (unsigned long long)hit_sum, (unsigned long long)log_count, (unsigned long long)heal_sum, (unsigned long long)cross);
}
