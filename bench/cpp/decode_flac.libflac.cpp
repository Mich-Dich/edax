// libFLAC: the stream decoder from memory, samples converted to f32 like std::audio does.
#include <FLAC/stream_decoder.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
struct state { const std::vector<uint8_t>* file; size_t at = 0; std::vector<float> out; uint64_t frames = 0; };
static FLAC__StreamDecoderReadStatus read_cb(const FLAC__StreamDecoder*, FLAC__byte buffer[], size_t* bytes, void* d) {
    auto* s = static_cast<state*>(d);
    size_t left = s->file->size() - s->at;
    if (left == 0) { *bytes = 0; return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM; }
    size_t n = std::min(*bytes, left);
    std::memcpy(buffer, s->file->data() + s->at, n);
    s->at += n; *bytes = n;
    return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
}
static FLAC__StreamDecoderWriteStatus write_cb(const FLAC__StreamDecoder*, const FLAC__Frame* f, const FLAC__int32* const ch[], void* d) {
    auto* s = static_cast<state*>(d);
    unsigned n = f->header.blocksize, c = f->header.channels;
    float scale = 1.0f / float(1u << (f->header.bits_per_sample - 1));
    for (unsigned i = 0; i < n; ++i)
        for (unsigned k = 0; k < c; ++k) s->out.push_back(float(ch[k][i]) * scale);
    s->frames += n;
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}
static void error_cb(const FLAC__StreamDecoder*, FLAC__StreamDecoderErrorStatus, void*) {}
int main() {
    std::ifstream in("bench/data/music.flac", std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), {});
    uint64_t frames = 0;
    for (int round = 0; round < 10; ++round) {
        state s{&file};
        FLAC__StreamDecoder* d = FLAC__stream_decoder_new();
        FLAC__stream_decoder_init_stream(d, read_cb, nullptr, nullptr, nullptr, nullptr, write_cb, nullptr, error_cb, &s);
        FLAC__stream_decoder_process_until_end_of_stream(d);
        FLAC__stream_decoder_delete(d);
        frames += s.frames;
    }
    std::printf("%llu\n", (unsigned long long)frames);
}
