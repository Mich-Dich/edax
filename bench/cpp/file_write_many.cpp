// std::filesystem and fopen/fwrite/fread per file.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>
int main() {
    std::vector<uint8_t> payload(1024); for (uint32_t i = 0; i < 1024; ++i) payload[i] = uint8_t(i * 7);
    uint64_t total = 0; const std::string dir = "/tmp/edax_bench_write_many.cpp";
    for (int round = 0; round < 3; ++round) {
        std::filesystem::create_directories(dir);
        for (uint32_t i = 0; i < 10000; ++i) { payload[0] = uint8_t(i); std::string name = dir + "/f" + std::to_string(i) + ".bin"; FILE* f = std::fopen(name.c_str(), "wb"); std::fwrite(payload.data(), 1, payload.size(), f); std::fclose(f); }
        for (uint32_t i = 0; i < 10000; ++i) { std::string name = dir + "/f" + std::to_string(i) + ".bin"; FILE* f = std::fopen(name.c_str(), "rb");
            std::vector<uint8_t> back(1024); size_t n = std::fread(back.data(), 1, back.size(), f); std::fclose(f); total += back[0] + n; std::filesystem::remove(name); }
        std::filesystem::remove(dir);
    }
    std::printf("%llu\n", (unsigned long long)total);
}
