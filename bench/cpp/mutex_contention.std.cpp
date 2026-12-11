// std::mutex.
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <thread>
int main() {
    std::mutex m; uint64_t counter = 0;
    std::thread t([&] { for (int i = 0; i < 5000000; ++i) { std::lock_guard g(m); ++counter; } });
    for (int i = 0; i < 5000000; ++i) { std::lock_guard g(m); ++counter; }
    t.join();
    std::printf("%llu\n", (unsigned long long)counter);
}
