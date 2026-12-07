/* The package's C interface to Jolt Physics (build.ed: import_c_headers, module `jolt_c`, namespace `jc`).
   jolt_c.cpp implements it: everything Jolt needs C++ code for (allocator, factory, job system, temp allocator, layer
   interfaces, contact listener) lives there, driven by plain data from Edax. Jolt never calls into Edax: contacts are
   collected while a world steps and read afterwards.

   Conventions: positions and directions are in world space (Jolt in single precision), rotations unit quaternions
   (x, y, z, w). A body is its Jolt body id (`jc_no_body` for none). Shapes are reference counted: every function that
   returns a shape returns one reference, `jc_shape_release` gives it back. A function that fails returns NULL or 0 and
   leaves a message for `jc_last_error` (per thread). */
#ifndef JOLT_C_H
#define JOLT_C_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define JC_NO_BODY 0xffffffffu
#define JC_MAX_LAYERS 64
#define JC_MAX_BROADPHASE_LAYERS 16

typedef struct jc_vec3 {
    float x;
    float y;
    float z;
} jc_vec3;

/* World positions: f64 when Jolt is built with JPH_DOUBLE_PRECISION (build option jolt_double_precision), else f32.
   Directions, velocities, sizes and shapes' own spaces stay f32. */
#ifdef JPH_DOUBLE_PRECISION
typedef double jc_real;
#define JC_DOUBLE_PRECISION 1
#else
typedef float jc_real;
#define JC_DOUBLE_PRECISION 0
#endif

typedef struct jc_rvec3 {
    jc_real x;
    jc_real y;
    jc_real z;
} jc_rvec3;

typedef struct jc_quat {
    float x;
    float y;
    float z;
    float w;
} jc_quat;

typedef struct jc_world jc_world;
typedef struct jc_shape jc_shape;

/* The text of the last failure on this thread (length 0 when none), not NUL-terminated for Edax: `length` bytes.
   Valid until the next call that fails. */
const uint8_t* jc_last_error(size_t* length);

/* ---- shapes ---------------------------------------------------------------------------------------------------- */

jc_shape* jc_shape_sphere(float radius);

jc_shape* jc_shape_box(jc_vec3 half_extent, float convex_radius);

/* A capsule along y: a cylinder of `half_height` with half spheres of `radius` on both ends. */
jc_shape* jc_shape_capsule(float half_height, float radius);

/* A capsule along y whose top and bottom spheres differ. */
jc_shape* jc_shape_tapered_capsule(float half_height, float top_radius, float bottom_radius);

/* A cylinder along y. */
jc_shape* jc_shape_cylinder(float half_height, float radius, float convex_radius);

/* The convex hull of `count` points. */
jc_shape* jc_shape_convex_hull(const jc_vec3* points, size_t count, float convex_radius);

/* A triangle mesh: `index_count` / 3 triangles of indices into `vertices`. Only for static and kinematic bodies. */
jc_shape* jc_shape_mesh(const jc_vec3* vertices, size_t vertex_count, const uint32_t* indices, size_t index_count);

/* A height field of `side` x `side` samples (row by row, x fastest); a sample's position is
   offset + scale * (x, sample, z). `side` is even and at least 4. */
jc_shape* jc_shape_height_field(const float* samples, uint32_t side, jc_vec3 offset, jc_vec3 scale);

/* An infinite-looking plane: the points p with dot(normal, p) + distance = 0, solid below; `half_extent` bounds it. */
jc_shape* jc_shape_plane(jc_vec3 normal, float distance, float half_extent);

/* A static compound: `count` shapes, each moved by its position and rotation. The children keep their references. */
jc_shape* jc_shape_compound(const jc_shape* const* shapes, const jc_vec3* positions, const jc_quat* rotations,
    size_t count);

/* `shape` scaled (per axis; spheres and capsules only uniformly). */
jc_shape* jc_shape_scaled(const jc_shape* shape, jc_vec3 scale);

