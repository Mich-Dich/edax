// #pragma omp parallel for.
#include <cstdint>
#include <cstdio>
#include <omp.h>
#include <vector>
int main() {
    std::vector<float> data(64000000, 1.0f);
    for (int pass = 0; pass < 30; ++pass) {
        #pragma omp parallel for schedule(static)
        for (size_t i = 0; i < data.size(); ++i) data[i] = data[i] * 0.999f + 0.001f;
    }
    double sum = 0.0; for (float v : data) sum += v;
    std::printf("%lld\n", (long long)sum);
}
