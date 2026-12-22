// The same command buffer as a std::vector of std::variant, replayed with a switch over index().
#include <cstdint>
#include <cstdio>
#include <variant>
#include <vector>
struct set_pipeline { uint32_t v; }; struct bind_material { uint32_t v; }; struct set_scissor { uint64_t v; };
struct push_constant { uint32_t v; }; struct draw { uint64_t v; }; struct clear_depth {};
using command = std::variant<set_pipeline, bind_material, set_scissor, push_constant, draw, clear_depth>;
int main() {
    std::vector<command> buffer; uint32_t seed = 3141;
    uint64_t triangles = 0, binds = 0, skipped = 0, check = 0;
    for (uint32_t frame = 0; frame < 20; ++frame) {
        buffer.clear();
        for (uint32_t i = 0; i < 1000000; ++i) {
            seed = seed * 1664525u + 1013904223u; uint32_t r = seed >> 8, pick = r % 16;
            if (pick < 2) buffer.push_back(set_pipeline{(r >> 4) % 12});
            else if (pick < 6) buffer.push_back(bind_material{(r >> 4) % 40});
            else if (pick < 7) buffer.push_back(set_scissor{(uint64_t(r) << 20) | uint64_t(i)});
            else if (pick < 9) buffer.push_back(push_constant{r >> 5});
            else if (pick < 15) buffer.push_back(draw{(uint64_t(r >> 4) << 32) | uint64_t(r % 3000 + 3)});
            else buffer.push_back(clear_depth{});
        }
        uint32_t pipeline = 0xffffffffu, material = 0xffffffffu, constant = 0; uint64_t scissor = 0;
        for (const command& c : buffer) {
            switch (c.index()) {
                case 0: { uint32_t p = std::get_if<set_pipeline>(&c)->v; if (p == pipeline) ++skipped; else { pipeline = p; material = 0xffffffffu; ++binds; } break; }
                case 1: { uint32_t m = std::get_if<bind_material>(&c)->v; if (m == material) ++skipped; else { material = m; ++binds; } break; }
                case 2: scissor = std::get_if<set_scissor>(&c)->v; break;
                case 3: constant = std::get_if<push_constant>(&c)->v; break;
                case 4: { uint64_t d = std::get_if<draw>(&c)->v; triangles += (d & 0xffffffffu) / 3; check = (check ^ (d >> 32) ^ scissor) * 31 + uint64_t(pipeline ^ material ^ constant); break; }
                default: check = check * 3 + 1; break;
            }
        }
    }
    std::printf("%llu %llu %llu %llu\n", (unsigned long long)triangles, (unsigned long long)binds, (unsigned long long)skipped, (unsigned long long)check);
}
