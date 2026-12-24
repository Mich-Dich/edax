// A std::unordered_map from std::string_view to the number.
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
static uint32_t command(std::string_view name) {
    static const std::unordered_map<std::string_view, uint32_t> table = {{"help", 1}, {"quit", 2}, {"open", 3}, {"close", 4}, {"save", 5}, {"save_as", 6}, {"undo", 7}, {"redo", 8}, {"cut", 9}, {"copy", 10}, {"paste", 11}, {"delete", 12}, {"select_all", 13}, {"find", 14}, {"replace", 15}, {"goto_line", 16}, {"spawn", 17}, {"destroy", 18}, {"translate", 19}, {"rotate", 20}, {"scale", 21}, {"duplicate", 22}, {"group", 23}, {"ungroup", 24}, {"play", 25}, {"pause", 26}, {"stop", 27}, {"step", 28}, {"build", 29}, {"run", 30}, {"profile", 31}, {"screenshot", 32}, {"load_scene", 33}, {"save_scene", 34}, {"reload_shaders", 35}, {"toggle_grid", 36}, {"toggle_stats", 37}, {"set_camera", 38}, {"bake_light", 39}, {"exit", 40}};
    auto it = table.find(name); return it == table.end() ? 0 : it->second;
}
int main() {
    const char* names[44] = {"help", "quit", "open", "close", "save", "save_as", "undo", "redo", "cut", "copy", "paste", "delete", "select_all", "find", "replace", "goto_line", "spawn", "destroy", "translate", "rotate", "scale", "duplicate", "group", "ungroup", "play", "pause", "stop", "step", "build", "run", "profile", "screenshot", "load_scene", "save_scene", "reload_shaders", "toggle_grid", "toggle_stats", "set_camera", "bake_light", "exit", "rebuild", "sav", "toggle_gird", "unknown_command"};
    std::vector<std::string> input; uint32_t seed = 12345;
    for (uint32_t i = 0; i < 200000; ++i) { seed = seed * 1664525u + 1013904223u; input.emplace_back(names[(seed >> 12) % 44]); }
    uint64_t sum = 0;
    for (int pass = 0; pass < 40; ++pass) for (const std::string& name : input) sum += command(name);
    std::printf("%llu\n", (unsigned long long)sum);
}
