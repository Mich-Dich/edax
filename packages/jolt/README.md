# jolt: Jolt Physics for Edax

Rigid body physics for any Edax project, built on [Jolt Physics](https://github.com/jrouwe/JoltPhysics) (used by
Horizon Forbidden West and Death Stranding 2). The package fetches Jolt, builds it with the project, and gives it an
Edax API: shapes as plain structs, a world that owns its bodies, joints, characters, soft bodies, vehicles and
ragdolls, and contacts that are read after a step instead of callbacks on Jolt's threads.

It doesn't depend on any engine: a game, a tool or a test can use it. Jolt and this package are MIT licensed.

```edax
import std;
import jolt::shape;
import jolt::world;

i32 main() {

    jolt::layers layers = jolt::layers::all(1);                   // one layer that collides with itself
    mut jolt::world w = jolt::world::make(jolt::world_settings{ .layers = layers }).expect("a world");

    jolt::shape floor = jolt::shape::make(jolt::plane{}).expect("a plane");
    _ = w.add(jolt::body_desc{ .shape = floor, .motion = jolt::motion::still }).expect("the floor");
    jolt::shape ball = jolt::shape::make(jolt::sphere{ .radius = 0.5 }).expect("a ball");
    jolt::body_id b = w.add(jolt::body_desc{ .shape = ball, .position = std::math::vec3::make(0.0, 10.0, 0.0) })
        .expect("the ball");

    for (u32 i : 0..120) { w.step(1.0 / 60.0); }
    std::println(f"{b} is at {w.position(b)}");                     // body 1:1 is at (0.0, 0.5, 0.0)
    return 0;
}
```

## Using it in a project

The package is a project of its own (`build.ed`). Another project names it as a dependency, imports its modules as
`jolt::...` and links its library:

```edax
// build.ed of the game
std::build::project jolt = graph.dependency(std::build::local{ .path = "../edax/packages/jolt" });
std::build::target game = graph.add_executable(std::build::edax_target{ .name = "game", .root = "src/main.ed",
    .modules = "src" });
graph.import_modules(game, jolt, "jolt");                  // import jolt::shape; import jolt::world;
graph.link(game, graph.target_of(jolt, "jolt"));           // Jolt's code and the C interface
```

- The first build fetches Jolt (pinned to v5.7.0 in `build.lock`) into the package's `build/packages/JoltPhysics` and
  compiles it: about a minute on two cores, then it's cached like any other target.
- Jolt is always built optimized, also in a debug build of the game: physics at `-O0` is too slow to play.
  The option `jolt_debug` builds it in the game's mode with Jolt's asserts instead.
- The package's options are given where the game names it (`-D` on the command line only reaches the package when
  it is built on its own): `graph.dependency(std::build::local{ ... }, [("jolt_double_precision", "true")])`.
- The folder has no files outside itself: copying `packages/jolt` into another repository (or making it a repository
  of its own, then `graph.dependency(std::build::git{ ... })`) works the same way.

In the package's own folder, `edaxc test` runs `test/jolt_test.ed` (shapes, a box falling and coming to rest,
contacts, layers, queries, joints, a character walking up a stair, collision groups and material combining, saving and
restoring the state, debug drawing, a cloth, a car driving, a ragdoll falling over, a world stepping on a thread
pool and a body far from the origin) and `edaxc run jolt_falling_boxes` drops ten boxes.

## The API

Two modules, everything in namespace `jolt`. Their headers (`src/shape.edh`, `src/world.edh`) say what every function
does.

### Shapes (`jolt::shape`)

