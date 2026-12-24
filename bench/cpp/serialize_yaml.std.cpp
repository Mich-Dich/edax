// By hand: the lines of this one shape written with std::to_chars, and read back line by line into the structs (no
// tree, no other YAML understood).
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
struct vec3 { float x = 0, y = 0, z = 0; };
struct entity { std::string name; uint32_t id = 0; bool visible = true; int collider = 0; vec3 position, scale; float mass = 1; std::vector<std::string> tags; };
struct scene { std::string title; std::vector<entity> entities; };
static const char* const shapes[] = {"box", "sphere", "capsule"};
static scene make() {
    scene s; s.title = "level: one";
    for (uint32_t i = 0; i < 20000; ++i) {
        entity e; e.name = "entity " + std::to_string(i); e.id = i; e.visible = i % 3 != 0; e.collider = int(i % 3); e.mass = float(i % 50) * 0.5f;
        e.position = {float(i % 100) * 0.25f, 1.5f, -2.0f}; e.scale = {1.0f, 1.0f, 0.5f};
        for (uint32_t k = 0; k < i % 4; ++k) e.tags.push_back("tag" + std::to_string((i + k) % 20));
        s.entities.push_back(std::move(e));
    }
    return s;
}
static uint64_t check_of(const scene& back) {
    uint64_t check = 0;
    for (auto& e : back.entities) {
        check += uint64_t(e.id) + e.name.size() + uint64_t(e.position.x * 4.0f) + e.tags.size() * 3 + (e.visible ? 1 : 0) + (e.collider == 1 ? 5 : 0) + uint64_t(e.mass * 2.0f);
    }
    return check;
}
static std::string number(float v) { char b[32]; auto r = std::to_chars(b, b + 32, v); std::string s(b, r.ptr); if (s.find_first_of(".en") == s.npos) s += ".0"; return s; }
static std::string vector_text(const vec3& v) { return "{x: " + number(v.x) + ", y: " + number(v.y) + ", z: " + number(v.z) + "}"; }
static std::string save(const scene& s) {
    std::string out = "title: \"" + s.title + "\"\nentities:\n";
    for (auto& e : s.entities) {
        out += "  - name: "; out += e.name; out += "\n    id: "; out += std::to_string(e.id);
        out += "\n    visible: "; out += e.visible ? "true" : "false"; out += "\n    collider: "; out += shapes[e.collider];
        out += "\n    position: "; out += vector_text(e.position); out += "\n    scale: "; out += vector_text(e.scale);
        out += "\n    mass: "; out += number(e.mass); out += "\n    tags: [";
        for (std::size_t k = 0; k < e.tags.size(); ++k) { if (k) out += ", "; out += e.tags[k]; }
        out += "]\n";
    }
    return out;
}
static float to_float(std::string_view t) { float v = 0; std::from_chars(t.data(), t.data() + t.size(), v); return v; }
static vec3 to_vector(std::string_view t) {   // {x: 0.0, y: 1.5, z: -2.0}
    vec3 v; float* into[] = {&v.x, &v.y, &v.z};
    for (float* f : into) { t.remove_prefix(t.find(": ") + 2); *f = to_float(t.substr(0, t.find_first_of(",}"))); }
    return v;
}
static scene load(std::string_view text) {
    scene s;
    while (!text.empty()) {
        std::size_t end = text.find('\n'); std::string_view line = text.substr(0, end); text.remove_prefix(end + 1);
        std::size_t from = line.find_first_not_of(" -"); line.remove_prefix(from);
        std::size_t colon = line.find(':'); std::string_view key = line.substr(0, colon), value = line.substr(colon + 1);
        if (!value.empty()) value.remove_prefix(1);
        if (key == "title") { s.title = value.substr(1, value.size() - 2); continue; }
        if (key == "entities") continue;
        if (key == "name") s.entities.emplace_back();
        entity& e = s.entities.back();
        if (key == "name") e.name = value;
        else if (key == "id") std::from_chars(value.data(), value.data() + value.size(), e.id);
        else if (key == "visible") e.visible = value == "true";
        else if (key == "collider") { for (int k = 0; k < 3; ++k) if (value == shapes[k]) e.collider = k; }
        else if (key == "position") e.position = to_vector(value);
        else if (key == "scale") e.scale = to_vector(value);
        else if (key == "mass") e.mass = to_float(value);
        else if (key == "tags") {
            value = value.substr(1, value.size() - 2);
            while (!value.empty()) { std::size_t comma = value.find(", "); e.tags.emplace_back(value.substr(0, comma)); value.remove_prefix(comma == value.npos ? value.size() : comma + 2); }
        }
    }
    return s;
}
int main() {
    scene level = make(); uint64_t check = 0;
    for (int round = 0; round < 5; ++round) { std::string text = save(level); scene back = load(text); if (back.title != level.title) return 1; check += check_of(back); }
    std::printf("%llu\n", (unsigned long long)check);
}
