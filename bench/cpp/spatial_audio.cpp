// output: not compared (the same work as std::audio's 3-D voices, with hand-written DSP)
#include "audio_dsp.hpp"
#include <cstdio>
struct emitter { double x, y, z, vx, vy, vz; };
static emitter place(uint32_t v, double time) {
    double k = double(v), radius = 2.0 + std::fmod(k, 10.0) * 3.0, speed = 0.3 + std::fmod(k, 5.0) * 0.2, angle = time * speed + k;
    return {radius * std::sin(angle), std::fmod(k, 3.0) - 1.0, -radius * std::cos(angle), radius * speed * std::cos(angle), 0.0, radius * speed * std::sin(angle)};
}
int main() {
    std::vector<std::vector<float>> sounds; for (int t = 1; t < 4; ++t) sounds.push_back(dsp::tone(150.0f * float(t)));
    std::vector<dsp::voice> voices; std::vector<float> air(48, 0.0f);
    for (uint32_t v = 0; v < 48; ++v) voices.push_back(dsp::voice{&sounds[v % 3]});
    std::vector<float> block(960 * 2), one(960 * 2); double level = 0.0; size_t frames = 0;
    for (uint32_t step = 0; step < 1500; ++step) {
        double time = double(step) / 50.0; std::fill(block.begin(), block.end(), 0.0f);
        for (uint32_t v = 0; v < 48; ++v) {
            emitter e = place(v, time); double dist = std::sqrt(e.x * e.x + e.y * e.y + e.z * e.z);
            float gain = 0.2f * float(1.0 / std::max(dist, 1.0));                       // inverse falloff
            double toward = -(e.vx * e.x + e.vy * e.y + e.vz * e.z) / std::max(dist, 1e-6); // Doppler
            voices[v].pitch = float(343.0 / std::max(343.0 - toward, 1.0));
            voices[v].set_pan(gain, float(e.x / std::max(dist, 1e-6)));
            std::fill(one.begin(), one.end(), 0.0f); voices[v].mix(one.data(), 960);
            float k = float(std::exp(-dist / 200.0)), a = air[v];                       // air: a one-pole low pass
            for (size_t f = 0; f < 960; ++f) for (int c = 0; c < 2; ++c) { a += (one[f * 2 + c] - a) * k; block[f * 2 + c] += a; }
            air[v] = a;
        }
        frames += 960; for (float x : block) level += std::fabs(x);
    }
    std::printf("%zu %lld\n", frames, (long long)(level / 10000.0));
}
