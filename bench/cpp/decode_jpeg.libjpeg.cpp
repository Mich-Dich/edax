// output: not compared. libjpeg-turbo, to RGBA (JCS_EXT_RGBA).
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <jpeglib.h>
#include <vector>
int main() {
    std::ifstream in("bench/data/picture.jpg", std::ios::binary);
    std::vector<unsigned char> file((std::istreambuf_iterator<char>(in)), {});
    uint64_t check = 0; std::vector<unsigned char> pixels;
    for (int round = 0; round < 20; ++round) {
        jpeg_decompress_struct cinfo; jpeg_error_mgr err; cinfo.err = jpeg_std_error(&err); jpeg_create_decompress(&cinfo);
        jpeg_mem_src(&cinfo, file.data(), file.size()); jpeg_read_header(&cinfo, TRUE); cinfo.out_color_space = JCS_EXT_RGBA; jpeg_start_decompress(&cinfo);
        pixels.resize(size_t(cinfo.output_width) * cinfo.output_height * 4);
        while (cinfo.output_scanline < cinfo.output_height) { unsigned char* row = pixels.data() + size_t(cinfo.output_scanline) * cinfo.output_width * 4; jpeg_read_scanlines(&cinfo, &row, 1); }
        check += uint64_t(cinfo.output_width) * cinfo.output_height;
        jpeg_finish_decompress(&cinfo); jpeg_destroy_decompress(&cinfo);
    }
    std::printf("%llu\n", (unsigned long long)check);
}
