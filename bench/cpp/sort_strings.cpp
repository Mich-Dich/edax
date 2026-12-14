// std::sort on std::vector<std::string>, and std::sort with a comparator on the lengths.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
int main() {
    std::vector<std::string> words; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 1000000; ++i) {
        std::string w; seed = seed * 1664525u + 1013904223u; uint32_t length = 3 + (seed >> 28) % 12;
        for (uint32_t k = 0; k < length; ++k) { seed = seed * 1664525u + 1013904223u; w.push_back(char(97 + (seed >> 24) % 26)); }
        words.push_back(std::move(w));
    }
    uint64_t check = 0;
    for (int round = 0; round < 3; ++round) { auto copy = words; std::sort(copy.begin(), copy.end()); check += uint8_t(copy[0][0]) + copy[500000].size() + uint8_t(copy[999999][0]); }
    std::sort(words.begin(), words.end(), [](const std::string& a, const std::string& b) { return a.size() < b.size(); });
    check += words[0].size() + words[999999].size();
    std::printf("%llu\n", (unsigned long long)check);
}
