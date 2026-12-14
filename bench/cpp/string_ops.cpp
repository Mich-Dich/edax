// std::string_view: find-based splitting, a trim, starts_with, ends_with, find, substr,
// std::from_chars, ==, and std::string::append.
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
static std::string_view trim(std::string_view s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\n' || s[b] == '\r')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\n' || s[e - 1] == '\r')) --e;
    return s.substr(b, e - b);
}
static std::vector<std::string_view> split(std::string_view s, char c) {
    std::vector<std::string_view> out; size_t start = 0;
    while (true) { size_t at = s.find(c, start); if (at == std::string_view::npos) { out.push_back(s.substr(start)); return out; } out.push_back(s.substr(start, at - start)); start = at + 1; }
}
int main() {
    std::string text; uint32_t seed = 12345; char buf[128];
    for (uint32_t i = 0; i < 200000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        int n = std::snprintf(buf, sizeof buf, "  item%u, %u ,%s  ,note-%u\n", i % 977, seed >> 12, i % 5 == 0 ? "red" : "blue", seed % 97); text.append(buf, size_t(n));
    }
    uint64_t count = 0, found = 0; int64_t numbers = 0;
    for (int round = 0; round < 5; ++round) {
        std::string rebuilt; rebuilt.reserve(text.size());
        for (std::string_view line : split(text, '\n')) {
            std::string_view t = trim(line); if (t.empty()) continue;
            std::vector<std::string_view> fields = split(t, ',');
            std::string_view name = trim(fields[0]);
            if (name.starts_with("item1")) count += 1;
            if (trim(fields[2]) == "red") count += 2;
            if (fields[3].ends_with("7")) count += 3;
            if (t.find("note-4") != std::string_view::npos) count += 5;
            std::string_view num = trim(fields[1]); int64_t v = 0; std::from_chars(num.data(), num.data() + num.size(), v); numbers += v;
            size_t at = t.find(","); if (at != std::string_view::npos) found += at + t.substr(0, at).size();
            rebuilt.append(name); rebuilt.push_back(';');
        }
        found += rebuilt.size();
    }
    std::printf("%llu %lld %llu\n", (unsigned long long)count, (long long)numbers, (unsigned long long)found);
}
