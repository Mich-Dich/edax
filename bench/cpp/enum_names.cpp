// Tables written by hand: a switch from the value to the name, a chain of compares back.
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string_view>
#include <vector>
enum class key : uint16_t { space = 32, comma = 44, minus = 45, enter = 257, tab = 258, backspace = 259, insert = 260, delete_key = 261, right = 262, left = 263, down = 264, up = 265, page_up = 266, page_down = 267, home = 268, end_key = 269, caps_lock = 280, scroll_lock = 281, num_lock = 282, print_screen = 283, pause = 284, f1 = 290, f2 = 291, f3 = 292 };
static std::string_view name_of(key k) {
    switch (k) {
        case key::space: return "space";
        case key::comma: return "comma";
        case key::minus: return "minus";
        case key::enter: return "enter";
        case key::tab: return "tab";
        case key::backspace: return "backspace";
        case key::insert: return "insert";
        case key::delete_key: return "delete_key";
        case key::right: return "right";
        case key::left: return "left";
        case key::down: return "down";
        case key::up: return "up";
        case key::page_up: return "page_up";
        case key::page_down: return "page_down";
        case key::home: return "home";
        case key::end_key: return "end_key";
        case key::caps_lock: return "caps_lock";
        case key::scroll_lock: return "scroll_lock";
        case key::num_lock: return "num_lock";
        case key::print_screen: return "print_screen";
        case key::pause: return "pause";
        case key::f1: return "f1";
        case key::f2: return "f2";
        case key::f3: return "f3";
    }
    return "";
}
static std::optional<key> from_value(uint16_t v) {
    switch (v) {
        case 32: case 44: case 45: case 257: case 258: case 259: case 260: case 261: case 262: case 263: case 264: case 265: case 266: case 267: case 268: case 269: case 280: case 281: case 282: case 283: case 284: case 290: case 291: case 292: return key(v);
        default: return std::nullopt;
    }
}
static std::optional<key> from_name(std::string_view t) {
    if (t == "space") return key::space;
    if (t == "comma") return key::comma;
    if (t == "minus") return key::minus;
    if (t == "enter") return key::enter;
    if (t == "tab") return key::tab;
    if (t == "backspace") return key::backspace;
    if (t == "insert") return key::insert;
    if (t == "delete_key") return key::delete_key;
    if (t == "right") return key::right;
    if (t == "left") return key::left;
    if (t == "down") return key::down;
    if (t == "up") return key::up;
    if (t == "page_up") return key::page_up;
    if (t == "page_down") return key::page_down;
    if (t == "home") return key::home;
    if (t == "end_key") return key::end_key;
    if (t == "caps_lock") return key::caps_lock;
    if (t == "scroll_lock") return key::scroll_lock;
    if (t == "num_lock") return key::num_lock;
    if (t == "print_screen") return key::print_screen;
    if (t == "pause") return key::pause;
    if (t == "f1") return key::f1;
    if (t == "f2") return key::f2;
    if (t == "f3") return key::f3;
    return std::nullopt;
}
int main() {
    std::vector<key> keys; uint32_t seed = 12345;
    while (keys.size() < 4096) { seed = seed * 1664525u + 1013904223u; if (auto k = from_value(uint16_t((seed >> 16) % 300))) keys.push_back(*k); }
    uint64_t letters = 0, tags = 0, found = 0;
    for (uint32_t pass = 0; pass < 6000; ++pass) {
        for (key k : keys) { letters += name_of(k).size(); tags += uint16_t(k); }
        if (pass % 4 == 0) for (key k : keys) if (auto back = from_name(name_of(k))) found += uint16_t(*back);
    }
    std::printf("%llu %llu %llu\n", (unsigned long long)letters, (unsigned long long)tags, (unsigned long long)found);
}