/* `shape` rotated, then moved. */
jc_shape* jc_shape_moved(const jc_shape* shape, jc_vec3 position, jc_quat rotation);

/* `shape` with its center of mass moved by `offset` (a car's lower center). */
jc_shape* jc_shape_offset_center_of_mass(const jc_shape* shape, jc_vec3 offset);

void jc_shape_add_ref(const jc_shape* shape);

void jc_shape_release(const jc_shape* shape);

/* Its bounds in its own space. */
void jc_shape_bounds(const jc_shape* shape, jc_vec3* min, jc_vec3* max);

jc_vec3 jc_shape_center_of_mass(const jc_shape* shape);

float jc_shape_volume(const jc_shape* shape);

/* ---- worlds ----------------------------------------------------------------------------------------------------- */

/* How the friction or restitution of two touching bodies combine */
#define JC_COMBINE_GEOMETRIC ((uint8_t)0)
#define JC_COMBINE_AVERAGE ((uint8_t)1)
#define JC_COMBINE_MIN ((uint8_t)2)
#define JC_COMBINE_MAX ((uint8_t)3)
#define JC_COMBINE_MULTIPLY ((uint8_t)4)

/* A job of a world's step, for a job system of the game (jc_world_settings.queue_job) */
typedef struct jc_job jc_job;

/* Called (on any thread) for each job that is ready: the game runs `jc_job_run(job)` once, on any thread, soon. */
typedef void (*jc_job_queue)(void* context, jc_job* job);

typedef struct jc_world_settings {
    uint32_t max_bodies;
    uint32_t max_body_pairs;
    uint32_t max_contact_constraints;
    /* 0: Jolt's default */
    uint32_t body_mutexes;
    /* bytes of the temporary allocator a step uses */
    uint32_t temp_bytes;
    /* worker threads besides the stepping thread; 0: none (single threaded) */
    uint32_t threads;
    jc_vec3 gravity;
    /* object layers: `layer_count` <= JC_MAX_LAYERS; bit b of collides[a] is set when layer a collides with b */
    uint32_t layer_count;
    const uint64_t* collides;
    /* the broadphase layer of each object layer (< broadphase_count <= JC_MAX_BROADPHASE_LAYERS) */
    const uint8_t* broadphase_of;
    uint32_t broadphase_count;
    /* contacts that stay from one step to the next are reported too (many) */
    uint8_t report_persisted;
    /* JC_COMBINE_*: Jolt's defaults are geometric for friction and max for restitution */
    uint8_t friction_combine;
    uint8_t restitution_combine;
    /* non-NULL: the step's jobs go to the game's job system instead of own threads (`threads` is unused):
       `queue_job(job_context, job)` for each job that is ready. The stepping thread runs jobs too while it waits.
       `job_concurrency`: how many threads may run jobs at once. Destroying the world waits for the jobs the game
       holds. */
    jc_job_queue queue_job;
    void* job_context;
    uint32_t job_concurrency;
} jc_world_settings;

/* NULL when the settings are wrong (jc_last_error says why). */
jc_world* jc_world_create(const jc_world_settings* settings);

/* Destroys its bodies, constraints and characters too. */
void jc_world_destroy(jc_world* world);

/* Steps the world by `seconds` in `collision_steps` steps. Returns Jolt's EPhysicsUpdateError bits (0: fine). */
uint32_t jc_world_step(jc_world* world, float seconds, uint32_t collision_steps);

/* Rebuilds the broadphase tree after many bodies were added at once (before the first step, after loading). */
void jc_world_optimize(jc_world* world);

void jc_world_set_gravity(jc_world* world, jc_vec3 gravity);

jc_vec3 jc_world_gravity(const jc_world* world);

uint32_t jc_world_body_count(const jc_world* world);

uint32_t jc_world_active_body_count(const jc_world* world);

/* Runs a job handed to jc_world_settings.queue_job (once; it may already have run, then it does nothing). */
void jc_job_run(jc_job* job);

