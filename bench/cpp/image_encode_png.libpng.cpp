// libpng's simplified API: encode to memory, then decode back.
#include <cstdint>
#include <cstdio>
#include <png.h>
#include <vector>
int main() {
    const uint32_t w = 1920, h = 1080; std::vector<uint8_t> px; uint32_t seed = 12345;
    for (uint32_t y = 0; y < h; ++y) for (uint32_t x = 0; x < w; ++x) { seed = seed * 1664525u + 1013904223u; uint32_t noise = (seed >> 28) & 7;
        px.push_back(uint8_t((x + noise) % 256)); px.push_back(uint8_t(y % 256)); px.push_back(uint8_t((x + y) / 16 % 256)); px.push_back(255); }
    uint64_t sum = 0;
    for (int round = 0; round < 5; ++round) {
        png_image img{}; img.version = PNG_IMAGE_VERSION; img.width = w; img.height = h; img.format = PNG_FORMAT_RGBA;
        png_alloc_size_t size = 0; png_image_write_to_memory(&img, nullptr, &size, 0, px.data(), 0, nullptr);
        std::vector<uint8_t> file(size); png_image_write_to_memory(&img, file.data(), &size, 0, px.data(), 0, nullptr);
        png_image in{}; in.version = PNG_IMAGE_VERSION; png_image_begin_read_from_memory(&in, file.data(), size); in.format = PNG_FORMAT_RGBA;
        std::vector<uint8_t> back(PNG_IMAGE_SIZE(in)); png_image_finish_read(&in, nullptr, back.data(), 0, nullptr);
        for (uint8_t b : back) sum += b;
    }
    std::printf("%llu\n", (unsigned long long)sum);
}
