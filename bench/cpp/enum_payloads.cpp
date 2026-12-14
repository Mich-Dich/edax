// std::variant with std::visit.
#include <cstdint>
#include <cstdio>
#include <variant>
#include <vector>
struct pair { int64_t a, b; };
struct number { int64_t n; }; struct load { uint32_t r; }; struct add {}; struct mul {}; struct drop {};
using op = std::variant<number, pair, load, add, mul, drop>;
template<class... F> struct overloaded : F... { using F::operator()...; };
template<class... F> overloaded(F...) -> overloaded<F...>;
int main() {
    std::vector<op> program; program.reserve(4000000); uint64_t seed = 12345;
    for (uint32_t i = 0; i < 4000000; ++i) {
        seed = seed * 6364136223846793005ull + 1442695040888963407ull; uint64_t r = seed >> 33; uint32_t kind = uint32_t(r % 8);
        if (i < 2 || kind < 2) program.push_back(number{int64_t(r % 1000)});
        else if (kind == 2) program.push_back(pair{int64_t(r % 7), int64_t(r % 11)});
        else if (kind == 3) program.push_back(load{uint32_t(r % 16)});
        else if (kind < 6) program.push_back(add{});
        else if (kind == 6) program.push_back(mul{});
        else program.push_back(drop{});
    }
    int64_t registers[16]; for (int k = 0; k < 16; ++k) registers[k] = int64_t(k) * 3 + 1;
    std::vector<int64_t> stack; stack.reserve(4000000); int64_t total = 0;
    for (int round = 0; round < 10; ++round) {
        stack.clear();
        for (const op& o : program) std::visit(overloaded{
            [&](const number& n) { stack.push_back(n.n); },
            [&](const pair& p) { stack.push_back(p.a); stack.push_back(p.b); },
            [&](const load& l) { stack.push_back(registers[l.r]); },
            [&](const add&) { if (stack.size() >= 2) { int64_t x = stack.back(); stack.pop_back(); int64_t y = stack.back(); stack.pop_back(); stack.push_back((x + y) % 1000003); } },
            [&](const mul&) { if (stack.size() >= 2) { int64_t x = stack.back(); stack.pop_back(); int64_t y = stack.back(); stack.pop_back(); stack.push_back((x * y) % 1000003); } },
            [&](const drop&) { if (stack.size() > 1) stack.pop_back(); }}, o);
        for (int64_t v : stack) total = (total + v) % 1000000007;
        total += int64_t(stack.size());
    }
    std::printf("%lld\n", (long long)total);
}
