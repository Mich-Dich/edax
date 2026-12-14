// 16-bit WAV (the same TPDF dither) and QOA (after the reference qoa.h) written in C++.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
struct dither { uint64_t state;
    double next() { state ^= state >> 12; state ^= state << 25; state ^= state >> 27; uint64_t r = state * 0x2545f4914f6cdd1dull; return double(r >> 11) / 9007199254740992.0; }
    double triangular() { double a = next(), b = next(); return a - b; } };
static std::vector<int16_t> to_int16(const std::vector<float>& s, bool dithered, uint64_t seed) {
    dither d{seed == 0 ? 0x9e3779b97f4a7c15ull : seed}; std::vector<int16_t> out; out.reserve(s.size());
    for (float v : s) { double x = double(std::clamp(v, -1.0f, 1.0f)) * 32768.0; if (dithered) x += d.triangular(); out.push_back(int16_t(int64_t(std::clamp(std::floor(x + 0.5), -32768.0, 32767.0)))); }
    return out; }
static void put16(std::vector<uint8_t>& w, uint32_t v) { w.push_back(uint8_t(v)); w.push_back(uint8_t(v >> 8)); }
static void put32(std::vector<uint8_t>& w, uint32_t v) { put16(w, v); put16(w, v >> 16); }
static void put64be(std::vector<uint8_t>& w, uint64_t v) { for (int i = 7; i >= 0; --i) w.push_back(uint8_t(v >> (i * 8))); }
static uint64_t get64be(const uint8_t* p) { uint64_t v = 0; for (int i = 0; i < 8; ++i) v = v << 8 | p[i]; return v; }
static std::vector<uint8_t> encode_wav(const std::vector<float>& s, uint32_t rate, uint32_t ch) {
    std::vector<uint8_t> w; auto tag = [&](const char* t) { w.insert(w.end(), t, t + 4); };
    tag("RIFF"); put32(w, 0); tag("WAVE"); tag("fmt "); put32(w, 16); put16(w, 1); put16(w, ch); put32(w, rate); put32(w, rate * ch * 2); put16(w, ch * 2); put16(w, 16);
    tag("data"); size_t size_at = w.size(); put32(w, 0); size_t start = w.size();
    for (int16_t x : to_int16(s, true, 1)) put16(w, uint16_t(x));
    uint32_t data = uint32_t(w.size() - start); std::memcpy(&w[size_at], &data, 4); if (data % 2) w.push_back(0); uint32_t riff = uint32_t(w.size() - 8); std::memcpy(&w[4], &riff, 4);
    return w; }
static std::vector<float> decode_wav(const std::vector<uint8_t>& f) {   // the chunks this encoder writes
    size_t at = 12, data = 0, size = 0;
    while (at + 8 <= f.size()) { uint32_t n; std::memcpy(&n, &f[at + 4], 4); if (std::memcmp(&f[at], "data", 4) == 0) { data = at + 8; size = n; break; } at += 8 + n + (n & 1); }
    std::vector<float> out; out.reserve(size / 2);
    for (size_t i = 0; i < size / 2; ++i) { int64_t v = int64_t(uint32_t(f[data + i * 2]) | uint32_t(f[data + i * 2 + 1]) << 8); if (v >= 0x8000) v -= 0x10000; out.push_back(float(v) / 32768.0f); }
    return out; }

static const int scalefactors[16] = {1, 7, 21, 45, 84, 138, 211, 304, 421, 562, 731, 928, 1157, 1419, 1715, 2048};
static const int reciprocals[16] = {65536, 9363, 3121, 1457, 781, 475, 311, 216, 156, 117, 90, 71, 57, 47, 39, 32};
static const int quant[17] = {7, 7, 7, 5, 5, 3, 3, 1, 0, 0, 2, 2, 4, 4, 6, 6, 6};
static int dequant[16][8];
struct lms { int history[4] = {0, 0, 0, 0}, weights[4] = {0, 0, 0, 0};
    int predict() const { int p = 0; for (int i = 0; i < 4; ++i) p = int(uint32_t(p) + uint32_t(weights[i]) * uint32_t(history[i])); return p >> 13; }
    void update(int sample, int residual) { int delta = residual >> 4; for (int i = 0; i < 4; ++i) weights[i] = int(uint32_t(weights[i]) + uint32_t(history[i] < 0 ? -delta : delta));
        history[0] = history[1]; history[1] = history[2]; history[2] = history[3]; history[3] = sample; } };
