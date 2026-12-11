// libvorbisfile: ov_open_callbacks from memory, ov_read_float.
#include <vorbis/vorbisfile.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
struct mem { const std::vector<char>* file; size_t at = 0; };
static size_t rd(void* p, size_t size, size_t n, void* d) {
    auto* m = static_cast<mem*>(d);
    size_t want = size * n, left = m->file->size() - m->at, k = std::min(want, left);
    std::memcpy(p, m->file->data() + m->at, k); m->at += k; return k / size;
}
int main() {
    std::ifstream in("bench/data/music.ogg", std::ios::binary);
    std::vector<char> file((std::istreambuf_iterator<char>(in)), {});
    uint64_t frames = 0;
    for (int round = 0; round < 10; ++round) {
        mem m{&file};
        OggVorbis_File vf;
        ov_callbacks cb{rd, nullptr, nullptr, nullptr};
        ov_open_callbacks(&m, &vf, nullptr, 0, cb);
        int channels = ov_info(&vf, -1)->channels, section = 0;
        std::vector<float> out;
        for (;;) {
            float** pcm;
            long n = ov_read_float(&vf, &pcm, 4096, &section);
            if (n <= 0) break;
            for (long i = 0; i < n; ++i) for (int c = 0; c < channels; ++c) out.push_back(pcm[c][i]);
        }
        frames += out.size() / channels;
        ov_clear(&vf);
    }
    std::printf("%llu\n", (unsigned long long)frames);
}
