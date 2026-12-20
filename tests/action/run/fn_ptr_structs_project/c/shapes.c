#include "shapes.h"

int call_pair(pair_cb f, void* context) { pair p = {3, 4}; return f(context, p); }
double call_point(point_cb f, void* context) { point p = {1.5f, 2.5f, 3.0f, 7}; return f(context, p); }
int call_group(group_cb f, void* context) {
    group g = {5, 0.25, {1, 2, 3}, 9.5f};
    int extra[2] = {10, 20};
    return f(context, g, extra, 2);
}
double call_make_group(make_group f) { group g = f(4); return g.error + g.radius + g.depth + g.center[1]; }
double call_make_point(make_point f) { point p = f(2.0f); return p.x + p.y + p.z + p.tag; }

static int c_side(void* context, group g, const int* extra, size_t count) {
    (void)context;
    return g.depth * 100 + (int)g.radius + extra[0] + (int)count;
}
group_cb c_group_cb(void) { return c_side; }
