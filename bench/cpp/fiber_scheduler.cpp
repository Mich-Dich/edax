// POSIX ucontext: 10k contexts with 16 KB stacks, resumed round-robin (swapcontext also saves the signal mask, a system call).
#include <cstdint>
#include <cstdio>
#include <ucontext.h>
#include <vector>
static ucontext_t scheduler; static std::vector<ucontext_t> ctx; static std::vector<char> done_flags;
static int current = 0;
static void body() { int me = current; for (int i = 0; i < 100; ++i) swapcontext(&ctx[me], &scheduler); done_flags[me] = 1; swapcontext(&ctx[me], &scheduler); }
int main() {
    const int n = 10000; ctx.resize(n); done_flags.assign(n, 0); std::vector<char> stacks(size_t(n) * 16384);
    for (int k = 0; k < n; ++k) { getcontext(&ctx[k]); ctx[k].uc_stack.ss_sp = &stacks[size_t(k) * 16384]; ctx[k].uc_stack.ss_size = 16384; ctx[k].uc_link = &scheduler; makecontext(&ctx[k], body, 0); }
    uint64_t switches = 0; bool any = true;
    while (any) { any = false; for (int k = 0; k < n; ++k) { if (done_flags[k]) continue; current = k; swapcontext(&scheduler, &ctx[k]); if (!done_flags[k]) { ++switches; any = true; } } }
    std::printf("%llu\n", (unsigned long long)switches);
}