/* ---- collision groups ------------------------------------------------------------------------------------------- */

/* A table of `sub_groups` sub groups that all collide; bodies of the same group (jc_body_settings.group) collide when
   the table lets their sub groups collide, bodies of different groups always. Returns its id (from 1). */
uint32_t jc_group_filter_create(jc_world* world, uint32_t sub_groups);

/* Whether sub groups a and b of a table collide. */
uint8_t jc_group_filter_set(jc_world* world, uint32_t filter, uint32_t a, uint32_t b, uint8_t collide);

/* ---- state ------------------------------------------------------------------------------------------------------ */

/* The state of every body, constraint and character (for rollback, replays or a save), `size` bytes valid until the
   next save. It restores only into a world with the same bodies, joints and characters made in the same order. */
const uint8_t* jc_world_save_state(jc_world* world, size_t* size);

uint8_t jc_world_restore_state(jc_world* world, const uint8_t* data, size_t size);

/* ---- debug drawing ---------------------------------------------------------------------------------------------- */

#define JC_DRAW_SHAPES 0x1u
#define JC_DRAW_WIREFRAME 0x2u
#define JC_DRAW_BOUNDS 0x4u
#define JC_DRAW_CENTER_OF_MASS 0x8u
#define JC_DRAW_VELOCITY 0x10u
#define JC_DRAW_CONSTRAINTS 0x20u
#define JC_DRAW_CONSTRAINT_LIMITS 0x40u
#define JC_DRAW_SOFT_BODIES 0x80u

/* colors are 0xAABBGGRR (red in the low byte) */
typedef struct jc_debug_line {
    jc_rvec3 from;
    jc_rvec3 to;
    uint32_t color;
} jc_debug_line;

typedef struct jc_debug_triangle {
    jc_rvec3 a;
    jc_rvec3 b;
    jc_rvec3 c;
    uint32_t color;
} jc_debug_triangle;

/* Draws the world (JC_DRAW_* `flags`) into its line and triangle lists; `camera` picks the level of detail. */
void jc_world_debug_draw(jc_world* world, uint32_t flags, jc_rvec3 camera);

const jc_debug_line* jc_world_debug_lines(const jc_world* world, size_t* count);

const jc_debug_triangle* jc_world_debug_triangles(const jc_world* world, size_t* count);

/* ---- bodies ----------------------------------------------------------------------------------------------------- */

#define JC_MOTION_STATIC ((uint8_t)0)
#define JC_MOTION_KINEMATIC ((uint8_t)1)
#define JC_MOTION_DYNAMIC ((uint8_t)2)

#define JC_QUALITY_DISCRETE ((uint8_t)0)
/* continuous collision detection: fast objects don't pass through thin walls */
#define JC_QUALITY_LINEAR_CAST ((uint8_t)1)

typedef struct jc_body_settings {
    const jc_shape* shape;
    jc_rvec3 position;
    jc_quat rotation;
    jc_vec3 linear_velocity;
    jc_vec3 angular_velocity;
    uint64_t user_data;
    float friction;
    float restitution;
    float linear_damping;
    float angular_damping;
    float gravity_factor;
    /* kg; 0: from the shape's volume and a density of 1000 */
    float mass;
    /* multiplies the inertia around the body's own x, y and z (a component of 0 counts as 1) */
    jc_vec3 inertia_scale;
    /* a collision group: a table of jc_group_filter_create (0: none), the group and the sub group in it */
    uint32_t group_filter;
    uint32_t group;
    uint32_t sub_group;
    uint16_t layer;
    uint8_t motion;
    uint8_t quality;
    uint8_t sensor;
    uint8_t allow_sleeping;
    /* added awake (dynamic and kinematic bodies) */
    uint8_t activate;
} jc_body_settings;

/* The new body, added to the world; JC_NO_BODY when the world is full or the settings are wrong. */
uint32_t jc_body_create(jc_world* world, const jc_body_settings* settings);

