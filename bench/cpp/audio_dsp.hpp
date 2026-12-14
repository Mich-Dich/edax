// Hand-written DSP for the audio benchmarks: the same kinds of algorithms as std::audio (Audio EQ
// Cookbook biquads, Hermite resampling, polyBLEP oscillators, an 8-line feedback delay network),
// not ports of its code, so the outputs are not compared.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace dsp {

constexpr float pi = 3.14159265358979f;

struct biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1[2] = {0, 0}, z2[2] = {0, 0};
    static biquad low_pass(float hz, float q, float rate) {
        float w = 2.0f * pi * hz / rate, c = std::cos(w), alpha = std::sin(w) / (2.0f * q), a0 = 1.0f + alpha;
        biquad f; f.b0 = (1.0f - c) * 0.5f / a0; f.b1 = (1.0f - c) / a0; f.b2 = f.b0; f.a1 = -2.0f * c / a0; f.a2 = (1.0f - alpha) / a0; return f;
    }
    float run(float x, int c) { float y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; }
    void process(float* s, size_t frames, int ch) { for (size_t f = 0; f < frames; ++f) for (int c = 0; c < ch; ++c) s[f * ch + c] = run(s[f * ch + c], c); }
};

inline float db_to_gain(float db) { return std::pow(10.0f, db / 20.0f); }
inline float gain_to_db(float g) { return 20.0f * std::log10(std::max(g, 1e-9f)); }

struct compressor {
    float threshold, ratio, knee = 6.0f, attack, release, env = 0.0f;
    compressor(float t, float r, float rate) : threshold(t), ratio(r), attack(std::exp(-1.0f / (0.005f * rate))), release(std::exp(-1.0f / (0.1f * rate))) {}
    float curve(float in) const {
        float over = in - threshold;
        if (2.0f * over < -knee) return in;
        if (2.0f * std::fabs(over) <= knee) { float k = over + knee * 0.5f; return in + (1.0f / ratio - 1.0f) * k * k / (2.0f * knee); }
        return threshold + over / ratio;
    }
    void process(float* s, size_t frames, int ch) {
        for (size_t f = 0; f < frames; ++f) {
            float peak = 0.0f; for (int c = 0; c < ch; ++c) peak = std::max(peak, std::fabs(s[f * ch + c]));
            float k = peak > env ? attack : release; env = peak + k * (env - peak);
            float in = gain_to_db(env), g = db_to_gain(curve(in) - in);
            for (int c = 0; c < ch; ++c) s[f * ch + c] *= g;
        }
    }
};

struct delay {
    std::vector<float> line; size_t at = 0, length; float feedback, mix, damp[2] = {0, 0};
    delay(float seconds, float fb, float m, float rate, int ch) : line(size_t(seconds * rate) * ch), length(size_t(seconds * rate)), feedback(fb), mix(m) {}
    void process(float* s, size_t frames, int ch) {
        for (size_t f = 0; f < frames; ++f) {
            for (int c = 0; c < ch; ++c) {
                float old = line[at * ch + c]; damp[c] += (old - damp[c]) * 0.3f;
                line[at * ch + c] = s[f * ch + c] + damp[c] * feedback;
                s[f * ch + c] = s[f * ch + c] * (1.0f - mix) + old * mix;
            }
            if (++at == length) at = 0;
        }
    }
};

