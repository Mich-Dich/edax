/* Callbacks that take and return structs by value, in registers and in memory. */
#include <stddef.h>

typedef struct pair { int a; int b; } pair;
typedef struct point { float x; float y; float z; int tag; } point;
typedef struct group { int depth; double error; float center[3]; float radius; } group;

typedef int (*pair_cb)(void* context, pair p);
typedef double (*point_cb)(void* context, point p);
typedef int (*group_cb)(void* context, group g, const int* extra, size_t count);
typedef group (*make_group)(int seed);
typedef point (*make_point)(float x);

int call_pair(pair_cb f, void* context);
double call_point(point_cb f, void* context);
int call_group(group_cb f, void* context);
double call_make_group(make_group f);
double call_make_point(make_point f);

/* A C function handed to Edax as a pointer, called there with a struct by value. */
group_cb c_group_cb(void);
