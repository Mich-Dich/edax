// std::filesystem::recursive_directory_iterator.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
namespace fs = std::filesystem;
int main() {
    const std::string root = "/tmp/edax_bench_walk.cpp";
    for (int a = 0; a < 20; ++a) for (int b = 0; b < 20; ++b) { std::string dir = root + "/d" + std::to_string(a) + "/e" + std::to_string(b); fs::create_directories(dir);
        for (int f = 0; f < 25; ++f) std::ofstream(dir + "/file" + std::to_string(f) + ".txt"); }
    uint64_t files = 0, names = 0;
    for (int round = 0; round < 30; ++round)
        for (auto& e : fs::recursive_directory_iterator(root)) if (e.is_regular_file()) { ++files; names += e.path().filename().native().size(); }
    fs::remove_all(root);
    std::printf("%llu %llu\n", (unsigned long long)files, (unsigned long long)names);
}