struct reverb {   // early reflections, then an 8-line feedback delay network with a Hadamard mix
    static constexpr int lines = 8;
    std::vector<float> d[lines]; size_t pos[lines] = {}; float gain[lines], lp[lines] = {}; float mix;
    std::vector<float> early; size_t epos = 0; size_t taps[6];
    reverb(float decay, float m, float rate) : mix(m) {
        const int lengths[lines] = {1031, 1327, 1523, 1801, 2053, 2311, 2591, 2903};
        for (int i = 0; i < lines; ++i) { d[i].assign(lengths[i], 0.0f); gain[i] = std::pow(10.0f, -3.0f * lengths[i] / (decay * rate)); }
        early.assign(size_t(0.08f * rate), 0.0f); const float t[6] = {0.007f, 0.013f, 0.021f, 0.033f, 0.047f, 0.061f}; for (int i = 0; i < 6; ++i) taps[i] = size_t(t[i] * rate);
    }
    void process(float* s, size_t frames, int ch) {
        for (size_t f = 0; f < frames; ++f) {
            float in = 0.0f; for (int c = 0; c < ch; ++c) in += s[f * ch + c]; in /= float(ch);
            early[epos] = in; float er = 0.0f;
            for (int i = 0; i < 6; ++i) er += early[(epos + early.size() - taps[i]) % early.size()] * (0.6f - 0.08f * float(i));
            if (++epos == early.size()) epos = 0;
            float o[lines]; for (int i = 0; i < lines; ++i) { float x = d[i][pos[i]]; lp[i] += (x - lp[i]) * 0.6f; o[i] = lp[i] * gain[i]; }
            for (int h = 1; h < lines; h *= 2) for (int i = 0; i < lines; i += 2 * h) for (int j = i; j < i + h; ++j) { float a = o[j], b = o[j + h]; o[j] = a + b; o[j + h] = a - b; }
            float left = 0.0f, right = 0.0f;
            for (int i = 0; i < lines; ++i) { float v = o[i] * 0.35355339f; d[i][pos[i]] = in * 0.3f + er * 0.1f + v; if (++pos[i] == d[i].size()) pos[i] = 0; if (i % 2 == 0) left += v; else right += v; }
            float wet[2] = {left * 0.25f + er * 0.3f, right * 0.25f + er * 0.3f};
            for (int c = 0; c < ch; ++c) s[f * ch + c] = s[f * ch + c] * (1.0f - mix) + wet[c & 1] * mix;
        }
    }
};

struct limiter {   // 1.5 ms look-ahead: the gain follows the loudest sample still in the window
    float ceiling, release, gain = 1.0f; std::vector<float> buf; std::vector<float> peaks; size_t at = 0, n;
    limiter(float db, float rate, int ch) : ceiling(db_to_gain(db)), release(std::exp(-1.0f / (0.05f * rate))), n(size_t(0.0015f * rate)) { buf.assign(n * ch, 0.0f); peaks.assign(n, 0.0f); }
    void process(float* s, size_t frames, int ch) {
        for (size_t f = 0; f < frames; ++f) {
            float peak = 0.0f; for (int c = 0; c < ch; ++c) peak = std::max(peak, std::fabs(s[f * ch + c]));
            peaks[at] = peak; float most = *std::max_element(peaks.begin(), peaks.end());
            float want = most > ceiling ? ceiling / most : 1.0f; gain = want < gain ? want : want + release * (gain - want);
            for (int c = 0; c < ch; ++c) { float out = buf[at * ch + c] * gain; buf[at * ch + c] = s[f * ch + c]; s[f * ch + c] = out; }
            if (++at == n) at = 0;
        }
    }
};

inline float hermite(float xm1, float x0, float x1, float x2, float t) {
    float c = (x1 - xm1) * 0.5f, v = x0 - x1, w = c + v, a = w + v + (x2 - x0) * 0.5f, b = w + a;
    return ((a * t - b) * t + c) * t + x0;
}

struct voice {   // a looping mono sound, resampled at `pitch`, at constant-power `pan`, with smoothing
    const std::vector<float>* data; double pos = 0.0; float pitch, left, right, gl = 0.0f, gr = 0.0f;
    void set_pan(float volume, float pan) { float angle = (std::clamp(pan, -1.0f, 1.0f) + 1.0f) * pi * 0.25f; left = std::cos(angle) * volume; right = std::sin(angle) * volume; }
    void mix(float* out, size_t frames) {
        const std::vector<float>& d = *data; size_t n = d.size();
        for (size_t f = 0; f < frames; ++f) {
            size_t i = size_t(pos); float t = float(pos - double(i));
            float x = hermite(d[(i + n - 1) % n], d[i], d[(i + 1) % n], d[(i + 2) % n], t);
            gl += (left - gl) * 0.002f; gr += (right - gr) * 0.002f;
            out[f * 2] += x * gl; out[f * 2 + 1] += x * gr;
            pos += pitch; if (pos >= double(n)) pos -= double(n);
        }
    }
};

inline std::vector<float> tone(float hertz) { std::vector<float> s(48000); for (size_t i = 0; i < s.size(); ++i) s[i] = 0.5f * std::sin(6.2831853f * hertz * float(uint32_t(i)) / 48000.0f); return s; }

}  // namespace dsp
