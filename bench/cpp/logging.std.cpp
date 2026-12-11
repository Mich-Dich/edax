// Without a logging library: a level test, std::format into a line, fwrite to /dev/null.
#include <cstdio>
#include <format>
#include <string>
enum class level { debug, info };
static level min_level = level::info;
int main() {
    FILE* out = std::fopen("/dev/null", "w");
    for (unsigned i = 0; i < 1000000; ++i) {
        if (level::info >= min_level) { std::string line = std::format("info loaded {} meshes in {} ms\n", i, i % 97); std::fwrite(line.data(), 1, line.size(), out); }
        if (level::debug >= min_level) { std::string line = std::format("debug skipped {}\n", i); std::fwrite(line.data(), 1, line.size(), out); }
    }
    std::fclose(out);
    std::printf("2000000\n");
}
