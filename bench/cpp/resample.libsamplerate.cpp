// libsamplerate (Secret Rabbit Code) at SRC_SINC_MEDIUM_QUALITY (about -100 dB, like Edax's `best`):
// the same stream in blocks of 4096 frames.
#include <samplerate.h>
#include <cmath>
#include <cstdio>
#include <vector>
int main() {
    std::vector<float> input;
    for (unsigned i = 0; i < 2646000; ++i) { float t = float(i) / 44100.0f; input.push_back(std::sin(t * 2765.0f) * 0.5f); input.push_back(std::sin(t * 1382.0f) * 0.4f); }
    int err = 0;
    SRC_STATE* s = src_new(SRC_SINC_MEDIUM_QUALITY, 2, &err);
    std::vector<float> output, block(16384);
    for (size_t at = 0; at < input.size(); at += 8192) {
        size_t end = std::min(at + 8192, input.size());
        SRC_DATA d{};
        d.data_in = input.data() + at; d.input_frames = long((end - at) / 2);
        d.data_out = block.data(); d.output_frames = long(block.size() / 2);
        d.src_ratio = 48000.0 / 44100.0; d.end_of_input = 0;
        while (d.input_frames > 0) {
            src_process(s, &d);
            output.insert(output.end(), block.begin(), block.begin() + d.output_frames_gen * 2);
            d.data_in += d.input_frames_used * 2; d.input_frames -= d.input_frames_used;
        }
    }
    src_delete(s);
    std::printf("%zu\n", output.size() / 2 / 1000);
}
