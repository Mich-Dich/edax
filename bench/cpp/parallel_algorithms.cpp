// OpenMP: a parallel transform, a find of the first match (a min-reduction of indices), any and
// all as reductions, and libstdc++'s parallel stable sort (__gnu_parallel::stable_sort).
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <omp.h>
#include <parallel/algorithm>
#include <vector>
int main() {
    std::vector<int64_t> items; uint64_t x = 12345;
    for (size_t i = 0; i < 10000000; ++i) { x = x * 6364136223846793005ull + 1442695040888963407ull; items.push_back(int64_t(x >> 40)); }
    std::vector<int64_t> out(items.size()); uint64_t check = 0; const long n = long(items.size());
    for (int64_t round = 0; round < 5; ++round) {
        #pragma omp parallel for
        for (long i = 0; i < n; ++i) out[i] = items[i] * 3 + round;
        long first = n;
        #pragma omp parallel for reduction(min : first)
        for (long i = 0; i < n; ++i) if (out[i] == 3 * 4000 + round && i < first) first = i;
        check += first < n ? uint64_t(first) : 1;
        bool any = false, all = true;
        #pragma omp parallel for reduction(|| : any) reduction(&& : all)
        for (long i = 0; i < n; ++i) { any = any || out[i] < 0; all = all && out[i] >= 0; }
        if (any) check += 10; if (all) check += 100;
    }
    __gnu_parallel::stable_sort(items.begin(), items.end(), [](int64_t a, int64_t b) { return a % 100000 < b % 100000; });
    check += uint64_t(items[0] % 100000) + uint64_t(items[9999999] % 100000);
    std::printf("%llu\n", (unsigned long long)check);
}
