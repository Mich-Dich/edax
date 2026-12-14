// std::filesystem::path: operator/, parent_path, filename, stem, extension, replace_extension and
// lexically_normal.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
namespace fs = std::filesystem;
int main() {
    uint64_t lengths = 0, with_ext = 0;
    for (uint32_t i = 0; i < 300000; ++i) {
        fs::path base("projects/game");
        fs::path p = base / ("level" + std::to_string(i % 40)) / (i % 3 == 0 ? "../shared" : "./assets") / ("mesh_" + std::to_string(i) + (i % 2 == 0 ? ".obj" : ".glb"));
        std::string ext = p.extension().string();
        lengths += p.native().size() + p.parent_path().native().size() + p.filename().native().size() + p.stem().native().size() + (ext.empty() ? 0 : ext.size() - 1);
        if (ext == ".obj") ++with_ext;
        fs::path changed = p; changed.replace_extension(".bin");
        lengths += changed.native().size() + p.lexically_normal().native().size();
    }
    std::printf("%llu %llu\n", (unsigned long long)lengths, (unsigned long long)with_ext);
}
