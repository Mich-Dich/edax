# Entity Component System: `std::ecs`

`std::ecs` keeps a game's objects as **entities** (handles) with **components** (plain structs), and runs code over every entity that has a given set of components. The API follows EnTT's (`create`, `emplace` → `add`, `get`, `view<A, B>().each(...)` → `each(...)`), simplified where Edax can say more: **a query is the parameter list of its lambda**.

```edax
import std;
import std::ecs;
namespace ecs = std::ecs;

struct position { f32 x = 0.0; f32 y = 0.0; }
struct velocity { f32 x = 0.0; f32 y = 0.0; }

@ecs::resource
struct frame_time { f32 dt = 0.0; }

mut ecs::world w = ecs::world::make();
w.set_resource(frame_time{ .dt = 1.0 / 60.0 });
ecs::entity e = w.spawn(position{}, velocity{ .x = 1.0 });

w.each([](mut position& p, velocity& v, frame_time& t) {   // reads velocity, changes position
    p.x += v.x * t.dt;
    p.y += v.y * t.dt;
});
```

## Rules

### 1. Entities and components
| Call | Does |
|---|---|
| `ecs::world::make()` | An empty world |
| `w.create()` | A new entity without components |
| `w.spawn(a, b, ...)` | A new entity with these components, moved straight into their table |
| `w.add(e, c)` | Adds a component, or replaces the entity's one (EnTT's `emplace_or_replace`) |
| `w.remove<C>(e)` | Removes it; nothing when the entity doesn't have it |
| `w.has<C>(e)`, `w.get<C>(e)`, `w.get_mut<C>(e)` | Asks, reads, changes; `get` panics when the component is missing |
| `w.find<C>(e)`, `w.find_mut<C>(e)` | `std::option<C&>` / `std::option<mut C&>` |
| `w.get_mut_unmarked<C>(e)`, `w.touch<C>(e)` | The component to change without marking it (an editor's widgets that may change it), and marking it changed once they did |
| `w.destroy(e)`, `w.alive(e)`, `w.count()`, `w.count_with<C>()` | |
| `w.component_names(e)` | The type names of `e`'s components, as copies: for tools such as an editor's inspector ("unloaded type …" for a type whose code `forget_code` dropped) |

- An `ecs::entity` is an index and a generation. A destroyed entity's slot is reused with the next generation, so an old handle is never mistaken for the new entity: `w.alive(old)` is false, `w.get` on it panics.
- **Components are plain values** of any type. They are moved in and out of the world as bytes (Edax moves are bitwise), so they may own memory (`std::string`, `std::darray`).
- References from `get`, `find` and `each` borrow the world: the borrow rules stop a reference from outliving a change to the world.

### 2. Queries
```edax
w.each([](ecs::entity e, mut position& p, velocity& v) { ... });
w.each(ecs::filter::make().with<enemy>().without<dead>(), [](mut position& p) { ... });
```
- The lambda's parameters are the query (`std::meta::parameters_of`, see [Metaprogramming](../../language/compile-time/metaprogramming.md)):

| Parameter | Is |
|---|---|
| `T&` | a component the entity must have, read |
| `mut T&` | a component the entity must have, changed |
| `ecs::entity e` | the entity (a copy) |
| `R&` / `mut R&` of a `@ecs::resource` type | the world's resource (below) |

- Anything else is a compile error at the call: a component taken by value, `ecs::commands` outside a system, a lambda that changes its captures in a parallel query (see [checks](#checks)).
- A **filter** adds conditions that hand nothing out: `with<C>()`, `without<C>()`, and for tracked components `added<C>()` and `changed<C>()` (section 4).
- Inside a query the world's structure must not change: entities aren't created, destroyed or given other components. Record those changes as **commands** (section 5). The borrow rules enforce it: the lambda can't capture the world mutably while `each` runs.

**Whole columns.** `each_table` calls the lambda once per table with spans of its columns, for hand-written SIMD loops:
```edax
w.each_table([](std::span<mut position> ps, std::span<velocity> vs) {
    for (usize i : 0..ps.length()) { ps[i].x += vs[i].x; }
});
```
`std::span<T>`, `std::span<mut T>`, `std::span<ecs::entity>` and resources may be parameters.

**In parallel.** `w.par_each(pool, fn)` splits the matching rows into chunks of 4096 and runs them on a `std::thread_pool`. For work that is heavy per entity (a pose, a path, an AI's decision), `w.par_each_rows(pool, rows, fn)` makes tasks of at most `rows` entities, so a few dozen entities already spread over every thread. `fn` must be `std::shareable` and must not change its own captures; mutable data comes in through its `mut T&` parameters, which are different rows on every thread.

### 3. Resources and events
- A **resource** is one value per world (the frame time, input, a random generator). Its type is marked `@ecs::resource`; `w.set_resource(r)`, `w.resource<R>()`, `w.resource_mut<R>()`, `w.has_resource<R>()`, `w.take_resource<R>()`. Queries and systems get it as a parameter.
- **Events:** `w.send(e)` and `w.events<E>()` (a span, oldest first). An event stays in the world until the second `w.update()` after it was sent.
- **Events as a parameter:** `ecs::events<E>& hits` in a query or system. A **system gets every event exactly once**: the events it hasn't seen yet, whether they were sent before or after it in the frame (the world remembers, per system, how far it has read). It has to run at least every second `update()`; a system that was off for longer misses the events dropped in between. `w.each` with such a parameter, like `w.events<E>()`, gets everything the world still holds.
  ```edax
  w.add_system("update", "damage", [](ecs::events<hit>& hits, ecs::entity e, mut health& h) {
      for (hit& x : hits.all()) {
          if (x.target == e) { h.value -= x.damage; }
      }
  });
  ```

### 4. Change detection
- A component type marked `@ecs::tracked` gets two ticks per entity: when it was added and when it was last changed. Untracked components cost nothing for this.
- A tracked component is **changed** when a query hands it out as `mut T&`, or by `add` and `get_mut`/`find_mut`. The write marks it; whether the value really differs isn't compared.
- `filter.added<C>()` / `filter.changed<C>()` match entities whose tick is later than `filter.since(tick)`, by default the last `w.update()`. A system compares with its own previous run, so it sees each change once. Each table's column also keeps its newest tick, so a table where nothing changed since then is skipped whole: asking every frame what changed among a million unchanged entities costs next to nothing.
- `w.removed<C>()` lists the entities that lost a tracked `C` (or were destroyed with it) since the last `update()`.
- `w.update()` ends a frame: a new tick, events older than a frame dropped, `removed` lists emptied.

### 5. Commands
```edax
mut ecs::commands cmd = ecs::commands::make();
w.each([mut &cmd](ecs::entity e, health& h) {
    if (h.value <= 0) {
        ecs::entity corpse = cmd.spawn(position{}, decay{ .seconds = 5.0 });
        cmd.destroy(e);
    }
});
w.apply(mut cmd);
```
- `create`, `spawn`, `destroy`, `destroy_recursive`, `add`, `remove`, `set_parent` and `send` are recorded and carried out by `w.apply(mut cmd)`, in order.
- Entities a command buffer creates are **provisional**: their handles can be used by the following commands (`cmd.add(corpse, ...)`) and become real entities when applied.
- Component values are moved into the buffer's own memory, not boxed one by one; dropping a buffer without applying it drops them.
- **A command for an entity that is gone does nothing** (its component value is dropped). Two systems may destroy the same entity in one frame, or one may change what another destroys: with thousands of entities dying per frame that is the normal case, not a bug to panic on. A `set_parent` that would make a cycle still panics.
- After `w.apply(mut cmd)`, `cmd.entity_of(provisional)` is the entity a `create` or `spawn` made, until the next `apply`.

### 6. Hierarchy
- `w.set_parent(child, parent)` gives the child an `ecs::parent` component and appends it to the parent's `ecs::children` list (ordinary components, so queries can ask for them). Making an entity its own ancestor panics.
- `w.remove_parent(child)`, `w.parent_of(e)`, `w.children_of(e)` (a span), `w.each_descendant(root, fn)` (parents before their children: transform propagation).
- `w.destroy(e)` leaves its children without a parent; `w.destroy_recursive(e)` destroys the subtree. `w.clear()` destroys every entity and keeps resources, events and systems (a level change).

### 7. Systems
```edax
w.add_system("update", "movement", [](mut position& p, velocity& v, frame_time& t) { ... });
w.add_system("update", "reap", [](ecs::entity e, health& h, mut ecs::commands& cmd) { ... });
w.add_system("update", "ai", ecs::filter::make().with<enemy>(), [](mut brain& b, position& p) { ... });

w.run("update", pool);   // or w.run("update") on this thread
```
- A system's parameter is `@std::kept` and `run` is `@std::runs_kept`: what a system touches of the singletons counts where the systems run (`w.run(...)`), not where it is added (see [Singletons](../../language/memory/singletons.md)).
- A system is a query's lambda kept by the world under a schedule's name. It may also take `mut ecs::commands&`: its own buffer, applied after its stage.
- **What a system reads and writes is its signature.** `run` makes **stages** of the schedule's systems in the order they were added: a system joins the current stage unless it writes something another system there reads or writes, or reads what another writes. The systems of a stage run at the same time, their rows split across the pool; then the stage's commands are applied in the order of the systems.
- A system that changes a resource or records commands runs on one thread (its rows aren't split), but still at the same time as the other systems of its stage.
- `w.stages("update")` shows the stages, for tools and for checking that two systems really run together.
- **A system that takes no component and no entity runs once per `run`**: only resources, events and commands (`[](mut clock& c) { c.frame += 1; }`, a spawner, a system that counts events). The same holds for `w.each`.
- **Order:** systems run in the order they were added. `w.order("update", "input", "physics")` puts `input` before `physics` wherever the two were added, for systems that different parts of a program register; the order changes as little as the rules need. A circle of rules, or a rule that names a system the schedule doesn't have, panics at the next `run`.
- **Switching systems off:** `w.set_system_enabled("update", "ai", false)` (a paused game, a debug view), `w.system_enabled(...)`. A system that is off doesn't run and its rules wait for it. The stages of a schedule are worked out once and kept until a system is added, switched or ordered.
- **A fixed time step** is a loop around `run`: `accumulated += dt; while (accumulated >= step) { w.run("fixed", pool); accumulated -= step; }`.
- Systems must be `std::shareable` and must not change their captures.
- **While std::trace records**, every part of a system that runs is a zone named after the system (see [Tracing](../system/tracing.md)).

### 8. Saving, loading and moving entities
```edax
@std::ecs::persist{ .name = "game.health" }        // the name its values are saved under
struct health { f32 value = 100.0; }

@std::ecs::transient                               // never saved
struct gpu_handle { u64 buffer = 0; }

mut std::archive::writer out = std::archive::writer::make();
ecs::save_report saved = w.save_entities(region_entities.as_span(), mut out);   // saved.skipped: types it couldn't save

mut std::archive::reader in = std::archive::reader::of(bytes.as_span());
ecs::load_report loaded = w.load_entities(mut in)?;    // loaded.entities[i]: { .from = handle when saved, .to = new entity }

std::darray<ecs::moved_entity> moved = w.merge(move built_on_a_worker);   // a whole world moved in
w.destroy_all(region_entities.as_span());
```
- **What is saved:** per entity, every component whose type [`std::archive`](../io/archive.md) can save, under the hash of its persist name (`@ecs::persist`, else the type's full name): data outlives renamed types and fields, and is read by programs that know only some of the types. `@ecs::transient` components are left out; other types std::archive can't save (raw pointers, classes without `std::archive::archivable`) are left out and named in `save_report.skipped`.
- **Handles inside components follow the entities.** Fields of type `ecs::entity` (also in darrays, arrays, options and nested structs: found by reflection) are fixed up by `load_entities` and `merge`. A handle to an entity that wasn't saved becomes null; a parent that wasn't saved is dropped, and so are children that weren't.
- **Bulk:** `load_entities` reads an entity's components first and makes it straight in its table (one move, no table hops); `merge` moves rows table by table. Both stamp the components as added, so `added<C>()` filters see them. `merge` is how a region built on a worker thread (in its own world) enters the main world.
- **Unknown types are kept, not lost.** A component of a type the world doesn't know becomes an entry of `ecs::stored_components` on its entity: saved again unchanged, and turned back into the component when the type is registered (`w.register_component<C>()`, or the type's first use with `add`, `spawn`, `each`, ...). `load_entities` knows only registered types, so a program registers its types first. Handles inside stored data can't be fixed up (the world doesn't know where they are): they are right only until the data is loaded into a world again.

### 9. Plugins: component types whose code is unloaded
A component type's drop (and save and load) code is the code of whoever registered the type first. When a plugin is unloaded, the world must not keep calling it:
```edax
std::ecs::forget_report r = w.forget_code([&p](std::raw_ptr<u8> code) { return p.owns_code(code); });   // before `p` is destroyed
```
- Values of the plugin's component types become stored data (the ones std::archive can save; the others and transient ones are dropped, counted in `r.dropped`), its resources and event types are dropped and its systems removed, all while its code is still loaded.
- A forgotten type is registered again by its next use, with the user's code; its stored data comes back then. A plugin calls `w.register_component<C>()` for its types when it is activated.
- `ecs::world::make()` registers the world's own types (`parent`, `children`, `stored_components`) with the code of whoever made the world, and a program registers the types it declares itself the same way, so a plugin that happens to use them first doesn't own them.

### 10. How it is stored
- **Archetype tables.** Every set of component types has a table; each component is one column, aligned to the cache line (`std::cache_line_size`), plus one column of entity handles. An entity is a row.
- A query walks only the tables that have its components (matched once per new table, then cached), and calls the lambda row by row with references into the columns. After inlining, the loop is the plain loop over arrays one would write by hand: the movement query below runs as fast as `for (i) p[i].x += v[i].x * dt` over two arrays compiled by Clang (1.9 ms per frame for 1M entities in both).
- Adding or removing a component moves the entity's row to another table (the target is cached per table and component). That makes structural changes slower than in a sparse-set ECS, and queries over several components much faster: there are no lookups per entity.
- `get<C>(e)` is a lookup of the entity's table and row and of the column (a direct-mapped cache of the component's index, then an array).

| 1M entities (`bench/edax/ecs_world.ed` vs EnTT 3.13 views, GCC 13 -O2, best of 5) | std::ecs (ms) | EnTT (ms) | |
|---|---|---|---|
| spawn with 2 components | 50 | 50 | 1.00x |
| add a component to 833k | 47 | 15 | 3.09x |
| 100 x `pos += vel * dt` over 1M | 192 | 447 | 0.43x |
| 100 x a 2-component query over 500k (of 1M) | 33 | 208 | 0.16x |
| 1M `get<position>` in shuffled order | 40 | 34 | 1.19x |
| add + remove a component on 100k | 34 | 10 | 3.59x |
| destroy 1M | 151 | 337 | 0.45x |
| **whole program** | **533** | **1182** | **0.45x** |

EnTT's owning groups make its iteration faster than its views shown here, at the cost of declaring them; std::ecs needs nothing declared.

### Checks
Calls with parameters a query can't hand out are compile errors at the call, with the instance chain: `w.each([](position p) {})` (by value), `ecs::commands` in `each`, `set_resource` of a type without `@ecs::resource`, `changed<T>()` of an untracked `T`, `par_each`/`add_system` with a lambda that changes its captures.

## Rationale
- **The parameter list is the query.** EnTT writes `registry.view<position, const velocity>().each([](position&, const velocity&) {})`: the components twice, and `const` must match. Here the lambda alone says which components and which are written, with the `mut` that already marks every mutable reference in Edax. Systems get their reads and writes (for scheduling) from the same place, so the schedule can't disagree with the code.
- **Archetypes over sparse sets.** Games iterate far more often than they add components. Archetype tables make every query a walk over contiguous arrays, which is what the optimizer vectorizes and what caches like. Structural changes cost a row move; record them in commands and apply them in bulk.
- **Nothing costs more than it looks.** Change ticks only exist for `@ecs::tracked` components; resources and events are opt-in types; parallelism needs a pool argument. The query loop is the hand-written loop.
- **Safe by default.** Handles carry generations; references borrow the world; structural changes inside queries go through commands; systems that would race are put in different stages, and lambdas that would race are compile errors.
- **One way.** Systems are the same lambdas as `each`; filters are values; commands are the only deferred mutation.

## How it is tested
- **Against a model** (`tests/action/run/ecs_fuzz.ed`): random spawns, adds, removes, destroys, re-parenting, command batches (with commands on entities that die earlier in the batch) and queries, mirrored in plain arrays and compared in full every 500 operations: liveness of every handle ever made, every component value, parents and children, counts, and what `each`, filters and `each_table` visit. Millions of operations over many seeds agree, also under AddressSanitizer.
- **Saving and plugins** (`tests/action/run/ecs_save_load.ed`, `tests/action/build/ecs_plugin.ed`): save, load into worlds that know all, some or none of the types, revive on registration, merge, handle fix-up; a plugin's types, resource and system forgotten before it is unloaded and its data back after it is loaded again (clean under Valgrind).
- **Threads against one thread** (`tests/action/run/ecs_parallel.ed`): the same schedule (eight systems with conflicts, a filter, change detection, commands that destroy and spawn, events) run on a pool and on one thread must leave the same world. Clean under ThreadSanitizer.
- **Many tables:** 500 000 entities spread over 4096 archetypes: 3.5 million adds in 0.28 s; a query over all 4096 tables takes 0.7 ms, one that matches an eighth of them 0.05 ms.

## Planned (not implemented yet)
- Run conditions as functions, and the world itself as a system parameter (an exclusive system is a function called between two `run`s for now).
- Batched structural changes: adding a component to many entities moves them one by one (about 50 ns each while the tables fit the cache, three times that when they don't; EnTT's sparse sets are about three times faster at this, and two to six times slower at queries).
- Relationships beyond parent/child, prefabs. Resources aren't saved by `save_entities`.
- Sparse-set storage for components that are added and removed every frame.
