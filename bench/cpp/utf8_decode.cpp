// The same decoder written in C++ (no standard UTF-8 decoder over bytes).
#include <cstdint>
#include <cstdio>
#include <optional>
#include <utility>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static std::optional<std::pair<uint64_t, uint64_t>> decode(const std::vector<uint8_t>& t) {
    uint64_t count = 0, sum = 0; size_t i = 0, n = t.size();
    while (i < n) {
        uint32_t b = t[i];
        if (b < 0x80) { sum += b; i += 1; }
        else if (b >= 0xc2 && b < 0xe0 && i + 1 < n && (t[i + 1] & 0xc0) == 0x80) { sum += ((b & 0x1f) << 6) | (t[i + 1] & 0x3f); i += 2; }
        else if (b >= 0xe0 && b < 0xf0 && i + 2 < n && (t[i + 1] & 0xc0) == 0x80 && (t[i + 2] & 0xc0) == 0x80) { sum += ((b & 0x0f) << 12) | ((t[i + 1] & 0x3f) << 6) | (t[i + 2] & 0x3f); i += 3; }
        else if (b >= 0xf0 && b < 0xf5 && i + 3 < n && (t[i + 1] & 0xc0) == 0x80 && (t[i + 2] & 0xc0) == 0x80 && (t[i + 3] & 0xc0) == 0x80) {
            sum += ((b & 0x07) << 18) | ((t[i + 1] & 0x3f) << 12) | ((t[i + 2] & 0x3f) << 6) | (t[i + 3] & 0x3f); i += 4; }
        else return std::nullopt;
        ++count;
    }
    return std::make_pair(count, sum);
}
int main() {
    std::vector<uint8_t> text; text.reserve(16000000); uint32_t x = 2463534242u;
    while (text.size() < 16000000) {
        next(x); uint32_t kind = x % 10;
        if (kind < 7) text.push_back(uint8_t(32 + (x >> 8) % 95));
        else if (kind < 9) { uint32_t c = 0x80 + (x >> 8) % 0x780; text.push_back(0xc0 | (c >> 6)); text.push_back(0x80 | (c & 0x3f)); }
        else if ((x >> 20) % 4 != 0) { uint32_t c = 0x800 + (x >> 8) % 0xd000; text.push_back(0xe0 | (c >> 12)); text.push_back(0x80 | ((c >> 6) & 0x3f)); text.push_back(0x80 | (c & 0x3f)); }
        else { uint32_t c = 0x10000 + (x >> 8) % 0xfffff; text.push_back(0xf0 | (c >> 18)); text.push_back(0x80 | ((c >> 12) & 0x3f)); text.push_back(0x80 | ((c >> 6) & 0x3f)); text.push_back(0x80 | (c & 0x3f)); }
    }
    uint64_t count = 0, sum = 0;
    for (int round = 0; round < 10; ++round) { auto r = decode(text); if (!r) { std::puts("invalid"); return 1; } count += r->first; sum += r->second; }
    std::printf("%llu %llu\n", (unsigned long long)count, (unsigned long long)sum);
}
