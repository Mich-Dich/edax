// stb_image_write's PNG encoder, decoded back with stb_image.
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image_write.h>
#include <stb/stb_image.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
int main() {
    const int w = 1920, h = 1080; std::vector<uint8_t> px; uint32_t seed = 12345;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { seed = seed * 1664525u + 1013904223u; uint32_t noise = (seed >> 28) & 7;
        px.push_back(uint8_t((x + noise) % 256)); px.push_back(uint8_t(y % 256)); px.push_back(uint8_t((x + y) / 16 % 256)); px.push_back(255); }
    uint64_t sum = 0;
    for (int round = 0; round < 5; ++round) {
        int len = 0; unsigned char* file = stbi_write_png_to_mem(px.data(), w * 4, w, h, 4, &len);
        int bw, bh, bc; unsigned char* back = stbi_load_from_memory(file, len, &bw, &bh, &bc, 4);
        for (size_t i = 0; i < size_t(bw) * bh * 4; ++i) sum += back[i];
        stbi_image_free(back); std::free(file);
    }
    std::printf("%llu\n", (unsigned long long)sum);
}
