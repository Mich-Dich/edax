// libyaml: a tree of nodes made and emitted, the text parsed into a tree and read into the structs.
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include <yaml.h>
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
static int text_node(yaml_document_t& d, std::string_view t, bool quoted = false) {
    return yaml_document_add_scalar(&d, nullptr, (const yaml_char_t*)t.data(), int(t.size()), quoted ? YAML_DOUBLE_QUOTED_SCALAR_STYLE : YAML_ANY_SCALAR_STYLE);
}
static int vector_node(yaml_document_t& d, const vec3& v) {
    int m = yaml_document_add_mapping(&d, nullptr, YAML_FLOW_MAPPING_STYLE);
    yaml_document_append_mapping_pair(&d, m, text_node(d, "x"), text_node(d, number(v.x)));
    yaml_document_append_mapping_pair(&d, m, text_node(d, "y"), text_node(d, number(v.y)));
    yaml_document_append_mapping_pair(&d, m, text_node(d, "z"), text_node(d, number(v.z)));
    return m;
}
static std::string save(const scene& s) {
    yaml_document_t d; yaml_document_initialize(&d, nullptr, nullptr, nullptr, 1, 1);
    int root = yaml_document_add_mapping(&d, nullptr, YAML_BLOCK_MAPPING_STYLE);
    yaml_document_append_mapping_pair(&d, root, text_node(d, "title"), text_node(d, s.title, true));
    int key = text_node(d, "entities"), list = yaml_document_add_sequence(&d, nullptr, YAML_BLOCK_SEQUENCE_STYLE);
    for (auto& e : s.entities) {
        int m = yaml_document_add_mapping(&d, nullptr, YAML_BLOCK_MAPPING_STYLE);
        auto put = [&](const char* name, int value) { yaml_document_append_mapping_pair(&d, m, text_node(d, name), value); };
        put("name", text_node(d, e.name)); put("id", text_node(d, std::to_string(e.id))); put("visible", text_node(d, e.visible ? "true" : "false"));
        put("collider", text_node(d, shapes[e.collider])); put("position", vector_node(d, e.position)); put("scale", vector_node(d, e.scale));
        put("mass", text_node(d, number(e.mass)));
        int tags = yaml_document_add_sequence(&d, nullptr, YAML_FLOW_SEQUENCE_STYLE);
        for (auto& t : e.tags) yaml_document_append_sequence_item(&d, tags, text_node(d, t));
        put("tags", tags); yaml_document_append_sequence_item(&d, list, m);
    }
    yaml_document_append_mapping_pair(&d, root, key, list);
    std::string out; yaml_emitter_t em; yaml_emitter_initialize(&em); yaml_emitter_set_unicode(&em, 1); yaml_emitter_set_width(&em, -1);
    yaml_emitter_set_output(&em, [](void* into, unsigned char* b, size_t n) { static_cast<std::string*>(into)->append((const char*)b, n); return 1; }, &out);
    yaml_emitter_open(&em); yaml_emitter_dump(&em, &d); yaml_emitter_close(&em); yaml_emitter_delete(&em);
    return out;
}
static scene load(const std::string& text) {
    scene s; yaml_parser_t p; yaml_document_t d; yaml_parser_initialize(&p); yaml_parser_set_input_string(&p, (const unsigned char*)text.data(), text.size());
    if (!yaml_parser_load(&p, &d)) return s;
    auto node = [&](int i) { return yaml_document_get_node(&d, i); };
    auto said = [](yaml_node_t* n) { return std::string_view((const char*)n->data.scalar.value, n->data.scalar.length); };
    auto to_float = [&](yaml_node_t* n) { auto t = said(n); float v = 0; std::from_chars(t.data(), t.data() + t.size(), v); return v; };
    auto each = [&](yaml_node_t* m, auto f) { for (auto* q = m->data.mapping.pairs.start; q < m->data.mapping.pairs.top; ++q) f(said(node(q->key)), node(q->value)); };
    auto to_vector = [&](yaml_node_t* m) { vec3 v; each(m, [&](std::string_view k, yaml_node_t* n) { (k == "x" ? v.x : k == "y" ? v.y : v.z) = to_float(n); }); return v; };
    each(yaml_document_get_root_node(&d), [&](std::string_view k, yaml_node_t* n) {
        if (k == "title") { s.title = said(n); return; }
        for (auto* q = n->data.sequence.items.start; q < n->data.sequence.items.top; ++q) {
            entity e;
            each(node(*q), [&](std::string_view key, yaml_node_t* v) {
                if (key == "name") e.name = said(v);
                else if (key == "id") { auto t = said(v); std::from_chars(t.data(), t.data() + t.size(), e.id); }
                else if (key == "visible") e.visible = said(v) == "true";
                else if (key == "collider") { for (int i = 0; i < 3; ++i) if (said(v) == shapes[i]) e.collider = i; }
                else if (key == "position") e.position = to_vector(v);
                else if (key == "scale") e.scale = to_vector(v);
                else if (key == "mass") e.mass = to_float(v);
                else if (key == "tags") for (auto* t = v->data.sequence.items.start; t < v->data.sequence.items.top; ++t) e.tags.emplace_back(said(node(*t)));
            });
            s.entities.push_back(std::move(e));
        }
    });
    yaml_document_delete(&d); yaml_parser_delete(&p);
    return s;
}
int main() {
    scene level = make(); uint64_t check = 0;
    for (int round = 0; round < 5; ++round) { std::string text = save(level); scene back = load(text); if (back.title != level.title) return 1; check += check_of(back); }
    std::printf("%llu\n", (unsigned long long)check);
}
