// std::vector<std::string> moved element by element.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
int main() {
    std::vector<std::string> a;
    for (uint32_t i = 0; i < 1000000; ++i) { std::string s; s.reserve(40); for (int k = 0; k < 40; ++k) s.push_back(k == 0 ? char(97 + i % 26) : 'x'); a.push_back(std::move(s)); }
    for (int round = 0; round < 20; ++round) {
        std::vector<std::string> b; b.reserve(a.size());
        if (round % 2 == 0) { for (auto& s : a) b.push_back(std::move(s)); a.clear(); }
        else { while (!a.empty()) { b.push_back(std::move(a.back())); a.pop_back(); } }
        a = std::move(b);
    }
    uint64_t check = 0; for (size_t i = 0; i < a.size(); ++i) check += uint64_t((unsigned char)a[i][0]) * (i % 7 + 1);
    std::printf("%zu %llu\n", a.size(), (unsigned long long)check);
}
