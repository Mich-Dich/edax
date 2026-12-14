// The same gap buffer written on std::vector<char> (C++'s standard library has none).
#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
struct gap_buffer {
    std::vector<uint8_t> bytes; size_t gap_start = 0, gap_end = 0;
    size_t length() const { return bytes.size() - (gap_end - gap_start); }
    void move_to(size_t at) { while (gap_start > at) { --gap_start; --gap_end; bytes[gap_end] = bytes[gap_start]; }
                              while (gap_start < at) { bytes[gap_start] = bytes[gap_end]; ++gap_start; ++gap_end; } }
    void grow() { size_t old = bytes.size(), more = old < 64 ? 64 : old, tail = old - gap_end; bytes.resize(old + more);
                  for (size_t i = tail; i > 0; --i) bytes[gap_end + more + i - 1] = bytes[gap_end + i - 1]; gap_end += more; }
    void insert(size_t at, uint8_t c) { if (gap_start == gap_end) grow(); move_to(at); bytes[gap_start++] = c; }
    void erase_before(size_t at) { move_to(at); --gap_start; }
    uint8_t byte(size_t i) const { return i < gap_start ? bytes[i] : bytes[i + (gap_end - gap_start)]; } };
int main() {
    gap_buffer text; uint32_t x = 2463534242u; size_t cursor = 0;
    for (uint32_t i = 0; i < 6000000; ++i) {
        next(x); size_t step = x % 17;
        if (step < 8) cursor = cursor > step ? cursor - step : 0; else cursor = std::min(cursor + step - 8, text.length());
        if (x % 6 == 0 && cursor > 0) { text.erase_before(cursor); --cursor; }
        else { text.insert(cursor, uint8_t(97 + (x >> 8) % 26)); ++cursor; }
    }
    uint64_t hash = 1469598103934665603ull; for (size_t i = 0; i < text.length(); ++i) hash = (hash ^ text.byte(i)) * 1099511628211ull;
    std::printf("%zu %llu\n", text.length(), (unsigned long long)hash);
}
