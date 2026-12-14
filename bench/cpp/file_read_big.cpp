// fopen and fread of the whole file into a std::vector.
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const char* p = "/tmp/edax_bench_read_big.cpp.bin";
    std::vector<uint8_t> data(67108864); for (size_t i = 0; i < data.size(); ++i) data[i] = uint8_t(uint64_t(i) * 2654435761ull >> 13);
    FILE* f = std::fopen(p, "wb"); std::fwrite(data.data(), 1, data.size(), f); std::fclose(f);
    uint64_t total = 0;
    for (int round = 0; round < 8; ++round) {
        FILE* r = std::fopen(p, "rb"); std::fseek(r, 0, SEEK_END); long n = std::ftell(r); std::fseek(r, 0, SEEK_SET);
        std::vector<uint8_t> back(static_cast<size_t>(n)); size_t got = std::fread(back.data(), 1, back.size(), r); std::fclose(r);
        uint64_t s = 0; for (size_t i = 0; i < got; ++i) s += back[i]; total += s;
    }
    std::remove(p); std::printf("%llu\n", (unsigned long long)total);
}
