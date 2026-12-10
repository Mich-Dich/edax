// boost::format.
#include <boost/format.hpp>
#include <cstdint>
#include <cstdio>
#include <string>
int main() {
    size_t total = 0;
    for (uint32_t i = 0; i < 2000000; ++i) {
        double x = double(i) * 0.37;
        std::string line = (boost::format("item %1% costs %2$.2f id %3$x") % i % x % i).str();
        total += line.size();
    }
    std::printf("%zu\n", total);
}
