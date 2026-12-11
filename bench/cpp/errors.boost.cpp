// Boost.Outcome: errors as values, propagated with BOOST_OUTCOME_TRY.
#include <boost/outcome.hpp>
#include <cstdint>
#include <cstdio>
namespace outcome = boost::outcome_v2;
enum class parse_error { empty, too_big };
static outcome::result<uint32_t, parse_error, outcome::policy::terminate> leaf(uint32_t x) {
    if (x % 100 == 7) return parse_error::too_big;
    return x & 1023;
}
static outcome::result<uint32_t, parse_error, outcome::policy::terminate> middle(uint32_t x) {
    BOOST_OUTCOME_TRY(auto v, leaf(x));
    return v + 1;
}
static outcome::result<uint32_t, parse_error, outcome::policy::terminate> top(uint32_t x) {
    BOOST_OUTCOME_TRY(auto v, middle(x));
    return v * 2;
}
int main() {
    uint64_t sum = 0, failed = 0;
    for (uint32_t i = 0; i < 20000000; ++i) {
        auto r = top(i);
        if (r) sum += r.value(); else ++failed;
    }
    std::printf("%llu %llu\n", (unsigned long long)sum, (unsigned long long)failed);
}
