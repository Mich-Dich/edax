// A table of names and function pointers written by hand.
#include <bit>
#include <cstdint>
#include <cstdio>
#include <string_view>
struct shell { uint64_t state = 1, ran = 0; };
struct entry { std::string_view word; void (*call)(shell&); };
static const entry commands[] = {
    {"add", [](shell& s) { s.state += 3; }}, {"halve", [](shell& s) { s.state = s.state / 2 + 1; }}, {"invert", [](shell& s) { s.state = ~s.state; }},
    {"mask", [](shell& s) { s.state &= 0xFFFFFFFFFFFFull; }}, {"mix", [](shell& s) { s.state = (s.state ^ (s.state >> 9)) * 0x9E3779B97F4A7C15ull; }},
    {"negate", [](shell& s) { s.state = 0 - s.state; }}, {"next", [](shell& s) { s.state += 1; }}, {"reset", [](shell& s) { s.state = 17; }},
    {"rotate", [](shell& s) { s.state = std::rotl(s.state, 7); }}, {"shift", [](shell& s) { s.state >>= 3; }}, {"spread", [](shell& s) { s.state |= s.state << 1; }},
    {"double", [](shell& s) { s.state *= 2; }}};
static bool run(shell& s, std::string_view word) { for (const entry& e : commands) if (e.word == word) { e.call(s); ++s.ran; return true; } return false; }
int main() {
    const std::string_view words[14] = {"add", "double", "halve", "invert", "reset", "rotate", "shift", "mask", "mix", "next", "negate", "spread", "help", "rotat"};
    shell s; uint32_t seed = 12345; uint64_t unknown = 0;
    for (uint32_t i = 0; i < 20000000; ++i) { seed = seed * 1664525u + 1013904223u; if (!run(s, words[(seed >> 12) % 14])) ++unknown; }
    std::printf("%llu %llu %llu\n", (unsigned long long)s.state, (unsigned long long)s.ran, (unsigned long long)unknown);
}
