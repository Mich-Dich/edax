// A chain of compares of std::string_view.
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
static uint32_t command(std::string_view name) {
    if (name == "help") return 1;
    if (name == "quit") return 2;
    if (name == "open") return 3;
    if (name == "close") return 4;
    if (name == "save") return 5;
    if (name == "save_as") return 6;
    if (name == "undo") return 7;
    if (name == "redo") return 8;
    if (name == "cut") return 9;
    if (name == "copy") return 10;
    if (name == "paste") return 11;
    if (name == "delete") return 12;
    if (name == "select_all") return 13;
    if (name == "find") return 14;
    if (name == "replace") return 15;
    if (name == "goto_line") return 16;
    if (name == "spawn") return 17;
    if (name == "destroy") return 18;
    if (name == "translate") return 19;
    if (name == "rotate") return 20;
    if (name == "scale") return 21;
    if (name == "duplicate") return 22;
    if (name == "group") return 23;
    if (name == "ungroup") return 24;
    if (name == "play") return 25;
    if (name == "pause") return 26;
    if (name == "stop") return 27;
    if (name == "step") return 28;
    if (name == "build") return 29;
    if (name == "run") return 30;
    if (name == "profile") return 31;
    if (name == "screenshot") return 32;
    if (name == "load_scene") return 33;
    if (name == "save_scene") return 34;
    if (name == "reload_shaders") return 35;
    if (name == "toggle_grid") return 36;
    if (name == "toggle_stats") return 37;
    if (name == "set_camera") return 38;
    if (name == "bake_light") return 39;
    if (name == "exit") return 40;
    return 0;
}
int main() {
    const char* names[44] = {"help", "quit", "open", "close", "save", "save_as", "undo", "redo", "cut", "copy", "paste", "delete", "select_all", "find", "replace", "goto_line", "spawn", "destroy", "translate", "rotate", "scale", "duplicate", "group", "ungroup", "play", "pause", "stop", "step", "build", "run", "profile", "screenshot", "load_scene", "save_scene", "reload_shaders", "toggle_grid", "toggle_stats", "set_camera", "bake_light", "exit", "rebuild", "sav", "toggle_gird", "unknown_command"};
    std::vector<std::string> input; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 200000; ++i) { seed = seed * 1664525u + 1013904223u; input.emplace_back(names[(seed >> 12) % 44]); }
    uint64_t sum = 0;
    for (int pass = 0; pass < 40; ++pass) for (const std::string& name : input) sum += command(name);
    std::printf("%llu\n", (unsigned long long)sum);
}
