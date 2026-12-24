// C++20 coroutines, a heap frame per node (as std::generator without elements_of).
#include <coroutine>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <vector>
struct gen {
    struct promise_type {
        uint32_t value;
        gen get_return_object() { return gen{std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() noexcept { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        std::suspend_always yield_value(uint32_t v) noexcept { value = v; return {}; }
        void return_void() {}
        void unhandled_exception() { std::terminate(); }
    };
    std::coroutine_handle<promise_type> h;
    explicit gen(std::coroutine_handle<promise_type> handle) : h(handle) {}
    gen(gen&& o) noexcept : h(o.h) { o.h = nullptr; }
    ~gen() { if (h) h.destroy(); }
    bool next() { h.resume(); return !h.done(); }
    uint32_t value() const { return h.promise().value; }
};
struct node { uint32_t value = 0; std::vector<node> children; };
static node build(uint32_t depth, uint32_t value) { node n{value, {}}; if (depth > 0) for (uint32_t k = 0; k < 10; ++k) n.children.push_back(build(depth - 1, value * 10 + k)); return n; }
static gen walk(const node& n) { co_yield n.value; for (const node& c : n.children) { gen g = walk(c); while (g.next()) co_yield g.value(); } }
int main() {
    node tree = build(5, 1); uint64_t sum = 0, count = 0;
    for (int pass = 0; pass < 50; ++pass) { gen g = walk(tree); while (g.next()) { sum += g.value(); ++count; } }
    std::printf("%llu %llu\n", (unsigned long long)sum, (unsigned long long)count);
}
