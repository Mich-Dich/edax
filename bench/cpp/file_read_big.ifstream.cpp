// std::ifstream read of the whole file into a std::vector.
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <vector>
int main() {
    const char* p = "/tmp/edax_bench_read_big.ifstream.bin";
    std::vector<uint8_t> data(67108864); for (size_t i = 0; i < data.size(); ++i) data[i] = uint8_t(uint64_t(i) * 2654435761ull >> 13);
    { std::ofstream o(p, std::ios::binary); o.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size())); }
    uint64_t total = 0;
    for (int round = 0; round < 8; ++round) {
        std::ifstream in(p, std::ios::binary | std::ios::ate); std::streamsize n = in.tellg(); in.seekg(0);
        std::vector<uint8_t> back(static_cast<size_t>(n)); in.read(reinterpret_cast<char*>(back.data()), n);
        uint64_t s = 0; for (uint8_t b : back) s += b; total += s;
    }
    std::remove(p); std::printf("%llu\n", (unsigned long long)total);
}