/* Removes and destroys a body (and the constraints on it). Returns 0 when it isn't in the world. */
uint8_t jc_body_destroy(jc_world* world, uint32_t body);

/* Whether `body` is a body of the world. */
uint8_t jc_body_exists(jc_world* world, uint32_t body);

/* The getters return 0 when the body isn't in the world. */
uint8_t jc_body_transform(jc_world* world, uint32_t body, jc_rvec3* position, jc_quat* rotation);

uint8_t jc_body_velocity(jc_world* world, uint32_t body, jc_vec3* linear, jc_vec3* angular);

uint8_t jc_body_center_of_mass(jc_world* world, uint32_t body, jc_rvec3* position);

/* kg; 0 for static and kinematic bodies */
uint8_t jc_body_mass(jc_world* world, uint32_t body, float* mass);

/* How fast the body's point at `at` (world space) moves */
uint8_t jc_body_point_velocity(jc_world* world, uint32_t body, jc_rvec3 at, jc_vec3* velocity);

uint8_t jc_body_user_data(jc_world* world, uint32_t body, uint64_t* user_data);

uint8_t jc_body_motion(jc_world* world, uint32_t body, uint8_t* motion);

uint8_t jc_body_layer(jc_world* world, uint32_t body, uint16_t* layer);

uint8_t jc_body_is_active(jc_world* world, uint32_t body, uint8_t* active);

/* The setters return 0 when the body isn't in the world. `activate` wakes it up. */
uint8_t jc_body_set_transform(jc_world* world, uint32_t body, jc_rvec3 position, jc_quat rotation, uint8_t activate);

uint8_t jc_body_set_velocity(jc_world* world, uint32_t body, jc_vec3 linear, jc_vec3 angular);

/* A kinematic body moves to the target in `seconds` (its velocities are set so it gets there). */
uint8_t jc_body_move_kinematic(jc_world* world, uint32_t body, jc_rvec3 position, jc_quat rotation, float seconds);

/* Forces and torques act during the next step; impulses change the velocity at once. */
uint8_t jc_body_add_force(jc_world* world, uint32_t body, jc_vec3 force);

uint8_t jc_body_add_force_at(jc_world* world, uint32_t body, jc_vec3 force, jc_rvec3 point);

uint8_t jc_body_add_torque(jc_world* world, uint32_t body, jc_vec3 torque);

uint8_t jc_body_add_impulse(jc_world* world, uint32_t body, jc_vec3 impulse);

uint8_t jc_body_add_impulse_at(jc_world* world, uint32_t body, jc_vec3 impulse, jc_rvec3 point);

uint8_t jc_body_add_angular_impulse(jc_world* world, uint32_t body, jc_vec3 impulse);

uint8_t jc_body_activate(jc_world* world, uint32_t body);

uint8_t jc_body_deactivate(jc_world* world, uint32_t body);

uint8_t jc_body_set_motion(jc_world* world, uint32_t body, uint8_t motion, uint8_t activate);

uint8_t jc_body_set_shape(jc_world* world, uint32_t body, const jc_shape* shape, uint8_t update_mass, uint8_t activate);

uint8_t jc_body_set_layer(jc_world* world, uint32_t body, uint16_t layer);

uint8_t jc_body_set_friction(jc_world* world, uint32_t body, float friction);

uint8_t jc_body_set_restitution(jc_world* world, uint32_t body, float restitution);

uint8_t jc_body_set_gravity_factor(jc_world* world, uint32_t body, float factor);

uint8_t jc_body_set_user_data(jc_world* world, uint32_t body, uint64_t user_data);

uint8_t jc_body_set_group(jc_world* world, uint32_t body, uint32_t group_filter, uint32_t group, uint32_t sub_group);

/* The transforms of `count` bodies at once (for copying them to the renderer); a body that isn't in the world gets
   the origin and no rotation. Returns how many were in the world. */
size_t jc_bodies_transforms(jc_world* world, const uint32_t* bodies, size_t count, jc_rvec3* positions,
    jc_quat* rotations);

