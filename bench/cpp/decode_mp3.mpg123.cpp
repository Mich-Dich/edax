// libmpg123: decoding from memory to f32 (gapless, like std::audio with LAME's frame).
#include <mpg123.h>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
int main() {
    std::ifstream in("bench/data/music.mp3", std::ios::binary);
    std::vector<unsigned char> file((std::istreambuf_iterator<char>(in)), {});
    mpg123_init();
    uint64_t frames = 0;
    for (int round = 0; round < 10; ++round) {
        mpg123_handle* h = mpg123_new(nullptr, nullptr);
        mpg123_param(h, MPG123_FLAGS, MPG123_FORCE_FLOAT | MPG123_GAPLESS | MPG123_QUIET, 0.0);
        mpg123_open_feed(h);
        std::vector<float> out;
        std::vector<unsigned char> chunk(1 << 16);
        size_t done = 0;
        int r = mpg123_decode(h, file.data(), file.size(), chunk.data(), chunk.size(), &done);
        long rate; int channels, enc;
        for (;;) {
            out.insert(out.end(), reinterpret_cast<float*>(chunk.data()), reinterpret_cast<float*>(chunk.data() + done));
            if (r == MPG123_NEW_FORMAT) mpg123_getformat(h, &rate, &channels, &enc);
            if (r == MPG123_NEED_MORE || r == MPG123_ERR || r == MPG123_DONE) break;
            r = mpg123_decode(h, nullptr, 0, chunk.data(), chunk.size(), &done);
        }
        frames += out.size() / 2;
        mpg123_delete(h);
    }
    std::printf("%llu\n", (unsigned long long)frames);
}
