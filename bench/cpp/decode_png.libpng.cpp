// libpng's simplified API: the same picture to RGBA8, 10 times, from memory.
#include <png.h>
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
        png_image img{}; img.version = PNG_IMAGE_VERSION;
        png_image_begin_read_from_memory(&img, file.data(), file.size());
        img.format = PNG_FORMAT_RGBA;
        std::vector<unsigned char> pixels(PNG_IMAGE_SIZE(img));
        png_image_finish_read(&img, nullptr, pixels.data(), 0, nullptr);
        check += uint64_t(img.width) * img.height + pixels[size_t(img.width) * 4 * 500 + 4000];
        png_image_free(&img);
    }
    std::printf("%llu\n", (unsigned long long)check);
}
