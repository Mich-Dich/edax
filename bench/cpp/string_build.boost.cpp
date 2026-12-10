// Boost.Container's string (small-string optimization like libstdc++).
#include <boost/container/string.hpp>
#include <cstdio>
int main() {
    boost::container::string s;
    for (unsigned i = 0; i < 5000000; ++i) { s += "ab"; s += 'c'; }
    size_t total = 0;
    for (unsigned i = 0; i < 2000000; ++i) {
        boost::container::string t = "key";
        t += 'x';
        total += t.size();
    }
    std::printf("%zu %zu\n", s.size(), total);
}
