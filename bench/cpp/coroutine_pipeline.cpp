// C++20 coroutine generators chained (GCC 13 has no std::generator; the usual minimal one).
#include <coroutine>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <utility>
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
    explicit gen(std::coroutine_handle<promise_type> h) : h(h) {}
    gen(gen&& o) noexcept : h(std::exchange(o.h, {})) {}
    ~gen() { if (h) h.destroy(); }
    bool next() { h.resume(); return !h.done(); }
    uint64_t value() const { return h.promise().value; }
};
gen numbers() { uint64_t x = 88172645463325252ull; while (true) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; co_yield x & 0xffff; } }
gen evens(gen s) { while (s.next()) if ((s.value() & 1) == 0) co_yield s.value(); }
gen squared(gen s) { while (s.next()) co_yield s.value() * s.value(); }
gen take(gen s, uint64_t count) { uint64_t left = count; while (s.next()) { if (left == 0) co_return; --left; co_yield s.value(); } }
int main() {
    uint64_t sum = 0; gen g = take(squared(evens(numbers())), 10000000);
    while (g.next()) sum += g.value();
    std::printf("%llu\n", (unsigned long long)sum);
}
