// One std::thread per CPU per pass, each over its share.
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
int main() {
    std::vector<float> data(64000000, 1.0f); unsigned n = std::thread::hardware_concurrency();
    for (int pass = 0; pass < 30; ++pass) {
        std::vector<std::thread> ts; size_t per = (data.size() + n - 1) / n;
        for (unsigned t = 0; t < n; ++t) ts.emplace_back([&, t] { size_t from = t * per, to = std::min(data.size(), from + per); for (size_t i = from; i < to; ++i) data[i] = data[i] * 0.999f + 0.001f; });
        for (auto& t : ts) t.join();
    }
    double sum = 0.0; for (float v : data) sum += v;
    std::printf("%lld\n", (long long)sum);
}
