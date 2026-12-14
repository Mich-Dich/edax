// std::unique_ptr children.
#include <cstdint>
#include <cstdio>
#include <memory>
struct node { uint64_t value; std::unique_ptr<node> left, right; };
static std::unique_ptr<node> build(uint32_t depth, uint64_t value) {
    auto n = std::make_unique<node>(); n->value = value;
    if (depth > 0) { n->left = build(depth - 1, value * 2); n->right = build(depth - 1, value * 2 + 1); }
    return n; }
static uint64_t sum(const node& n) { uint64_t t = n.value; if (n.left) t += sum(*n.left); if (n.right) t += sum(*n.right); return t; }
int main() { uint64_t total = 0; for (int r = 0; r < 5; ++r) { auto root = build(19, 1); total += sum(*root); } std::printf("%llu\n", (unsigned long long)total); }
