// mmap of the whole file, summed.
#include <cstdint>
#include <cstdio>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>
int main() {
    const char* p = "/tmp/edax_bench_mmap.cpp.bin";
    std::vector<uint8_t> data(67108864); for (size_t i = 0; i < data.size(); ++i) data[i] = uint8_t(uint64_t(i) * 2654435761ull >> 13);
    FILE* f = std::fopen(p, "wb"); std::fwrite(data.data(), 1, data.size(), f); std::fclose(f);
    int fd = open(p, O_RDONLY); size_t n = data.size(); const uint8_t* m = static_cast<const uint8_t*>(mmap(nullptr, n, PROT_READ, MAP_PRIVATE, fd, 0));
    uint64_t total = 0; for (int round = 0; round < 8; ++round) { uint64_t s = 0; for (size_t i = 0; i < n; ++i) s += m[i]; total += s; }
    munmap(const_cast<uint8_t*>(m), n); close(fd); std::remove(p);
    std::printf("%llu\n", (unsigned long long)total);
}
