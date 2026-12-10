// Boost.Asio's thread_pool: the chunks posted as tasks, results joined in order.
#include <boost/asio/post.hpp>
#include <boost/asio/thread_pool.hpp>
#include <cstdint>
#include <cstdio>
#include <future>
#include <thread>
#include <vector>
int main() {
    std::vector<double> data;
    for (uint32_t i = 0; i < 50000000; ++i) data.push_back(double(i % 1000) * 0.001);
    boost::asio::thread_pool pool(std::thread::hardware_concurrency());
    const size_t chunk = 1 << 20;
    double total = 0.0;
    for (int round = 0; round < 10; ++round) {
        std::vector<std::future<double>> parts;
        for (size_t from = 0; from < data.size(); from += chunk) {
            size_t to = std::min(from + chunk, data.size());
            std::packaged_task<double()> task([&data, from, to] { double s = 0; for (size_t i = from; i < to; ++i) s += data[i] * data[i]; return s; });
            parts.push_back(task.get_future());
            boost::asio::post(pool, std::move(task));
        }
        for (auto& p : parts) total += p.get();
    }
    pool.join();
    std::printf("%llu\n", (unsigned long long)(total / 1000.0));
}