/* ---- contacts --------------------------------------------------------------------------------------------------- */

#define JC_CONTACT_ADDED ((uint8_t)0)
#define JC_CONTACT_PERSISTED ((uint8_t)1)
#define JC_CONTACT_REMOVED ((uint8_t)2)

typedef struct jc_contact {
    uint32_t body_a;
    uint32_t body_b;
    /* on the surface of a (0 for removed contacts) */
    jc_rvec3 point;
    /* from a towards b (0 for removed contacts) */
    jc_vec3 normal;
    float depth;
    uint8_t kind;
    /* one of the two is a sensor: nothing is resolved */
    uint8_t sensor;
} jc_contact;

/* The contacts of the last step (sorted by kind, then bodies), valid until the next step or until the world is
   destroyed. */
const jc_contact* jc_world_contacts(const jc_world* world, size_t* count);

/* ---- queries ---------------------------------------------------------------------------------------------------- */

typedef struct jc_ray_hit {
    uint32_t body;
    /* of the ray's direction (0 = origin, 1 = origin + direction) */
    float fraction;
    jc_rvec3 point;
    jc_vec3 normal;
} jc_ray_hit;

/* The closest body hit by the ray from `origin` along `direction` (its length is the distance) on the layers of
   `layers` (bit per object layer), `ignore` excepted. Returns 0 when it hits none. */
uint8_t jc_world_cast_ray(jc_world* world, jc_rvec3 origin, jc_vec3 direction, uint64_t layers, uint32_t ignore,
    jc_ray_hit* hit);

/* Every body the ray hits (the closest hit on each), nearest first; at most `max` of them. Returns how many. */
size_t jc_world_cast_ray_all(jc_world* world, jc_rvec3 origin, jc_vec3 direction, uint64_t layers, uint32_t ignore,
    jc_ray_hit* hits, size_t max);

/* The bodies that `shape` at `position` / `rotation` overlaps, at most `max` (each once). Returns how many. */
size_t jc_world_overlap(jc_world* world, const jc_shape* shape, jc_rvec3 position, jc_quat rotation, uint64_t layers,
    uint32_t ignore, uint32_t* bodies, size_t max);

/* The bodies whose bounds overlap the box from `min` to `max` (broadphase only, fast). */
size_t jc_world_overlap_bounds(jc_world* world, jc_vec3 min, jc_vec3 max, uint64_t layers, uint32_t* bodies,
    size_t max_bodies);

/* `shape` swept from `position` / `rotation` along `direction`: the first body it touches. */
uint8_t jc_world_cast_shape(jc_world* world, const jc_shape* shape, jc_rvec3 position, jc_quat rotation,
    jc_vec3 direction, uint64_t layers, uint32_t ignore, jc_ray_hit* hit);

/* ---- constraints ------------------------------------------------------------------------------------------------ */

/* a and b keep their relative transform */
#define JC_JOINT_FIXED ((uint8_t)0)
/* a and b share a point and turn freely around it */
#define JC_JOINT_POINT ((uint8_t)1)
/* they share a point and turn around `axis` (limits: angles in radians) */
#define JC_JOINT_HINGE ((uint8_t)2)
/* they slide along `axis` (limits: distances) */
#define JC_JOINT_SLIDER ((uint8_t)3)
/* `point` on a and `point_b` on b stay between the limits apart (a rope with min 0) */
#define JC_JOINT_DISTANCE ((uint8_t)4)

typedef struct jc_joint_settings {
    uint32_t body_a;
    /* JC_NO_BODY: a is attached to the world */
    uint32_t body_b;
    jc_rvec3 point;
    jc_rvec3 point_b;
    jc_vec3 axis;
    float min;
    float max;
    /* distance: a soft limit, a spring of this frequency (Hz; 0: rigid) and damping (0 to 1) */
    float spring_frequency;
    float spring_damping;
    uint8_t kind;
    /* min and max are used (hinge, slider) */
    uint8_t limited;
} jc_joint_settings;