static inline int clamp16(int v) { return std::clamp(v, -32768, 32767); }
static inline int sgn(int v) { return (v > 0) - (v < 0); }
static std::vector<uint8_t> encode_qoa(const std::vector<float>& s, uint32_t rate, uint32_t c) {
    size_t frames = s.size() / c; std::vector<int16_t> pcm = to_int16(s, false, 0);
    std::vector<lms> state(c); std::vector<int> prev(c, 0); for (auto& l : state) { l.weights[2] = -(1 << 13); l.weights[3] = 1 << 14; }
    std::vector<uint8_t> w; w.insert(w.end(), {'q', 'o', 'a', 'f'}); for (int i = 3; i >= 0; --i) w.push_back(uint8_t(uint64_t(frames) >> (i * 8)));
    for (size_t frame_start = 0; frame_start < frames;) {
        size_t fs = std::min<size_t>(5120, frames - frame_start), slices = (fs + 19) / 20, size = 8 + c * 16 + slices * c * 8;
        for (auto& p : prev) p = 0;
        put64be(w, uint64_t(c) << 56 | uint64_t(rate) << 32 | uint64_t(fs) << 16 | size);
        for (size_t ch = 0; ch < c; ++ch) { uint64_t h = 0, wt = 0; for (int i = 0; i < 4; ++i) { h = h << 16 | (uint16_t(state[ch].history[i])); wt = wt << 16 | uint16_t(state[ch].weights[i]); } put64be(w, h); put64be(w, wt); }
        for (size_t at = 0; at < slices; ++at) { size_t si = at * 20, count = std::min<size_t>(20, fs - si);
            for (size_t ch = 0; ch < c; ++ch) {
                uint64_t best_rank = ~0ull, best_slice = 0; lms best_lms = state[ch]; int best_factor = 0;
                for (int tried = 0; tried < 16; ++tried) { int factor = (tried + prev[ch]) % 16; lms st = state[ch]; uint64_t slice = uint64_t(factor), rank = 0;
                    for (size_t k = 0; k < count; ++k) {
                        int sample = pcm[(frame_start + si + k) * c + ch], predicted = st.predict(), residual = sample - predicted;
                        int scaled = int(uint32_t(int(uint32_t(residual) * uint32_t(reciprocals[factor]))) + (1u << 15)) >> 16;
                        scaled = scaled + sgn(residual) - sgn(scaled);
                        int code = quant[std::clamp(scaled, -8, 8) + 8], dq = dequant[factor][code], rec = clamp16(predicted + dq);
                        int squares = 0; for (int i = 0; i < 4; ++i) squares = int(uint32_t(squares) + uint32_t(st.weights[i]) * uint32_t(st.weights[i]));
                        int penalty = (squares >> 18) - 0x8ff; if (penalty < 0) penalty = 0;
                        long long error = sample - rec; rank += uint64_t(error * error + int(uint32_t(penalty) * uint32_t(penalty)));
                        if (rank > best_rank) break;
                        st.update(rec, dq); slice = slice << 3 | uint64_t(code); }
                    if (rank < best_rank) { best_rank = rank; best_slice = slice; best_lms = st; best_factor = factor; } }
                prev[ch] = best_factor; state[ch] = best_lms; best_slice <<= (20 - count) * 3; put64be(w, best_slice); } }
        frame_start += fs; }
    return w; }
static std::vector<float> decode_qoa(const std::vector<uint8_t>& f) {
    uint32_t total = uint32_t(f[4]) << 24 | uint32_t(f[5]) << 16 | uint32_t(f[6]) << 8 | f[7]; size_t at = 8; std::vector<float> out; std::vector<lms> st; size_t done = 0;
    while (done < total && at + 8 <= f.size()) {
        uint64_t fr = get64be(&f[at]); at += 8; size_t c = fr >> 56, fs = (fr >> 16) & 0xffff, slices = (fs + 19) / 20; st.resize(c);
        for (size_t ch = 0; ch < c; ++ch) { uint64_t h = get64be(&f[at]), wt = get64be(&f[at + 8]); at += 16; for (int i = 0; i < 4; ++i) { st[ch].history[i] = int16_t(h >> 48); st[ch].weights[i] = int16_t(wt >> 48); h <<= 16; wt <<= 16; } }
        size_t first = out.size(); out.resize(first + fs * c, 0.0f);
        for (size_t s = 0; s < slices; ++s) { size_t si = s * 20, count = std::min<size_t>(20, fs - si);
            for (size_t ch = 0; ch < c; ++ch) { uint64_t slice = get64be(&f[at]); at += 8; int factor = int(slice >> 60); slice <<= 4;
                for (size_t k = 0; k < count; ++k) { int p = st[ch].predict(); int code = int(slice >> 61); int r = dequant[factor][code]; int v = clamp16(p + r);
                    out[first + (si + k) * c + ch] = float(v) / 32768.0f; slice <<= 3; st[ch].update(v, r); } } }
        done += fs; }
    return out; }
int main() {
    const double steps[8] = {0.75, -0.75, 2.5, -2.5, 4.5, -4.5, 7.0, -7.0};
    for (int s = 0; s < 16; ++s) for (int q = 0; q < 8; ++q) { double v = double(scalefactors[s]) * steps[q]; dequant[s][q] = int(v < 0.0 ? -std::floor(-v + 0.5) : std::floor(v + 0.5)); }
    const size_t frames = 48000 * 30; std::vector<float> s(frames * 2); uint32_t seed = 12345;
    for (size_t i = 0; i < frames * 2; ++i) { seed = seed * 1664525u + 1013904223u; float noise = float(seed >> 8) / 16777216.0f - 0.5f;
        float phase = float(uint32_t((i / 2) % 200)) / 100.0f, wave = phase < 1.0f ? phase - 0.5f : 1.5f - phase; s[i] = wave * 0.8f + noise * 0.1f; }
    uint64_t bytes = 0; long long wav_sum = 0, qoa_sum = 0;
    for (int round = 0; round < 3; ++round) {
        auto wav = encode_wav(s, 48000, 2); for (float x : decode_wav(wav)) wav_sum += (long long)(x * 32768.0f);
        auto qoa = encode_qoa(s, 48000, 2); for (float x : decode_qoa(qoa)) qoa_sum += (long long)(x * 32768.0f);
        bytes += wav.size() + qoa.size(); for (uint8_t x : qoa) bytes += x; }
    std::printf("%llu %lld %lld\n", (unsigned long long)bytes, wav_sum, qoa_sum);
}
