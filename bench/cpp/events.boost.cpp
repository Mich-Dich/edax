// Boost.Signals2 (thread-safe signals with connection management, like a bus with subscriptions).
#include <boost/signals2.hpp>
#include <cstdint>
#include <cstdio>
#include <vector>
struct hit { uint32_t amount; };
struct world { uint64_t total = 0; };
int main() {
    boost::signals2::signal<void(hit&, world&)> sig;
    std::vector<boost::signals2::scoped_connection> subs;
    for (uint64_t k = 0; k < 100; ++k) subs.emplace_back(sig.connect([k](hit& e, world& w) { w.total += uint64_t(e.amount) ^ k; }));
    world w;
    for (uint32_t i = 0; i < 1000000; ++i) { hit e{i & 255}; sig(e, w); }
    std::printf("%llu\n", (unsigned long long)w.total);
}
