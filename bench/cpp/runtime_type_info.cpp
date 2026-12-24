// A table of fields (name, type, offset) written by hand, types found in an array.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <vector>
struct particle { float x = 0, y = 0, speed = 1; uint32_t colour = 0; float life = 1; };
enum class kind : uint64_t { f32, u32 };
struct field_info { std::string_view name; kind type; size_t offset; float min, max; };
struct type_info { std::string_view name; uint64_t id; std::vector<field_info> fields;
    const field_info* field(std::string_view n) const { for (const field_info& f : fields) if (f.name == n) return &f; return nullptr; } };
static const std::vector<type_info> types = {{"particle", 0x1234, {{"x", kind::f32, offsetof(particle, x), 0, 0}, {"y", kind::f32, offsetof(particle, y), 0, 0},
    {"speed", kind::f32, offsetof(particle, speed), 0, 10}, {"colour", kind::u32, offsetof(particle, colour), 0, 0}, {"life", kind::f32, offsetof(particle, life), 0, 0}}}};
static const type_info* find_type(uint64_t id) { for (const type_info& t : types) if (t.id == id) return &t; return nullptr; }
static void set(particle& p, const field_info& f, float v) { if (f.type == kind::f32) std::memcpy(reinterpret_cast<char*>(&p) + f.offset, &v, 4); }
int main() {
    const std::string_view names[5] = {"speed", "x", "life", "colour", "y"}; std::vector<particle> all(100000); float most = 0;
    for (uint32_t round = 0; round < 400; ++round) {
        for (size_t i = 0; i < all.size(); ++i) { const type_info* t = find_type(0x1234); size_t which = (i + round) % 5; if (auto* f = t->field(names[which])) set(all[i], *f, float(round + uint32_t(which))); }
        most += types[0].field("speed")->max;
    }
    double sum = 0; for (const particle& p : all) sum += double(p.x + p.y * 2.0f + p.speed + p.life) + double(p.colour);
    std::printf("%lld %lld\n", (long long)sum, (long long)most);
}
