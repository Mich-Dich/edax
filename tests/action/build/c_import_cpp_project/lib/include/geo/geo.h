#ifndef GEO_H
#define GEO_H
#include <stddef.h>

/* C++ spelling: the tags are used as type names without `struct` or a typedef */
struct geo_vec2
{
    float x;
    float y;
};

enum geo_kind
{
    GEO_POINT = 1,
    GEO_SEGMENT = 2,
};

struct geo_shape
{
    geo_kind kind;
    geo_vec2 a;
    geo_vec2 b;
};

/* a callback that takes a struct by value: not translated, and neither is what uses it */
typedef int (*geo_visit)(void* context, geo_shape shape);

#ifdef __cplusplus
extern "C"
{
#endif

geo_vec2 geo_add(geo_vec2 a, geo_vec2 b);
float geo_length2(const geo_shape* shape);
int geo_standard(void);
size_t geo_visit_all(const geo_shape* shapes, size_t count, void* context, geo_visit visit);

#ifdef __cplusplus
}
#endif

#endif
