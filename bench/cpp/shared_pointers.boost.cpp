// boost::shared_ptr.
#include <boost/make_shared.hpp>
#include <boost/shared_ptr.hpp>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
int main() {
    std::thread([] {}).join();
    std::vector<boost::shared_ptr<uint64_t>> values;
    for (uint64_t i = 0; i < 1000; ++i) values.push_back(boost::make_shared<uint64_t>(i));
    uint64_t sum = 0;
    for (int pass = 0; pass < 10000; ++pass)
        for (auto& p : values) { boost::shared_ptr<uint64_t> c = p; sum += *c; }
    std::printf("%llu\n", (unsigned long long)sum);
}
