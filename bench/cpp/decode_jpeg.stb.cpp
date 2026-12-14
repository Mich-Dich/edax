// output: not compared. stb_image's JPEG decoder.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#include <stb/stb_image.h>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
int main() {
    std::ifstream in("bench/data/picture.jpg", std::ios::binary);
    std::vector<unsigned char> file((std::istreambuf_iterator<char>(in)), {});
    uint64_t check = 0;
    for (int round = 0; round < 20; ++round) {
        int w, h, n; unsigned char* pixels = stbi_load_from_memory(file.data(), int(file.size()), &w, &h, &n, 4);
        check += uint64_t(w) * h; stbi_image_free(pixels);
    }
    std::printf("%llu\n", (unsigned long long)check);
}
