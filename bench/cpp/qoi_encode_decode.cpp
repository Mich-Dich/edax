// A QOI encoder and decoder written to the specification in C++ (the reference qoi.h is not packaged).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
struct px { uint8_t r, g, b, a; };
static inline int hash(px p) { return (p.r * 3 + p.g * 5 + p.b * 7 + p.a * 11) % 64; }
static std::vector<uint8_t> encode(const std::vector<uint8_t>& in, uint32_t w, uint32_t h) {
    std::vector<uint8_t> out; out.reserve(size_t(w) * h * 5 + 22);
    auto put32 = [&](uint32_t v) { out.push_back(v >> 24); out.push_back(v >> 16); out.push_back(v >> 8); out.push_back(v); };
    out.insert(out.end(), {'q', 'o', 'i', 'f'}); put32(w); put32(h); out.push_back(4); out.push_back(0);
    px index[64] = {}; px prev{0, 0, 0, 255}; int run = 0; size_t n = size_t(w) * h;
    for (size_t i = 0; i < n; ++i) {
        px p{in[i * 4], in[i * 4 + 1], in[i * 4 + 2], in[i * 4 + 3]};
        if (std::memcmp(&p, &prev, 4) == 0) { if (++run == 62 || i == n - 1) { out.push_back(0xc0 | (run - 1)); run = 0; } continue; }
        if (run > 0) { out.push_back(0xc0 | (run - 1)); run = 0; }
        int hp = hash(p);
        if (std::memcmp(&index[hp], &p, 4) == 0) out.push_back(uint8_t(hp));
        else { index[hp] = p;
            if (p.a == prev.a) { int8_t vr = int8_t(p.r - prev.r), vg = int8_t(p.g - prev.g), vb = int8_t(p.b - prev.b), vgr = int8_t(vr - vg), vgb = int8_t(vb - vg);
                if (vr > -3 && vr < 2 && vg > -3 && vg < 2 && vb > -3 && vb < 2) out.push_back(0x40 | (vr + 2) << 4 | (vg + 2) << 2 | (vb + 2));
                else if (vgr > -9 && vgr < 8 && vg > -33 && vg < 32 && vgb > -9 && vgb < 8) { out.push_back(0x80 | (vg + 32)); out.push_back((vgr + 8) << 4 | (vgb + 8)); }
                else { out.push_back(0xfe); out.push_back(p.r); out.push_back(p.g); out.push_back(p.b); } }
            else { out.push_back(0xff); out.push_back(p.r); out.push_back(p.g); out.push_back(p.b); out.push_back(p.a); } }
        prev = p;
    }
    out.insert(out.end(), {0, 0, 0, 0, 0, 0, 0, 1}); return out; }
static std::vector<uint8_t> decode(const std::vector<uint8_t>& f) {
    uint32_t w = f[4] << 24 | f[5] << 16 | f[6] << 8 | f[7], h = f[8] << 24 | f[9] << 16 | f[10] << 8 | f[11];
    std::vector<uint8_t> out(size_t(w) * h * 4); px index[64] = {}; px p{0, 0, 0, 255}; size_t at = 14, end = f.size() - 8; int run = 0;
    for (size_t i = 0; i < size_t(w) * h; ++i) {
        if (run > 0) --run;
        else if (at < end) { uint8_t b = f[at++];
            if (b == 0xfe) { p.r = f[at++]; p.g = f[at++]; p.b = f[at++]; }
            else if (b == 0xff) { p.r = f[at++]; p.g = f[at++]; p.b = f[at++]; p.a = f[at++]; }
            else if ((b & 0xc0) == 0x00) p = index[b];
            else if ((b & 0xc0) == 0x40) { p.r += ((b >> 4) & 3) - 2; p.g += ((b >> 2) & 3) - 2; p.b += (b & 3) - 2; }
            else if ((b & 0xc0) == 0x80) { uint8_t b2 = f[at++]; int vg = (b & 0x3f) - 32; p.r += vg - 8 + ((b2 >> 4) & 0x0f); p.g += vg; p.b += vg - 8 + (b2 & 0x0f); }
            else run = b & 0x3f;
            index[hash(p)] = p; }
        std::memcpy(&out[i * 4], &p, 4);
    }
    return out; }
int main() {
    const uint32_t w = 1920, h = 1080; std::vector<uint8_t> px_; uint32_t seed = 12345;
    for (uint32_t y = 0; y < h; ++y) for (uint32_t x = 0; x < w; ++x) { seed = seed * 1664525u + 1013904223u; uint32_t noise = (seed >> 28) & 3;
        px_.push_back(uint8_t((x / 4 + noise) % 256)); px_.push_back(uint8_t(y / 4 % 256)); px_.push_back(uint8_t((x + y) / 64 % 256)); px_.push_back(255); }
    uint64_t file_sum = 0, pixel_sum = 0;
    for (int round = 0; round < 10; ++round) { auto file = encode(px_, w, h); for (uint8_t b : file) file_sum += b; auto back = decode(file); for (uint8_t b : back) pixel_sum += b; }
    std::printf("%llu %llu\n", (unsigned long long)file_sum, (unsigned long long)pixel_sum);
}
