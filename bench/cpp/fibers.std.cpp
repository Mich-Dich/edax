// Without Boost: POSIX ucontext (swapcontext also saves the signal mask, a system call).
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ucontext.h>
static ucontext_t main_ctx, fiber_ctx;
static bool done = false;
static void body() {
    for (uint32_t i = 0; i < 2000000; ++i) swapcontext(&fiber_ctx, &main_ctx);
    done = true;
    swapcontext(&fiber_ctx, &main_ctx);
}
int main() {
    static char stack[65536];
    getcontext(&fiber_ctx);
    fiber_ctx.uc_stack.ss_sp = stack;
    fiber_ctx.uc_stack.ss_size = sizeof stack;
    fiber_ctx.uc_link = &main_ctx;
    makecontext(&fiber_ctx, body, 0);
    uint64_t rounds = 0;
    for (;;) {
        swapcontext(&main_ctx, &fiber_ctx);
        if (done) break;
        ++rounds;
    }
    std::printf("%llu\n", (unsigned long long)rounds);
}
