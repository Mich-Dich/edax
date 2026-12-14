// _Float16, and the OCP 8-bit floats converted by hand (the same rounding as std::f8e4m3 and
// std::f8e5m2: to nearest, ties to even).
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
static uint32_t f8_subnormal(uint32_t a, uint32_t shift_base, uint32_t zero_below) {
    uint32_t e = a >> 23; if (e <= zero_below) return 0;
    uint32_t s = shift_base - e, full = (a & 0x7FFFFF) | 0x800000, n = full >> s, rem = full & ((1u << s) - 1), half = 1u << (s - 1);
    if (rem > half || (rem == half && (n & 1) == 1)) n += 1; return n; }
static uint8_t e4m3(float v) {
    uint32_t x = std::bit_cast<uint32_t>(v), sign = (x >> 24) & 0x80, a = x & 0x7FFFFFFF;
    if (a > 0x7F800000) return uint8_t(sign | 0x7F); if (a > 0x43E80000) return uint8_t(sign | 0x7F);
    if (a >= 0x3C800000) { uint32_t r = a + 0x7FFFF + ((a >> 20) & 1); return uint8_t(sign | (((r >> 23) - 120) << 3) | ((r >> 20) & 7)); }
    return uint8_t(sign | f8_subnormal(a, 141, 116)); }
static uint8_t e5m2(float v) {
    uint32_t x = std::bit_cast<uint32_t>(v), sign = (x >> 24) & 0x80, a = x & 0x7FFFFFFF;
    if (a > 0x7F800000) return uint8_t(sign | 0x7E); if (a >= 0x47700000) return uint8_t(sign | 0x7C);
    if (a >= 0x38800000) { uint32_t r = a + 0xFFFFF + ((a >> 21) & 1); return uint8_t(sign | (((r >> 23) - 112) << 2) | ((r >> 21) & 3)); }
    return uint8_t(sign | f8_subnormal(a, 134, 109)); }
static float e4m3_to_f32(uint8_t bits) {
    uint32_t b = bits, sign = (b & 0x80) << 24, e = (b >> 3) & 15, m = b & 7;
    if (e == 15 && m == 7) return std::bit_cast<float>(sign | 0x7FC00000);
    if (e == 0) return std::bit_cast<float>(sign | std::bit_cast<uint32_t>(float(m) * 0.001953125f));
    return std::bit_cast<float>(sign | ((e + 120) << 23) | (m << 20)); }
static float e5m2_to_f32(uint8_t bits) { return float(std::bit_cast<_Float16>(uint16_t(uint16_t(bits) << 8))); }
int main() {
    std::vector<_Float16> a, b; uint32_t seed = 12345;
    for (int i = 0; i < 1000000; ++i) {
        seed = seed * 1664525u + 1013904223u; a.push_back(_Float16(float(seed >> 8) / 16777216.0f * 4.0f - 2.0f));
        seed = seed * 1664525u + 1013904223u; b.push_back(_Float16(float(seed >> 8) / 16777216.0f * 4.0f - 2.0f));
    }
    double dot = 0.0;
    for (int round = 0; round < 20; ++round) { float s = 0.0f; for (size_t i = 0; i < a.size(); ++i) s += float(_Float16(float(a[i]) * float(b[i]))); dot += double(s); }
    uint64_t bits = 0; double back = 0.0;
    for (uint32_t i = 0; i < 20000000; ++i) {
        seed = seed * 1664525u + 1013904223u; float v = (float(seed >> 8) / 16777216.0f - 0.5f) * 600.0f;
        uint8_t x = e4m3(v), y = e5m2(v); bits += uint64_t(x) + uint64_t(y);
        if ((x & 0x7F) != 0x7F) back += double(e4m3_to_f32(x));
        back += double(e5m2_to_f32(y));
    }
    std::printf("%lld %llu %lld\n", (long long)(dot * 1000.0), (unsigned long long)bits, (long long)back);
}
