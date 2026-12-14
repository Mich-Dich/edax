// The same machine written as code: a switch per state (what a compiled state machine library ends up as).
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
    const size_t n = 10000; std::vector<uint32_t> states(n, 0); std::vector<float> values;
    for (size_t i = 0; i < n; ++i) { values.push_back(0.0f); values.push_back(10.0f); values.push_back(100.0f); values.push_back(0.0f); }
    uint32_t seed = 12345; uint64_t taken = 0, respawned = 0;
    for (int step = 0; step < 500; ++step) for (size_t i = 0; i < n; ++i) {
        seed = seed * 1664525u + 1013904223u; uint32_t r = seed >> 8; float* v = &values[i * 4];
        v[0] = float(r & 1023) / 1023.0f; v[1] = float((r >> 10) & 1023) / 64.0f;
        if (((r >> 20) & 63) == 0) { v[3] = 1.0f; v[2] = v[2] - 9.0f; }
        uint32_t s = states[i]; int next = -1;
        switch (s) {
            case 0: if (v[0] > 0.1f) next = 1; else if (v[1] < 2.0f) next = 3; break;
            case 1: if (v[0] <= 0.1f) next = 0; else if (v[0] > 0.6f) next = 2; else if (v[1] < 2.0f) next = 3; break;
            case 2: if (v[0] <= 0.6f) next = 1; else if (v[1] < 2.0f) next = 3; break;
            case 3: if (v[1] >= 2.0f) next = 0; break;
            case 4: if (v[3] == 0.0f && v[2] > 0.0f) next = 0; break;
        }
        if (next < 0 && s != 5 && v[2] <= 0.0f) next = 5;
        if (next < 0 && s != 4 && v[3] != 0.0f && v[2] > 0.0f) { next = 4; v[3] = 0.0f; }
        if (next >= 0) { states[i] = uint32_t(next); ++taken; }
        if (states[i] == 5) { states[i] = 0; v[2] = 100.0f; ++respawned; }
    }
    uint64_t count[6] = {}; for (uint32_t s : states) ++count[s];
    std::printf("%llu %llu %llu %llu %llu %llu %llu\n", (unsigned long long)taken, (unsigned long long)respawned, (unsigned long long)count[0], (unsigned long long)count[1], (unsigned long long)count[2], (unsigned long long)count[3], (unsigned long long)count[4]);
}
