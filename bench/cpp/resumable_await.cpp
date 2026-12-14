// C++20 coroutines: a lazily started task polled from outside, awaiting countdowns.
#include <coroutine>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <vector>
struct countdown;
struct task {
    struct promise_type {
        uint64_t value = 0; countdown* waiting = nullptr;
        task get_return_object() { return task{std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() noexcept { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_value(uint64_t v) { value = v; }
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> h;
    explicit task(std::coroutine_handle<promise_type> handle) : h(handle) {}
    task(task&& o) noexcept : h(o.h) { o.h = {}; }
    ~task() { if (h) h.destroy(); }
    std::optional<uint64_t> poll();
};
struct countdown {
    uint32_t left; uint64_t value; task::promise_type* owner = nullptr;
    bool await_ready() { if (left == 0) return true; --left; return false; }
    void await_suspend(std::coroutine_handle<task::promise_type> h) { owner = &h.promise(); owner->waiting = this; }
    uint64_t await_resume() { return value; }
};
std::optional<uint64_t> task::poll() {
    auto& p = h.promise();
    if (p.waiting) { if (p.waiting->left > 0) { --p.waiting->left; return std::nullopt; } p.waiting = nullptr; }
    h.resume();
    if (h.done()) return p.value;
    return std::nullopt;
}
static task worker(uint64_t id) {
    uint64_t sum = 0;
    for (uint64_t k = 0; k < 20000; ++k) sum += co_await countdown{uint32_t((id + k) % 3), id * 7 + k};
    co_return sum;
}
int main() {
    std::vector<task> all; for (uint64_t id = 0; id < 1000; ++id) all.push_back(worker(id));
    std::vector<bool> done(1000, false); size_t left = 1000; uint64_t total = 0, polls = 0;
    while (left > 0) for (size_t i = 0; i < 1000; ++i) {
        if (done[i]) continue; ++polls;
        if (auto v = all[i].poll()) { total += *v; done[i] = true; --left; }
    }
    std::printf("%llu %llu\n", (unsigned long long)total, (unsigned long long)polls);
}
