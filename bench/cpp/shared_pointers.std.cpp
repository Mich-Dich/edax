// std::shared_ptr (copies change the atomic count; the program has a second thread so libstdc++
// can't take its single-threaded shortcut, like a real engine).
#include <cstdint>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>
int main() {
    std::thread([] {}).join();
    std::vector<std::shared_ptr<uint64_t>> values;
    for (uint64_t i = 0; i < 1000; ++i) values.push_back(std::make_shared<uint64_t>(i));
    uint64_t sum = 0;
    for (int pass = 0; pass < 10000; ++pass)
        for (auto& p : values) { std::shared_ptr<uint64_t> c = p; sum += *c; }
    std::printf("%llu\n", (unsigned long long)sum);
}
