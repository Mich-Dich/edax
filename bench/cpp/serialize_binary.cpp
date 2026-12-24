// By hand in the same format: an entry is the hash of its key, its length and its bytes, so a reader finds entries in
// any order and skips what it doesn't know. The hashes of the keys are computed at compile time.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
struct settings { uint32_t width = 1280, height = 720; bool vsync = true; float brightness = 1.0f; };
struct item { std::string name; uint32_t count = 0; float weight = 0; uint64_t owner = 0; };
struct game { settings window; float volume = 0.8f; std::string player; std::vector<item> items; };
constexpr uint64_t key(std::string_view t) { uint64_t h = 1469598103934665603ull; for (char c : t) h = (h ^ uint8_t(c)) * 1099511628211ull; return h; }
struct writer {
    std::vector<uint8_t> b;
    template <class T> void raw(const T& v) { auto at = b.size(); b.resize(at + sizeof v); std::memcpy(&b[at], &v, sizeof v); }
    template <class F> void record(uint32_t entries, F f) { raw(entries); f(); }
    template <class F> void entry(uint64_t k, F f) { raw(k); auto at = b.size(); raw(uint64_t{0}); f(); uint64_t n = b.size() - at - 8; std::memcpy(&b[at], &n, 8); }
    template <class T> void value(uint64_t k, const T& v) { entry(k, [&] { raw(v); }); }
    void value(uint64_t k, const std::string& v) { entry(k, [&] { raw(uint64_t(v.size())); b.insert(b.end(), v.begin(), v.end()); }); }
};
template <class T> static T get(const uint8_t*& p) { T v; std::memcpy(&v, p, sizeof v); p += sizeof v; return v; }
template <class F> static void read_record(const uint8_t*& p, F f) {
    for (uint32_t n = get<uint32_t>(p); n > 0; --n) { uint64_t k = get<uint64_t>(p), size = get<uint64_t>(p); const uint8_t* end = p + size; f(k, p); p = end; }
}
static std::string get_text(const uint8_t* p) { uint64_t n = get<uint64_t>(p); return std::string(reinterpret_cast<const char*>(p), n); }
static std::vector<uint8_t> save(const game& g) {
    writer w;
    w.record(3, [&] {
        w.entry(key("settings"), [&] { w.record(4, [&] { w.value(key("width"), g.window.width); w.value(key("height"), g.window.height); w.value(key("vsync"), g.window.vsync); w.value(key("brightness"), g.window.brightness); }); });
        w.value(key("volume"), g.volume);
        w.entry(key("world"), [&] { w.record(2, [&] {
            w.value(key("player"), g.player);
            w.entry(key("items"), [&] {
                w.raw(uint64_t(g.items.size()));
                for (auto& i : g.items) w.record(4, [&] { w.value(key("name"), i.name); w.value(key("count"), i.count); w.value(key("weight"), i.weight); w.value(key("owner"), i.owner); });
            });
        }); });
    });
    return std::move(w.b);
}
static game load(const std::vector<uint8_t>& bytes) {
    game g; const uint8_t* p = bytes.data();
    read_record(p, [&](uint64_t k, const uint8_t* v) {
        if (k == key("settings")) read_record(v, [&](uint64_t f, const uint8_t* q) {
            if (f == key("width")) g.window.width = get<uint32_t>(q); else if (f == key("height")) g.window.height = get<uint32_t>(q);
            else if (f == key("vsync")) g.window.vsync = get<bool>(q); else if (f == key("brightness")) g.window.brightness = get<float>(q); });
        else if (k == key("volume")) g.volume = get<float>(v);
        else if (k == key("world")) read_record(v, [&](uint64_t f, const uint8_t* q) {
            if (f == key("player")) g.player = get_text(q);
            else if (f == key("items")) for (uint64_t n = get<uint64_t>(q); n > 0; --n) {
                item i;
                read_record(q, [&](uint64_t e, const uint8_t* r) {
                    if (e == key("name")) i.name = get_text(r); else if (e == key("count")) i.count = get<uint32_t>(r);
                    else if (e == key("weight")) i.weight = get<float>(r); else if (e == key("owner")) i.owner = get<uint64_t>(r); });
                g.items.push_back(std::move(i));
            } });
    });
    return g;
}
int main() {
    game saved; saved.player = "someone"; saved.volume = 0.25f; saved.window.width = 1920;
    for (uint32_t i = 0; i < 100000; ++i) saved.items.push_back({"item " + std::to_string(i % 5000), i % 99, float(i % 64) * 0.25f, uint64_t(i) * 7});
    uint64_t check = 0;
    for (int round = 0; round < 5; ++round) {
        std::vector<uint8_t> bytes = save(saved); game back = load(bytes);
        if (back.player != saved.player) return 1;
        check += back.window.width + uint64_t(back.volume * 100.0f);
        for (auto& i : back.items) check += i.name.size() + i.count + uint64_t(i.weight * 4.0f) + i.owner;
    }
    std::printf("%llu\n", (unsigned long long)check);
}
