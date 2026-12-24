// std::string::find in a loop.
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
static std::string replace(std::string_view s, std::string_view from, std::string_view to, bool all = true) {
    std::string out; out.reserve(s.size()); size_t at = 0;
    for (size_t hit; (hit = s.find(from, at)) != std::string_view::npos;) { out.append(s, at, hit - at); out += to; at = hit + from.size(); if (!all) break; }
    out.append(s, at); return out;
}
static size_t count(std::string_view s, std::string_view what) { size_t n = 0; for (size_t at = 0; (at = s.find(what, at)) != std::string_view::npos; at += what.size()) ++n; return n; }
static size_t last(std::string_view s, std::string_view what) { size_t p = s.rfind(what); return p == std::string_view::npos ? 0 : p; }
int main() {
    std::vector<std::string> paths; std::string text;
    for (uint32_t i = 0; i < 100000; ++i) { paths.push_back("assets\\boat " + std::to_string(i % 97) + "\\hull_" + std::to_string(i) + ".mesh.bin"); text += paths.back(); text += i % 5 == 0 ? " old_name;\n" : " new;\n"; }
    uint64_t total = 0;
    for (int round = 0; round < 20; ++round) {
        for (const std::string& p : paths) { std::string fixed = replace(p, "\\", "/"), l = replace(fixed, "boat ", "boats/", false); total += last(l, "/") + l.size() + count(p, "\\"); }
        std::string renamed = replace(text, "old_name", "a_longer_name"); total += renamed.size() + count(renamed, "longer") + last(text, "old_name");
    }
    std::printf("%llu\n", (unsigned long long)total);
}
