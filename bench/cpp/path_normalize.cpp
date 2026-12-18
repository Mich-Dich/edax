// std::filesystem::path::lexically_normal over the same paths.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
int main() {
    const char* parts[8] = {"assets", "textures", ".", "..", "models", "ship", "level_one", "cache"};
    uint32_t x = 2463534242u; uint64_t lengths = 0, names = 0;
    for (uint32_t i = 0; i < 600000; ++i) {
        std::string text = "/game";
        for (uint32_t k = 0; k < 8; ++k) {
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            text += (x % 16 == 0) ? "//" : "/";
            text += parts[(x >> 8) % 8];
        }
        text += "/file.bin";
        std::filesystem::path n = std::filesystem::path(text).lexically_normal();
        lengths += n.native().size();
        names += n.filename().native().size();
    }
    std::printf("%llu %llu\n", (unsigned long long)lengths, (unsigned long long)names);
}
