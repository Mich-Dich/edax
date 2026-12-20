// Job slots (see jobs.hpp).

#include "edax/jobs.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace edax::jobs {
namespace {

std::mutex              lock;
std::condition_variable freed;
unsigned                slots = std::max(1u, std::thread::hardware_concurrency());
unsigned                taken = 0;

// Takes a slot, unless `give_up` becomes true first (checked whenever a slot is given back or
// `freed` is notified). Returns whether it took one.
bool take(const std::function<bool()>& give_up) {
    std::unique_lock<std::mutex> guard(lock);
    freed.wait(guard, [&] { return taken < slots || (give_up && give_up()); });
    if (taken >= slots) return false;
    ++taken;
    return true;
}

void give_back() {
    {
        std::lock_guard<std::mutex> guard(lock);
        --taken;
    }
    freed.notify_all();
}

} // namespace

void set_limit(unsigned n) {
    {
        std::lock_guard<std::mutex> guard(lock);
        slots = std::max(1u, n);
    }
    freed.notify_all();
}

unsigned limit() {
    std::lock_guard<std::mutex> guard(lock);
    return slots;
}

Slot::Slot() { take(nullptr); }
Slot::~Slot() { give_back(); }

Pause::Pause() { give_back(); }
Pause::~Pause() { take(nullptr); }

void parallel_for(std::size_t count, const std::function<void(std::size_t)>& work) {
    std::atomic<std::size_t> next{0};
    auto run = [&] {
        for (std::size_t i; (i = next.fetch_add(1)) < count;) work(i);
    };
    std::size_t helpers = count > 1 ? std::min<std::size_t>(count - 1, limit()) : 0;
    std::vector<std::thread> pool;
    for (std::size_t h = 0; h < helpers; ++h) {
        pool.emplace_back([&] {
            if (!take([&] { return next.load() >= count; })) return;
            run();
            give_back();
        });
    }
    run();
    {   // helpers still waiting for a slot: there is nothing left for them
        std::lock_guard<std::mutex> guard(lock);
    }
    freed.notify_all();
    for (std::thread& t : pool) t.join();
}

} // namespace edax::jobs
