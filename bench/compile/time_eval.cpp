// The same three tables made by constexpr functions.
#include <array>
#include <cstdint>
#include <cstdio>
constexpr std::array<uint32_t, 564> primes() {
    std::array<bool, 4096> composite{}; std::array<uint32_t, 564> out{}; size_t n = 0;
    for (size_t i = 2; i < 4096; ++i) { if (composite[i]) continue; out[n++] = uint32_t(i); for (size_t k = i * i; k < 4096; k += i) composite[k] = true; }
    return out;
}
constexpr std::array<uint64_t, 4096> noise() {
    std::array<uint64_t, 4096> out{}; uint64_t x = 88172645463325252ull;
    for (size_t i = 0; i < 4096; ++i) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; out[i] = x; }
    return out;
}
constexpr std::array<uint32_t, 256> crc_table() {
    std::array<uint32_t, 256> t{};
    for (uint32_t n = 0; n < 256; ++n) { uint32_t c = n; for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1; t[n] = c; }
    return t;
}
static constexpr auto prime_table = primes();
static constexpr auto noise_table = noise();
static constexpr auto crc = crc_table();
int main() {
    uint64_t sum = 0;
    for (uint32_t p : prime_table) sum += p;
    for (uint64_t v : noise_table) sum ^= v;
    for (uint32_t c : crc) sum += c;
    std::printf("%llu\n", (unsigned long long)sum);
}
