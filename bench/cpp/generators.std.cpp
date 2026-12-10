// A C++20 coroutine generator (GCC 13 has no std::generator; this is the usual minimal one).
#include <coroutine>
#include <cstdint>
#include <cstdio>
#include <exception>
struct gen {
    struct promise_type {
        uint64_t value;
        gen get_return_object() { return gen{std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() noexcept { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        std::suspend_always yield_value(uint64_t v) noexcept { value = v; return {}; }
        void return_void() {}
        void unhandled_exception() { std::terminate(); }
    };
    std::coroutine_handle<promise_type> h;
    ~gen() { if (h) h.destroy(); }
    bool next() { h.resume(); return !h.done(); }
    uint64_t value() const { return h.promise().value; }
};
gen numbers(uint64_t count) {
    uint64_t x = 88172645463325252ull;
    for (uint64_t i = 0; i < count; ++i) {
        x ^= x << 13; x ^= x >> 7; x ^= x << 17;
        co_yield x & 1023;
    }
}
int main() {
    uint64_t sum = 0;
    gen g = numbers(50000000);
    while (g.next()) sum += g.value();
    std::printf("%llu\n", (unsigned long long)sum);
}
