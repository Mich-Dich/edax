// output: not compared (the same work as std::audio::mixer, with hand-written DSP)
#include "audio_dsp.hpp"
#include <cstdio>
int main() {
    std::vector<std::vector<float>> sounds; for (int t = 1; t < 5; ++t) sounds.push_back(dsp::tone(110.0f * float(t)));
    std::vector<dsp::voice> voices;
    for (uint32_t v = 0; v < 64; ++v) { float k = float(v); dsp::voice x{&sounds[v % 4]}; x.pitch = 0.5f + std::fmod(k, 11.0f) * 0.1f; x.set_pan(0.02f + std::fmod(k, 7.0f) * 0.002f, std::fmod(k, 9.0f) / 4.0f - 1.0f); voices.push_back(x); }
    std::vector<float> block(1024 * 2); double level = 0.0; size_t frames = 0;
    for (size_t done = 0; done < 48000 * 60; done += 1024) {
        size_t n = std::min<size_t>(1024, 48000 * 60 - done);
        std::fill(block.begin(), block.end(), 0.0f);
        for (auto& v : voices) v.mix(block.data(), n);
        for (size_t i = 0; i < n * 2; ++i) { float x = std::clamp(block[i], -1.0f, 1.0f); level += std::fabs(x); }   // the master bus's limit, simplified
        frames += n;
    }
    std::printf("%zu %lld\n", frames, (long long)(level / 100000.0));
}
