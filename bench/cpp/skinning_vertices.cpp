// The same skinning on std::vector<float>.
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t count = 300000, bones = 128;
    std::vector<float> px, py, pz, weight; std::vector<uint8_t> bone; uint32_t seed = 2468;
    for (size_t i = 0; i < count; ++i) {
        float r[7]; for (int k = 0; k < 7; ++k) { seed = seed * 1664525u + 1013904223u; r[k] = float(seed >> 8) / 16777216.0f; }
        px.push_back(r[0] * 2.0f - 1.0f); py.push_back(r[1] * 2.0f - 1.0f); pz.push_back(r[2] * 2.0f - 1.0f);
        float total = r[3] + r[4] + r[5] + r[6] + 0.01f;
        for (int k = 0; k < 4; ++k) { seed = seed * 1664525u + 1013904223u; bone.push_back(uint8_t((seed >> 8) % 128)); weight.push_back((r[3 + k] + 0.0025f) / total); }
    }
    std::vector<float> base;
    for (size_t i = 0; i < bones * 12; ++i) { seed = seed * 1664525u + 1013904223u; base.push_back(float(seed >> 8) / 16777216.0f * 2.0f - 1.0f); }
    std::vector<float> palette(bones * 12, 0.0f), ox(count, 0.0f), oy(count, 0.0f), oz(count, 0.0f);
    long long sum = 0;
    for (uint32_t frame = 0; frame < 40; ++frame) {
        float t = float(frame) * 0.001f;
        for (size_t i = 0; i < bones * 12; ++i) palette[i] = base[i] + t * base[(i * 7) % (bones * 12)];
        for (size_t i = 0; i < count; ++i) {
            float x = px[i], y = py[i], z = pz[i], rx = 0.0f, ry = 0.0f, rz = 0.0f;
            for (size_t k = 0; k < 4; ++k) {
                size_t b = size_t(bone[i * 4 + k]) * 12; float w = weight[i * 4 + k];
                rx += w * (palette[b] * x + palette[b + 1] * y + palette[b + 2] * z + palette[b + 3]);
                ry += w * (palette[b + 4] * x + palette[b + 5] * y + palette[b + 6] * z + palette[b + 7]);
                rz += w * (palette[b + 8] * x + palette[b + 9] * y + palette[b + 10] * z + palette[b + 11]);
            }
            ox[i] = rx; oy[i] = ry; oz[i] = rz;
        }
        for (size_t i = 0; i < count; i += 61) sum += (long long)((ox[i] + oy[i] + oz[i]) * 64.0f);
    }
    std::printf("%lld\n", sum);
}
