// Boost.Algorithm's split into string views, numbers parsed with Boost.Spirit X3.
#include <boost/algorithm/string/split.hpp>
#include <boost/spirit/home/x3.hpp>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
static uint64_t parse(std::string_view s) {
    uint64_t v = 0;
    auto it = s.begin();
    boost::spirit::x3::parse(it, s.end(), boost::spirit::x3::ulong_long, v);
    return v;
}
int main() {
    std::string text;
    char buf[64];
    for (uint32_t i = 0; i < 1000000; ++i) { int n = std::snprintf(buf, sizeof buf, "%u,%u,name%u\n", i, i % 97, i % 13); text.append(buf, n); }
    uint64_t sum = 0; size_t lines = 0;
    std::vector<std::string_view> rows, parts;
    boost::algorithm::split(rows, text, [](char c) { return c == '\n'; });
    for (std::string_view line : rows) {
        if (line.empty()) continue;
        boost::algorithm::split(parts, line, [](char c) { return c == ','; });
        sum += parse(parts[0]) + parse(parts[1]);
        if (parts[2].starts_with("name1")) ++lines;
    }
    std::printf("%llu %zu\n", (unsigned long long)sum, lines);
}
