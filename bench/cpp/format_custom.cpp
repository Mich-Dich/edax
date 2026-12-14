// std::formatter specializations for the two types (the derived one written by hand, with Edax's
// "1.0" for whole floats and no exponent form), std::format with width, precision and hex.
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <format>
#include <string>
struct money { int64_t cents; };
struct point { double x, y; };
static std::string edax_float(double v) {   // shortest round-trip digits, never in exponent form, "1.0" for whole numbers
    char buf[64]; auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed); std::string s(buf, r.ptr);
    if (s.find('.') == std::string::npos) s += ".0"; return s; }
template<> struct std::formatter<money> { constexpr auto parse(std::format_parse_context& c) { return c.begin(); }
    auto format(const money& m, std::format_context& c) const { return std::format_to(c.out(), "${}.{:02}", m.cents / 100, m.cents % 100); } };
template<> struct std::formatter<point> { constexpr auto parse(std::format_parse_context& c) { return c.begin(); }
    auto format(const point& p, std::format_context& c) const { return std::format_to(c.out(), "point {{ x: {}, y: {} }}", edax_float(p.x), edax_float(p.y)); } };
int main() {
    std::string out; uint64_t h = 1469598103934665603ull;
    for (uint32_t i = 0; i < 300000; ++i) {
        out.clear(); money m{int64_t(i) * 37}; point p{double(i) * 0.5, double(i % 100)};
        std::format_to(std::back_inserter(out), "{} at {} [{:>8}] {:x} {:.3f}", m, p, i, i, double(i) / 7.0);
        for (unsigned char c : out) h = (h ^ c) * 1099511628211ull;
    }
    std::printf("%llu\n", (unsigned long long)h);
}
