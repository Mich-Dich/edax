// UTF-8 decoded by hand into a std::u32string, classes by comparisons.
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
static int class_of(char32_t c) {
    if (c == U' ') return 0;
    if (c >= U'0' && c <= U'9') return 1;
    if (c >= U'a' && c <= U'z') return 2;
    if (c >= U'A' && c <= U'Z') return 3;
    if (c >= 0x370 && c <= 0x3FF) return 4;
    if (c >= 0x1F300 && c <= 0x1FAFF) return 5;
    return 6;
}
static std::u32string chars(std::string_view s) {
    std::u32string out; out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        unsigned char b = s[i];
        if (b < 0x80) { out.push_back(b); i += 1; }
        else if (b < 0xE0) { out.push_back(char32_t(b & 31) << 6 | (s[i + 1] & 63)); i += 2; }
        else if (b < 0xF0) { out.push_back(char32_t(b & 15) << 12 | char32_t(s[i + 1] & 63) << 6 | (s[i + 2] & 63)); i += 3; }
        else { out.push_back(char32_t(b & 7) << 18 | char32_t(s[i + 1] & 63) << 12 | char32_t(s[i + 2] & 63) << 6 | (s[i + 3] & 63)); i += 4; }
    }
    return out;
}
int main() {
    const char* words[8] = {"Edax ", "grüße ", "λόγος ", "42 ", "🚀 ", "render ", "Ωmega7 ", "naïve "};
    std::string text; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 300000; ++i) { seed = seed * 1664525u + 1013904223u; text += words[(seed >> 16) % 8]; }
    uint64_t counts[7] = {}, shifted = 0;
    for (int pass = 0; pass < 40; ++pass) for (char32_t c : chars(text)) {
        counts[class_of(c)] += 1; uint32_t o = uint32_t(c) ^ 0x20;
        if (o <= 0x10FFFF && (o < 0xD800 || o > 0xDFFF)) shifted += o;
    }
    std::printf("%zu %llu %llu %llu %llu %llu %llu %llu %llu\n", text.size(), (unsigned long long)counts[0], (unsigned long long)counts[1], (unsigned long long)counts[2],
        (unsigned long long)counts[3], (unsigned long long)counts[4], (unsigned long long)counts[5], (unsigned long long)counts[6], (unsigned long long)shifted);
}
