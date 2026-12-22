// The same mix on std::vector<float>.
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t voices = 64, buses = 8, block = 256;
    std::vector<uint32_t> phase, step; std::vector<float> gain; std::vector<size_t> bus_of; uint32_t seed = 440;
    for (size_t v = 0; v < voices; ++v) {
        seed = seed * 1664525u + 1013904223u;
        phase.push_back(seed); step.push_back(4000000u + (seed >> 8) % 60000000u); gain.push_back(0.02f + float((seed >> 12) % 100) * 0.0008f); bus_of.push_back(v % buses);
    }
    std::vector<float> bus(buses * block, 0.0f), state(buses, 0.0f), master(block, 0.0f);
    long long sum = 0;
    for (uint32_t n = 0; n < 18750; ++n) {
        for (size_t i = 0; i < buses * block; ++i) bus[i] = 0.0f;
        for (size_t v = 0; v < voices; ++v) {
            size_t to = bus_of[v] * block; uint32_t p = phase[v], s = step[v]; float g = gain[v];
            for (size_t i = 0; i < block; ++i) { bus[to + i] += (float(p >> 8) / 8388608.0f - 1.0f) * g; p += s; }
            phase[v] = p;
        }
        for (size_t i = 0; i < block; ++i) master[i] = 0.0f;
        for (size_t b = 0; b < buses; ++b) {
            float keep = 0.2f + float(b) * 0.1f, low = state[b];
            for (size_t i = 0; i < block; ++i) { low += (bus[b * block + i] - low) * keep; master[i] += low; }
            state[b] = low;
        }
        for (size_t i = 0; i < block; ++i) { float x = master[i], size = x < 0.0f ? 0.0f - x : x; sum += (long long)(x / (1.0f + size) * 32767.0f); }
    }
    std::printf("%lld\n", sum);
}
