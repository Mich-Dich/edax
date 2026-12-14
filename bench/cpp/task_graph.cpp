// OpenMP tasks: 16, then 4, then 1 per frame, joined with taskwait (GCC has no TBB or Taskflow by default).
#include <cstdint>
#include <cstdio>
#include <omp.h>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static std::vector<uint32_t> table;
static uint64_t work(size_t part, uint64_t seed) { uint64_t s = seed; for (size_t i = part * 2048; i < part * 2048 + 2048; ++i) s = s + uint64_t(table[i]) * 31; return s; }
int main() {
    uint32_t x = 2463534242u; for (int i = 0; i < 32768; ++i) table.push_back(next(x));
    uint64_t total = 0;
    #pragma omp parallel
    #pragma omp single
    for (uint64_t frame = 0; frame < 5000; ++frame) {
        uint64_t firsts[16], seconds[4];
        for (size_t j = 0; j < 16; ++j) {
            #pragma omp task shared(firsts) firstprivate(j, frame)
            firsts[j] = work(j, frame);
        }
        #pragma omp taskwait
        for (size_t g = 0; g < 4; ++g) {
            uint64_t seed = firsts[g * 4] ^ firsts[g * 4 + 1] ^ firsts[g * 4 + 2] ^ firsts[g * 4 + 3];
            #pragma omp task shared(seconds) firstprivate(g, seed)
            seconds[g] = work(4 + g, seed);
        }
        #pragma omp taskwait
        uint64_t last = seconds[0] + seconds[1] + seconds[2] + seconds[3];
        total += work(15, last);
    }
    std::printf("%llu\n", (unsigned long long)total);
}
