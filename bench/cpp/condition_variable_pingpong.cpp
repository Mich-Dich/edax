// std::mutex and std::condition_variable.
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <thread>
int main() {
    std::mutex m; std::condition_variable changed; uint64_t turn = 0;
    std::thread t([&] { for (uint64_t i = 0; i < 100000; ++i) { std::unique_lock g(m); changed.wait(g, [&] { return turn == 2 * i + 1; }); ++turn; g.unlock(); changed.notify_one(); } });
    for (uint64_t i = 0; i < 100000; ++i) {
        { std::lock_guard g(m); ++turn; } changed.notify_one();
        std::unique_lock g(m); changed.wait(g, [&] { return turn == 2 * i + 2; });
    }
    t.join(); std::printf("%llu\n", (unsigned long long)turn);
}
