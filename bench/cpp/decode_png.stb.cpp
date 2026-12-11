// stb_image (the single-header decoder many engines use).
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb/stb_image.h>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
int main() {
    std::ifstream in("bench/data/picture.png", std::ios::binary);
    std::vector<unsigned char> file((std::istreambuf_iterator<char>(in)), {});
    uint64_t check = 0;
    for (int round = 0; round < 10; ++round) {
        int w, h, n;
        unsigned char* pixels = stbi_load_from_memory(file.data(), int(file.size()), &w, &h, &n, 4);
        check += uint64_t(w) * h + pixels[size_t(w) * 4 * 500 + 4000];
        stbi_image_free(pixels);
    }
    std::printf("%llu\n", (unsigned long long)check);
}
