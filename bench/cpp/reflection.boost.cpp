// Boost.Describe: the fields listed with BOOST_DESCRIBE_STRUCT, walked with mp_for_each.
#include <boost/describe.hpp>
#include <boost/mp11.hpp>
#include <cstdint>
#include <cstdio>
#include <vector>
struct item { uint32_t id = 0; float weight = 0; int16_t delta = 0; float price = 0; uint8_t flags = 0; };
BOOST_DESCRIBE_STRUCT(item, (), (id, weight, delta, price, flags))
template <class T> double numeric_sum(const T& value) {
    double s = 0.0;
    boost::mp11::mp_for_each<boost::describe::describe_members<T, boost::describe::mod_public>>([&](auto d) { s += double(value.*d.pointer); });
    return s;
}
int main() {
    std::vector<item> items;
    for (uint32_t i = 0; i < 1000000; ++i) items.push_back({i, float(i % 7), int16_t(int(i % 200) - 100), 0.5f, uint8_t(i)});
    double total = 0.0;
    for (int pass = 0; pass < 100; ++pass)
        for (auto& it : items) total += numeric_sum(it);
    std::printf("%llu\n", (unsigned long long)total);
}
