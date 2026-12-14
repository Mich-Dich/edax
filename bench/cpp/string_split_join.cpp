// std::string_view split by find(','), joined into a std::string.
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    std::vector<std::string> lines; uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 1000000; ++i) { std::string line; for (int f = 0; f < 8; ++f) { next(x); if (f > 0) line.push_back(','); line += std::to_string(x % 100000); } lines.push_back(std::move(line)); }
    uint64_t check = 0;
    for (int round = 0; round < 3; ++round) {
        std::string joined;
        for (auto& line : lines) {
            std::vector<std::string_view> fields; std::string_view rest = line;
            while (true) { size_t at = rest.find(','); fields.push_back(rest.substr(0, at)); if (at == std::string_view::npos) break; rest.remove_prefix(at + 1); }
            for (size_t f = 0; f < fields.size(); ++f) { if (f > 0) joined.push_back(';'); joined += fields[f]; }
            joined.push_back('\n'); check += fields.size();
        }
        check += joined.size();
    }
    std::printf("%llu\n", (unsigned long long)check);
}
