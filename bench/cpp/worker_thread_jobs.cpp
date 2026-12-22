// The same jobs on a std::thread with a queue of std::function behind a mutex and a condition
// variable; the destructor runs what is left and joins.
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
struct worker {
    std::mutex lock; std::condition_variable wake; std::deque<std::function<void()>> jobs; bool done = false; std::thread thread;
    worker() : thread([this] {
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> held(lock);
                wake.wait(held, [this] { return done || !jobs.empty(); });
                if (jobs.empty()) return;
                job = std::move(jobs.front()); jobs.pop_front();
            }
            job();
        }
    }) {}
    void post(std::function<void()> job) { { std::lock_guard<std::mutex> held(lock); jobs.push_back(std::move(job)); } wake.notify_one(); }
    ~worker() { { std::lock_guard<std::mutex> held(lock); done = true; } wake.notify_one(); thread.join(); }
};
int main() {
    auto total = std::make_shared<std::atomic<uint64_t>>(0);
    {
        worker render;
        for (uint64_t i = 0; i < 2000000; ++i) { auto mine = total; render.post([mine, i] { mine->fetch_add(i & 7, std::memory_order_relaxed); }); }
    }
    std::printf("%llu\n", (unsigned long long)total->load(std::memory_order_relaxed));
}