A shape is described by a struct and made with `jolt::shape::make(...)`, which returns `std::result<jolt::shape,
jolt::error>` (a bad description is Jolt's error text, never a crash):

| Description | Shape |
|---|---|
| `jolt::sphere{ .radius }` | A ball |
| `jolt::box{ .half_extent, .convex_radius }` | A box with slightly rounded edges |
| `jolt::capsule{ .half_height, .radius }`, `jolt::tapered_capsule{ ... }` | A capsule along y (characters) |
| `jolt::cylinder{ .half_height, .radius, .convex_radius }` | A cylinder along y |
| `jolt::convex_hull{ .points, .convex_radius }` | The convex hull of points: rocks, crates, simplified meshes |
| `jolt::mesh{ .vertices, .indices }` | A triangle mesh: level geometry (static and kinematic bodies only) |
| `jolt::height_field{ .samples, .side, .offset, .scale }` | Terrain (static and kinematic bodies only) |
| `jolt::plane{ .normal, .distance, .half_extent }` | A ground plane (static and kinematic bodies only) |
| `jolt::compound{ .parts }` | Several shapes as one, each `jolt::part{ .shape, .position, .rotation }` |

`s.scaled(v)`, `s.moved(position, rotation)` and `s.with_center_of_mass(offset)` make new shapes from one. A shape is a
reference to a shared Jolt shape: bodies keep their own reference, so a shape can go out of scope once its bodies exist,
and `s.clone()` is another reference, not a copy. `bounds()`, `volume()` and `center_of_mass()` describe it.

### Layers

Every body is on an object layer (a number below 64). `jolt::layers` says which layers collide and which broadphase
layer (below 16) each is in:

```edax
compile_time u16 still_layer = 0;
compile_time u16 moving_layer = 1;
compile_time u16 debris_layer = 2;

mut jolt::layers layers = jolt::layers::make(3);         // nothing collides yet
layers.collide(still_layer, moving_layer);
layers.collide(moving_layer, moving_layer);
layers.collide(still_layer, debris_layer);               // debris hits the level, not players
layers.set_broadphase(moving_layer, 1);                  // the moving bodies in their own, small tree
layers.set_broadphase(debris_layer, 1);
```

Layers that don't collide never meet in the broadphase, so they cost nothing. The same table filters queries: a ray's
`layers` is a mask (`jolt::layer_bit(still_layer)`, `layers.mask_of(moving_layer)`, `jolt::all_layers`).

### The world (`jolt::world`)

`jolt::world::make(jolt::world_settings{ .layers = ... })` makes one; the other settings (gravity, the most bodies,
body pairs and contacts, worker threads or the game's thread pool, temporary memory, how materials combine) have
defaults for a game-sized scene. The world owns everything in it: bodies, joints, characters, vehicles and ragdolls are
ids (`jolt::body_id`, `jolt::joint_id`, ...), and destroying the world destroys them. A call with an id that isn't in the world panics, as an index out of bounds does;
`w.contains(id)` asks first.

- **Bodies:** `w.add(jolt::body_desc{ .shape, .position, .rotation, .motion, .layer, ... })` with the material (friction,
  restitution, damping, gravity factor, mass, `.inertia_scale` per axis), `.quality = jolt::quality::continuous` for
  fast bodies, `.sensor` for trigger volumes and `.user_data` (an entity). `jolt::motion::still` bodies never move, `kinematic` ones move as the
  game says (`w.move_kinematic`) and push dynamic ones, `dynamic` ones are simulated.
- **Reading and changing them:** `placement`, `position`, `rotation`, velocities, `point_velocity`, `center_of_mass`,
  `mass`, `is_active`, and
  `set_placement`, `set_velocity`, forces, torques and impulses (at the center or at a point), `wake_up` /
  `put_to_sleep`, `set_motion`, `set_shape`, `set_layer`, material setters.
- **Many at once:** `w.placements(ids, mut out)` reads the placements of a list of bodies in one call, for copying them
  to the renderer or the ECS each frame.
- **Stepping:** `w.step(1.0 / 60.0)` (optionally with collision sub-steps). A fixed step keeps the simulation stable;
  `w.optimize()` after loading many bodies.
- **Contacts:** `w.contacts()` after a step: every pair that started touching (`contact_kind::added`, with point,
  normal and depth), stopped touching (`removed`), and, with `world_settings.report_persisted`, still touches. They are
  sorted, so the same scene gives the same list.
- **Queries:** `w.cast_ray(jolt::ray{ ... })` (the nearest hit, with point and normal), `w.cast_ray_all`, `w.overlap`
  (a shape at a placement), `w.overlap_bounds` (broadphase only) and `w.cast_shape` (a shape swept along a direction).
  Each takes a layer mask and a body to ignore.
- **Joints:** `w.add_joint(...)` with `jolt::fixed_joint` (welded), `point_joint` (ball joint), `hinge_joint` (door,
  wheel; optional angle limits), `slider_joint` (drawer, piston; optional limits) or `distance_joint` (rope, spring
  between limits; `.spring_frequency` and `.spring_damping` make the limits soft). `b = jolt::body_id::none()` attaches `a` to the world. `remove_joint`, `set_joint_enabled`; removing a
  body removes its joints.
- **Characters:** `w.add_character(jolt::character_desc{ .shape, .position, ... })` is Jolt's `CharacterVirtual`: the
  game sets its velocity and calls `w.move_character(id, seconds)`; it slides along walls, walks up stairs up to
  `step_up`, sticks to the floor going down, and pushes dynamic bodies. `w.character_ground(id)` says what it stands on
  (state, normal, the ground's velocity for moving platforms, its body). Gravity is the game's to add, so jumping and
  falling feel the way the game wants.
- **Collision groups:** `w.add_group_filter(n)` makes a table of `n` sub groups; `w.set_group_collision(filter, a, b,
  false)` stops two sub groups from colliding. A body's `.group = jolt::group{ .filter, .id, .sub_group }`: bodies of
  the same group id collide only as the table says (the parts of one machine), bodies of different groups as their
  layers say.
- **Materials:** `world_settings.friction_combine` and `.restitution_combine` (`jolt::combine::geometric`, `average`,
  `min`, `max`, `multiply`) decide how two touching bodies' friction and bounciness make the contact's.
- **Soft bodies:** `w.add_soft_body(jolt::soft_body_desc{ .vertices, .triangles, .pinned, ... })` is cloth (with pinned
  vertices) or, with `.pressure`, a balloon. It is a body like the others; `w.soft_body_vertices(id, mut out)` gives its
  vertices in world space each frame, for the renderer's mesh.
- **Vehicles:** `w.add_vehicle(jolt::vehicle_desc{ .body, .wheels, ... })` puts wheels with suspension, an engine and an
  automatic gearbox on a dynamic chassis body. `jolt::wheel` says where each wheel is, its size and suspension, how far
  it steers, its brakes and whether the engine drives it. `w.set_vehicle_input(id, jolt::vehicle_input{ .forward,
  .right, .brake, .hand_brake })` drives it; `w.vehicle_wheels(id, mut out)` places the wheel models and
  `w.vehicle_engine(id)` gives the rpm and gear. Removing the chassis removes the vehicle.
- **Ragdolls:** `w.add_ragdoll(jolt::ragdoll_desc{ .parts })` makes one dynamic body per `jolt::ragdoll_part` (shape,
  placement, parent, joint point, twist axis, swing and twist limits, mass), joined by swing-twist joints; parents and
  children don't collide. `w.ragdoll_bodies(id, mut out)` gives its bodies in part order, for pushing them and reading
  them like any body; `w.remove_ragdoll(id)` removes them all.
- **State:** `w.save_state()` returns the state of every body, joint, vehicle and character as bytes;
  `w.restore_state(bytes)` puts it back. Stepping again from a restored state gives the same result (rollback netcode,
  replays, a quick save). It only fits a world with the same bodies and joints, added in the same order.
- **Debug drawing:** `w.debug_draw(jolt::debug_draw_settings{ ... }, mut lines, mut triangles)` is Jolt's own drawing of
  the world (shapes as wireframe or solid, bounds, centers of mass, velocities, joints and their limits, soft body
  edges) as colored lines and triangles, for any renderer to show.
- **The game's threads:** `world_settings.pool = std::some(pool.clone())` (a `std::shared_ptr<std::thread_pool>`) runs
  the step's jobs as tasks on the game's pool instead of the world's own threads, so physics and the rest of the game
  share one set of workers. The thread that calls `step` runs jobs too while it waits.

## Double precision

Positions in a world of a few kilometres lose precision in f32: at 10 km a step is about a millimetre. The option
`jolt_double_precision` builds Jolt with `JPH_DOUBLE_PRECISION`:

```edax
std::build::project jolt = graph.dependency(std::build::local{ .path = "../edax/packages/jolt" },
    [("jolt_double_precision", "true")]);
```

- **World positions are `jolt::rvec3`** (`std::math::vec3<jolt::real>`; `jolt::real` is f64 with the option and f32
  without it): body and character positions, centers of mass, contact and hit points, ray origins, the positions of
  shape queries, joint points, ragdoll parts, soft body positions and vertices, debug lines and triangles and the debug
  camera. Code that writes `jolt::rvec3` and `jolt::real` builds in both modes.
- **Everything else stays f32:** velocities, forces, rotations, sizes of shapes, and positions inside a shape or a body
  (compound parts, wheels), since those are small.
- `jolt::double_precision` is a `compile_time bool` for code that differs between the modes.
- The whole program uses one mode: Jolt and its C interface are one library built with the define.

## How it works

```
your code ── jolt::shape / jolt::world (src/*.ed, Edax)
                │  plain structs and ids, no Jolt types
                ▼
             jolt_c (c/jolt_c.h, a C interface; module `jolt_c`, namespace `jc`, from g.import_c_headers)
                │
             c/jolt_c.cpp (C++): everything Jolt needs C++ for
                ▼
             Jolt Physics (C++, compiled into the same static library as jolt_c.cpp)
```

- **One C++ target** (`jolt_physics`) holds Jolt's sources and `jolt_c.cpp`, so both are compiled with the same `JPH_`
  defines; a mismatch there is the classic Jolt link or crash bug.
- **What `jolt_c.cpp` does for Jolt:** sets up the allocator, factory and registered types once (at the first shape or
  world, kept for the process); gives each world its temporary allocator and job system (`JobSystemThreadPool`, or a
  `JobSystemWithBarrier` that hands each ready job to the game: `jc_world_settings.queue_job`); builds
  the broadphase layer interface and both layer filters from the layer table; collects contacts in a
  `ContactListener` under a mutex (Jolt calls it from its worker threads) and hands them over sorted after the step;
  implements the query filters (layer masks, an ignored body); keeps joints, characters, vehicles (constraint and step
  listener), ragdolls and group filter tables per world, so removing a body never leaves a joint or vehicle pointing at
  it; draws through a `DebugRendererSimple` that collects lines and triangles (Jolt is built with
  `JPH_DEBUG_RENDERER`); and saves and restores the state through `StateRecorderImpl`, characters included.
- **No Edax code runs on Jolt's threads:** contacts are data read after `step`, so nothing in the game needs to be
  thread-safe for physics.
- **Ids are Jolt's body ids** (index and sequence number), so a removed body's id doesn't name a later body that reuses
  its index.

## Not covered yet

- **Code that decides contacts while they are made** (`OnContactValidate`, `OnContactAdded` changing friction per
  contact): it would run on Jolt's threads. Collision groups, layers and the material combine modes cover the usual
  cases as data; one-way platforms and similar rules are the next step.
- **Driving a ragdoll to an animation pose** (motors on its joints), tracked vehicles and motorcycles, and
  `TaperedCylinder`, `TriangleShape` and mutable compounds.
