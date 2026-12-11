// boost::mutex.
#include <boost/thread/lock_guard.hpp>
#include <boost/thread/mutex.hpp>
#include <cstdint>
#include <cstdio>
#include <thread>
int main() {
    boost::mutex m; uint64_t counter = 0;
    std::thread t([&] { for (int i = 0; i < 5000000; ++i) { boost::lock_guard<boost::mutex> g(m); ++counter; } });
    for (int i = 0; i < 5000000; ++i) { boost::lock_guard<boost::mutex> g(m); ++counter; }
    t.join();
    std::printf("%llu\n", (unsigned long long)counter);
}
