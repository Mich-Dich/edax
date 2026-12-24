// std::source_location as a default argument, the level as a template argument.
#include <cstdint>
#include <cstdio>
#include <source_location>
#include <string_view>
enum class level : uint8_t { trace, info, error };
struct tally { uint64_t calls = 0, lines = 0, names = 0; };
template<level At> __attribute__((noinline)) void count(tally& t, uint64_t value, std::source_location where = std::source_location::current()) {
    if constexpr (At == level::trace) t.calls += 1;
    else { t.calls += value & 1; t.lines += where.line(); t.names += std::string_view("main").size() * (where.function_name()[0] != 0); }
}
static void twice(tally& t, uint64_t value, std::source_location where = std::source_location::current()) { count<level::info>(t, value, where); count<level::error>(t, value, where); }
int main() {
    tally t;
    for (uint64_t i = 0; i < 25000000; ++i) { count<level::trace>(t, i); count<level::info>(t, i); twice(t, i); }
    std::printf("%llu %llu %s\n", (unsigned long long)t.calls, (unsigned long long)t.names, t.lines % 25000000 == 0 ? "true" : "false");
}
