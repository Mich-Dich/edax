// A switch over a tagged struct (the usual C++ interpreter loop).
#include <cstdint>
#include <cstdio>
#include <vector>
enum class kind : uint8_t { push, load, store, add, sub, mul, less, jump, jump_if_zero, dup, drop, halt };
struct op { kind k; int64_t arg; };
static int64_t run(const std::vector<op>& code, int64_t n) {
    int64_t vars[8] = {}, stack[16] = {}; size_t sp = 0, pc = 0; vars[0] = n;
    while (true) {
        const op& o = code[pc];
        switch (o.k) {
        case kind::push: stack[sp++] = o.arg; ++pc; break;
        case kind::load: stack[sp++] = vars[o.arg]; ++pc; break;
        case kind::store: vars[o.arg] = stack[--sp]; ++pc; break;
        case kind::add: --sp; stack[sp - 1] = int64_t(uint64_t(stack[sp - 1]) + uint64_t(stack[sp])); ++pc; break;
        case kind::sub: --sp; stack[sp - 1] = int64_t(uint64_t(stack[sp - 1]) - uint64_t(stack[sp])); ++pc; break;
        case kind::mul: --sp; stack[sp - 1] = int64_t(uint64_t(stack[sp - 1]) * uint64_t(stack[sp])); ++pc; break;
        case kind::less: --sp; stack[sp - 1] = stack[sp - 1] < stack[sp] ? 1 : 0; ++pc; break;
        case kind::jump: pc = size_t(o.arg); break;
        case kind::jump_if_zero: --sp; pc = stack[sp] == 0 ? size_t(o.arg) : pc + 1; break;
        case kind::dup: stack[sp] = stack[sp - 1]; ++sp; ++pc; break;
        case kind::drop: --sp; ++pc; break;
        case kind::halt: return vars[1];
        }
    }
}
int main() {
    std::vector<op> code = {{kind::push, 0}, {kind::store, 1}, {kind::push, 0}, {kind::store, 2}, {kind::load, 2}, {kind::load, 0}, {kind::less, 0},
        {kind::jump_if_zero, 23}, {kind::load, 1}, {kind::load, 2}, {kind::push, 3}, {kind::mul, 0}, {kind::push, 1}, {kind::sub, 0}, {kind::add, 0},
        {kind::store, 1}, {kind::load, 2}, {kind::push, 1}, {kind::add, 0}, {kind::dup, 0}, {kind::store, 2}, {kind::drop, 0}, {kind::jump, 4}, {kind::halt, 0}};
    uint64_t total = 0; for (int64_t r = 0; r < 30; ++r) total += uint64_t(run(code, 100000 + r));
    std::printf("%lld\n", (long long)total);
}
