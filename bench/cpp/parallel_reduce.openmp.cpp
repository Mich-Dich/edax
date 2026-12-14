// OpenMP reductions (+, min, max).
#include <climits>
#include <cstdint>
#include <cstdio>
#include <omp.h>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    std::vector<int64_t> data; data.reserve(100000000); uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 100000000; ++i) data.push_back(int64_t(next(x) % 2000001) - 1000000);
    int64_t check = 0;
    for (int round = 0; round < 10; ++round) {
        int64_t sum = 0, low = INT64_MAX, high = -INT64_MAX;
        #pragma omp parallel for reduction(+:sum) reduction(min:low) reduction(max:high)
        for (size_t i = 0; i < data.size(); ++i) { sum += data[i]; low = data[i] < low ? data[i] : low; high = data[i] > high ? data[i] : high; }
        check += sum + low + high;
    }
    std::printf("%lld\n", (long long)check);
}
