// Without Boost: one std::thread per CPU each summing its slice, 10 times.
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
int main() {
    std::vector<double> data;
    for (uint32_t i = 0; i < 50000000; ++i) data.push_back(double(i % 1000) * 0.001);
    unsigned n = std::thread::hardware_concurrency();
    double total = 0.0;
    for (int round = 0; round < 10; ++round) {
        std::vector<double> sums(n);
        std::vector<std::thread> threads;
        for (unsigned t = 0; t < n; ++t)
            threads.emplace_back([&, t] { size_t from = data.size() * t / n, to = data.size() * (t + 1) / n; double s = 0;
                                          for (size_t i = from; i < to; ++i) s += data[i] * data[i]; sums[t] = s; });
        for (auto& th : threads) th.join();
        for (double s : sums) total += s;
    }
    std::printf("%llu\n", (unsigned long long)(total / 1000.0));
}
