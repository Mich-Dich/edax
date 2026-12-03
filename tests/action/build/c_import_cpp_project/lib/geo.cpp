#include <geo/geo.h>

// C++20 only: compiled with the target's C++ standard
consteval int standard_year() { return 2020; }

geo_vec2 geo_add(geo_vec2 a, geo_vec2 b) { return geo_vec2{ a.x + b.x, a.y + b.y }; }

float geo_length2(const geo_shape* shape) {
    float dx = shape->b.x - shape->a.x, dy = shape->b.y - shape->a.y;
    return shape->kind == GEO_SEGMENT ? dx * dx + dy * dy : 0.0f;
}

int geo_standard(void) { return standard_year(); }

size_t geo_visit_all(const geo_shape* shapes, size_t count, void* context, geo_visit visit) {
    size_t n = 0;
    for (size_t i = 0; i < count; ++i) n += visit(context, shapes[i]) ? 1 : 0;
    return n;
}
