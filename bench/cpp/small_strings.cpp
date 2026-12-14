// std::string (libstdc++ keeps up to 15 bytes inline).
#include <cstdint>
#include <cstdio>
#include <string>
int main() {
    std::string previous; uint64_t equal = 0, bytes = 0, first = 0;
    for (uint32_t i = 0; i < 5000000; ++i) {
        std::string s; uint32_t length = i % 22 + 1, v = i;
        for (uint32_t k = 0; k < length; ++k) { s.push_back(char(97 + v % 26)); v = v / 3 + k; }
        if (s == previous) ++equal;
        std::string copy = s; bytes += copy.size(); first += uint8_t(copy[0]);
        previous = std::move(s);
    }
    std::printf("%llu %llu %llu\n", (unsigned long long)equal, (unsigned long long)bytes, (unsigned long long)first);
}
