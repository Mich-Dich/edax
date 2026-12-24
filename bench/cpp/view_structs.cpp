// Structs holding std::string_view, numbers with std::from_chars.
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
enum class shape : uint8_t { word, number, sign, end };
struct token { shape what; std::string_view text; };
static bool is_letter(unsigned char b) { return (b >= 97 && b <= 122) || (b >= 65 && b <= 90) || b == 95; }
static bool is_digit(unsigned char b) { return b >= 48 && b <= 57; }
struct tokenizer {
    std::string_view text; size_t at = 0;
    token next() {
        size_t n = text.size(); while (at < n && (unsigned char)text[at] <= 32) ++at;
        if (at == n) return {shape::end, ""};
        size_t from = at; unsigned char first = text[at++];
        if (is_letter(first)) { while (at < n && (is_letter(text[at]) || is_digit(text[at]))) ++at; return {shape::word, text.substr(from, at - from)}; }
        if (is_digit(first)) { while (at < n && is_digit(text[at])) ++at; return {shape::number, text.substr(from, at - from)}; }
        return {shape::sign, text.substr(from, at - from)};
    }
};
int main() {
    std::string source; for (int i = 0; i < 240000; ++i) source += "value_a = call(left, 1024) + rest[17];\n    if (x) { y = 3; }\n";
    uint64_t letters = 0, numbers = 0, signs = 0;
    for (int pass = 0; pass < 8; ++pass) {
        tokenizer t{source};
        for (;;) {
            token k = t.next(); if (k.what == shape::end) break;
            if (k.what == shape::word) letters += k.text.size();
            else if (k.what == shape::number) { uint64_t v = 0; std::from_chars(k.text.data(), k.text.data() + k.text.size(), v); numbers += v; }
            else ++signs;
        }
    }
    std::printf("%llu %llu %llu\n", (unsigned long long)letters, (unsigned long long)numbers, (unsigned long long)signs);
}