/* A constraint between two bodies (world space points and axes); 0 when a body isn't in the world. */
uint32_t jc_joint_create(jc_world* world, const jc_joint_settings* settings);

uint8_t jc_joint_destroy(jc_world* world, uint32_t joint);

uint8_t jc_joint_set_enabled(jc_world* world, uint32_t joint, uint8_t enabled);

/* ---- characters ------------------------------------------------------------------------------------------------- */

#define JC_GROUND_ON_GROUND ((uint8_t)0)
#define JC_GROUND_ON_STEEP_GROUND ((uint8_t)1)
#define JC_GROUND_NOT_SUPPORTED ((uint8_t)2)
#define JC_GROUND_IN_AIR ((uint8_t)3)

typedef struct jc_character_settings {
    const jc_shape* shape;
    jc_rvec3 position;
    jc_quat rotation;
    jc_vec3 up;
    /* radians */
    float max_slope;
    float mass;
    float max_strength;
    float padding;
    /* stairs up to this high are walked up (0: off) */
    float step_up;
    /* the character sticks to the floor this far down when walking down slopes and stairs (0: off) */
    float stick_down;
    uint16_t layer;
} jc_character_settings;

/* A character moved by its own collision code (Jolt's CharacterVirtual); 0 when the settings are wrong. */
uint32_t jc_character_create(jc_world* world, const jc_character_settings* settings);

uint8_t jc_character_destroy(jc_world* world, uint32_t character);

uint8_t jc_character_exists(jc_world* world, uint32_t character);

/* Moves the character by its velocity for `seconds`, sliding along what it hits, walking stairs and sticking to the
   floor. Gravity isn't added to the velocity: the game does that (only when not on the ground, typically). */
uint8_t jc_character_update(jc_world* world, uint32_t character, float seconds);

uint8_t jc_character_set_velocity(jc_world* world, uint32_t character, jc_vec3 velocity);

uint8_t jc_character_velocity(jc_world* world, uint32_t character, jc_vec3* velocity);

uint8_t jc_character_set_transform(jc_world* world, uint32_t character, jc_rvec3 position, jc_quat rotation);

uint8_t jc_character_transform(jc_world* world, uint32_t character, jc_rvec3* position, jc_quat* rotation);

/* Its ground: the state, the ground's normal, its velocity (a moving platform) and body (JC_NO_BODY when none). */
uint8_t jc_character_ground(jc_world* world, uint32_t character, uint8_t* state, jc_vec3* normal, jc_vec3* velocity,
    uint32_t* body);

/* Replaces its shape when nothing blocks it (crouching); returns 0 when it would overlap something. */
uint8_t jc_character_set_shape(jc_world* world, uint32_t character, const jc_shape* shape);

/* ---- soft bodies ------------------------------------------------------------------------------------------------ */

typedef struct jc_soft_body_settings {
    /* the cloth or balloon in its own space: vertices and three indices per triangle */
    const jc_vec3* vertices;
    size_t vertex_count;
    const uint32_t* indices;
    size_t index_count;
    /* vertices that don't move (a flag's edge) */
    const uint32_t* pinned;
    size_t pinned_count;
    jc_rvec3 position;
    jc_quat rotation;
    uint64_t user_data;
    /* kg per vertex */
    float vertex_mass;
    /* how much the edges stretch (0: not at all) */
    float compliance;
    /* how easily it bends (< 0: no bend constraints) */
    float bend_compliance;
    /* inside pressure of a closed mesh (a balloon) */
    float pressure;
    float friction;
    float restitution;
    float linear_damping;
    float gravity_factor;
    uint32_t iterations;
    uint16_t layer;
} jc_soft_body_settings;

/* A soft body, added to the world (a body: the body functions work on it); JC_NO_BODY when the settings are wrong. */
uint32_t jc_soft_body_create(jc_world* world, const jc_soft_body_settings* settings);

