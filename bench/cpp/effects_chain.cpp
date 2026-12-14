// output: not compared (the same chain as std::audio's effects, with hand-written DSP)
#include "audio_dsp.hpp"
#include <cstdio>
int main() {
    const size_t frames = 48000 * 120; std::vector<float> s; s.reserve(frames * 2); uint32_t seed = 12345;
    for (size_t i = 0; i < frames * 2; ++i) { seed = seed * 1664525u + 1013904223u; s.push_back(float(seed >> 8) / 16777216.0f - 0.5f); }
    dsp::biquad low = dsp::biquad::low_pass(2000.0f, 0.707f, 48000.0f); dsp::compressor squeeze(-18.0f, 4.0f, 48000.0f);
    dsp::delay echo(0.25f, 0.4f, 0.3f, 48000.0f, 2); dsp::reverb room(1.5f, 0.25f, 48000.0f); dsp::limiter top(-1.0f, 48000.0f, 2);
    for (size_t at = 0; at < frames; at += 256) { size_t n = std::min<size_t>(256, frames - at); float* b = s.data() + at * 2;
        low.process(b, n, 2); squeeze.process(b, n, 2); echo.process(b, n, 2); room.process(b, n, 2); top.process(b, n, 2); }
    double level = 0.0; for (float x : s) level += std::fabs(x);
    std::printf("%zu %lld\n", frames, (long long)(level / 1000.0));
}
