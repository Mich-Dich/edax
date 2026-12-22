// The same draw queue with the same radix sort on std::vector.
#include <cstdint>
#include <cstdio>
#include <vector>
struct draw { uint32_t mesh, material, layer; float depth; };
static void radix_pass(const std::vector<uint64_t>& from, std::vector<uint64_t>& to, uint64_t shift) {
    size_t count[2048] = {};
    for (uint64_t k : from) count[(k >> shift) & 2047] += 1;
    size_t at = 0;
    for (size_t i = 0; i < 2048; ++i) { size_t n = count[i]; count[i] = at; at += n; }
    for (uint64_t k : from) { size_t bucket = (k >> shift) & 2047; to[count[bucket]] = k; count[bucket] += 1; }
}
int main() {
    const size_t n = 500000;
    std::vector<draw> draws(n);
    std::vector<uint64_t> keys(n), scratch(n);
    uint32_t seed = 99; uint64_t batches = 0, check = 0;
    for (uint32_t frame = 0; frame < 16; ++frame) {
        for (size_t i = 0; i < n; ++i) {
            seed = seed * 1664525u + 1013904223u; uint32_t a = seed >> 8;
            seed = seed * 1664525u + 1013904223u; uint32_t b = seed >> 8;
            draws[i] = {a % 3000, (a >> 12) % 400, b % 4, float(b) / 16777216.0f};
        }
        for (size_t i = 0; i < n; ++i) {
            const draw& d = draws[i];
            uint64_t depth = uint64_t(uint32_t(d.depth * 16777215.0f));
            keys[i] = (uint64_t(d.layer) << 60) | (uint64_t(d.material) << 44) | (depth << 20) | uint64_t(i);
        }
        radix_pass(keys, scratch, 0); radix_pass(scratch, keys, 11); radix_pass(keys, scratch, 22);
        radix_pass(scratch, keys, 33); radix_pass(keys, scratch, 44); radix_pass(scratch, keys, 55);
        uint32_t material = 0xffffffffu, mesh = 0xffffffffu;
        for (size_t i = 0; i < n; ++i) {
            const draw& d = draws[keys[i] & 0xfffff];
            if (d.material != material || d.mesh != mesh) { ++batches; material = d.material; mesh = d.mesh; }
            check = check * 31 + d.mesh;
        }
    }
    std::printf("%llu %llu\n", (unsigned long long)batches, (unsigned long long)check);
}
