// A constexpr CRC-32 table.
#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
constexpr std::array<uint32_t, 256> crc_table() { std::array<uint32_t, 256> t{};
    for (uint32_t n = 0; n < 256; ++n) { uint32_t c = n; for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1; t[n] = c; } return t; }
constexpr auto table = crc_table();
int main() {
    std::vector<uint8_t> data; data.reserve(16000000); uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 16000000; ++i) data.push_back(uint8_t(next(x)));
    uint64_t total = 0;
    for (uint32_t round = 0; round < 16; ++round) { uint32_t c = 0xffffffffu; for (uint8_t b : data) c = table[(c ^ b) & 0xff] ^ (c >> 8); total += uint64_t(c ^ 0xffffffffu) * (round + 1); }
    std::printf("%llu\n", (unsigned long long)total);
}