/* Its vertices in world space, at most `max`; returns how many it has (0 when it isn't a soft body of the world). */
size_t jc_soft_body_vertices(jc_world* world, uint32_t body, jc_rvec3* vertices, size_t max);

/* ---- vehicles --------------------------------------------------------------------------------------------------- */

typedef struct jc_wheel_settings {
    /* where the suspension is attached, in the body's space */
    jc_vec3 position;
    float radius;
    float width;
    /* how long the suspension is, raised and dropped (m) */
    float suspension_min;
    float suspension_max;
    /* its spring: frequency (Hz) and damping ratio */
    float suspension_frequency;
    float suspension_damping;
    /* radians (0: doesn't steer) */
    float max_steer;
    /* Nm */
    float max_brake_torque;
    float max_hand_brake_torque;
    /* the engine drives it */
    uint8_t driven;
} jc_wheel_settings;

typedef struct jc_vehicle_settings {
    /* a dynamic body: the chassis */
    uint32_t body;
    const jc_wheel_settings* wheels;
    size_t wheel_count;
    /* in the body's space */
    jc_vec3 up;
    jc_vec3 forward;
    /* Nm, and the rpm range */
    float engine_torque;
    float min_rpm;
    float max_rpm;
    /* radians: it doesn't tilt further (pi: no limit) */
    float max_pitch_roll;
    /* the wheels' collision layer */
    uint16_t layer;
} jc_vehicle_settings;

/* A wheeled vehicle with an automatic gearbox on the body; 0 when the settings are wrong. Driven wheels are paired
   into differentials in order (0 with 1, 2 with 3, ...). */
uint32_t jc_vehicle_create(jc_world* world, const jc_vehicle_settings* settings);

uint8_t jc_vehicle_destroy(jc_world* world, uint32_t vehicle);

/* forward -1..1 (negative: reverse), right -1..1, brake and hand_brake 0..1. */
uint8_t jc_vehicle_set_input(jc_world* world, uint32_t vehicle, float forward, float right, float brake,
    float hand_brake);

/* The wheels' transforms in world space (a wheel model with its axle along x), at most `max`; returns how many it
   has (0 when the vehicle isn't in the world). */
size_t jc_vehicle_wheels(jc_world* world, uint32_t vehicle, jc_rvec3* positions, jc_quat* rotations, size_t max);

uint8_t jc_vehicle_engine(jc_world* world, uint32_t vehicle, float* rpm, int32_t* gear);

/* ---- ragdolls --------------------------------------------------------------------------------------------------- */

typedef struct jc_ragdoll_part {
    const jc_shape* shape;
    jc_rvec3 position;
    jc_quat rotation;
    /* the index of its parent part (< its own index), -1 for the root */
    int32_t parent;
    /* where it joins its parent (world space) and the axis it twists around (from the parent towards it) */
    jc_rvec3 joint;
    jc_vec3 twist_axis;
    /* radians: how far it swings away from the twist axis, and twists around it */
    float swing;
    float twist_min;
    float twist_max;
    /* kg; 0: from the shape */
    float mass;
} jc_ragdoll_part;

typedef struct jc_ragdoll_settings {
    const jc_ragdoll_part* parts;
    size_t part_count;
    uint64_t user_data;
    uint16_t layer;
} jc_ragdoll_settings;

/* A ragdoll: one dynamic body per part, swing-twist joints between them, parents and children not colliding.
   Returns its id (0 when the settings are wrong). Its bodies are removed with it, not one by one. */
uint32_t jc_ragdoll_create(jc_world* world, const jc_ragdoll_settings* settings);

uint8_t jc_ragdoll_destroy(jc_world* world, uint32_t ragdoll);

/* Its bodies in part order, at most `max`; returns how many it has (0 when it isn't in the world). */
size_t jc_ragdoll_bodies(jc_world* world, uint32_t ragdoll, uint32_t* bodies, size_t max);

#ifdef __cplusplus
}
#endif

#endif
