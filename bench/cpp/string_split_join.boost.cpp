// boost::algorithm::split into a std::vector<boost::iterator_range>, joined into a std::string.
#include <boost/algorithm/string/split.hpp>
#include <boost/algorithm/string/classification.hpp>
#include <boost/range/iterator_range.hpp>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
static inline uint32_t next(uint32_t& x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
int main() {
    std::vector<std::string> lines; uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 1000000; ++i) { std::string line; for (int f = 0; f < 8; ++f) { next(x); if (f > 0) line.push_back(','); line += std::to_string(x % 100000); } lines.push_back(std::move(line)); }
    uint64_t check = 0;
    for (int round = 0; round < 3; ++round) {
        std::string joined;
        for (auto& line : lines) {
            std::vector<boost::iterator_range<std::string::const_iterator>> fields;
            boost::algorithm::split(fields, line, boost::algorithm::is_any_of(","));
            for (size_t f = 0; f < fields.size(); ++f) { if (f > 0) joined.push_back(';'); joined.append(fields[f].begin(), fields[f].end()); }
            joined.push_back('\n'); check += fields.size();
        }
        check += joined.size();
    }
    std::printf("%llu\n", (unsigned long long)check);
}
