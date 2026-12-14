// output: not compared (the same notes as std::audio::synth_voice, with hand-written DSP)
#include "audio_dsp.hpp"
#include <cstdio>
static inline float blep(double t, double dt) {
    if (t < dt) { double x = t / dt; return float(x + x - x * x - 1.0); }
    if (t > 1.0 - dt) { double x = (t - 1.0) / dt; return float(x * x + x + x + 1.0); }
    return 0.0f;
}
struct osc {
    double phase = 0.0; int shape; float tri = 0.0f;
    float next(double dt) {
        double t = phase; float v;
        switch (shape) {
            case 0: v = float(std::sin(6.283185307179586 * t)); break;
            case 1: { v = t < 0.5 ? 1.0f : -1.0f; v += blep(t, dt); double s = t + 0.5; if (s >= 1.0) s -= 1.0; v -= blep(s, dt); break; }
            case 2: v = float(2.0 * t - 1.0) - blep(t, dt); break;
            default: { float sq = t < 0.5 ? 1.0f : -1.0f; sq += blep(t, dt); double s = t + 0.5; if (s >= 1.0) s -= 1.0; sq -= blep(s, dt); tri = float(dt) * 4.0f * sq + (1.0f - float(dt)) * tri; v = tri; }
        }
        phase += dt; if (phase >= 1.0) phase -= 1.0; return v;
    }
};
int main() {
    double level = 0.0; size_t frames = 0; std::vector<float> out(12000);
    for (uint32_t n = 0; n < 1600; ++n) {
        float hz = 110.0f * std::pow(2.0f, float(n % 36) / 12.0f); osc a{0.0, int(n % 4)}, b{0.0, int(n % 4)};
        double da = hz / 48000.0, db = hz * std::pow(2.0, 7.0 / 1200.0) / 48000.0;
        dsp::biquad filter = dsp::biquad::low_pass(3000.0f, 2.0f, 48000.0f); float env = 0.0f;
        for (size_t i = 0; i < out.size(); ++i) {
            float t = float(i) / 48000.0f;   // attack 5 ms, decay 50 ms to 0.6, release 40 ms after 0.2 s
            float target = t < 0.005f ? t / 0.005f : t < 0.055f ? 1.0f - (t - 0.005f) / 0.05f * 0.4f : t < 0.2f ? 0.6f : std::max(0.0f, 0.6f - (t - 0.2f) / 0.04f * 0.6f);
            env = target;
            float x = (a.next(da) + b.next(db)) * 0.5f; out[i] = filter.run(x, 0) * env;
        }
        frames += out.size(); for (float x : out) level += std::fabs(x);
    }
    std::printf("%zu %lld\n", frames, (long long)(level / 1000.0));
}
