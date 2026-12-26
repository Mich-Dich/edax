# Std lesson 14: Entity worlds (`std::ecs`)

A game has thousands of things that are each a bit different: this one moves, that one burns, a third does both. Class hierarchies handle that badly. An **entity component system** turns it around: an *entity* is only a number, a *component* is a plain struct attached to it, and code runs over all entities that have a certain set of components. `std::ecs` keeps equal sets in tables of columns, so such a loop is a walk over arrays.

If you know EnTT, you know the idea. The difference is the query: in Edax **the parameter list of the lambda is the query**.

**You will learn:** worlds, entities and components, queries and filters, resources, systems and schedules, commands, events in a world, change detection, hierarchies.

**You will build:** a harbour in a storm (`exercise.ed`).

Examples are in [`examples/`](examples); `python3 course/check.py s14 --examples` checks them. `namespace ecs = std::ecs;` keeps names short.

---

## 1. Worlds, entities, components

| Call | Does |
|---|---|
| `ecs::world::make()` | an empty world |
| `w.spawn(a, b, ...)` | a new entity with these components |
| `w.add(e, c)`, `w.remove<C>(e)` | attaches (or replaces) and removes one |
| `w.has<C>(e)`, `w.get<C>(e)`, `w.get_mut<C>(e)` | asks, reads, changes; `get` panics when it is missing |
| `w.find<C>(e)` | a `std::option<C&>` |
| `w.destroy(e)`, `w.alive(e)` | |

Any struct can be a component, also an empty one: `struct anchored { }` is a mark. An `ecs::entity` is an index with a generation. When an entity is destroyed and its slot used again, the old handle stays dead instead of quietly meaning the new entity.

## 2. Queries

```edax
w.each([](mut position& p, velocity& v) { p.x += v.x; });            // everything that has both
w.each([](ecs::entity e, name& n) { ... });                           // with its handle
w.each(ecs::filter::make().without<anchored>(), [](velocity& v) { ... });
```

`T&` reads a component, `mut T&` changes it. So the query, the access and the code are one text and can't disagree. A filter adds conditions that hand nothing out: `with<C>()`, `without<C>()`.

A component by value is refused with `a component is passed by reference: write 'position&' or 'mut position&'`.

**The order of a query is not the order you spawned in.** Entities with equal sets of components lie together, table by table. When order matters, collect and sort.

Examples: [`worlds.ed`](examples/worlds.ed), [`err_by_value.ed`](examples/err_by_value.ed).

## 3. Resources, systems, commands

A **resource** is one value per world, on a type marked `@ecs::resource`: the time, the input, the weather. Queries get it as a parameter like a component.

A **system** is a query that the world keeps under a schedule's name:

```edax
w.add_system("update", "leak", [](mut boat& b, leaking& l, sea_clock& c) { b.hull -= l.rate * c.step; });
w.run("update");              // or w.run("update", pool)
```

What a system reads and writes is its signature, so `run` can put systems that don't disturb each other into one **stage** and run them at the same time when you give it a thread pool. Systems that do conflict run in the order they were added. A system without components runs once per `run`.

**Never change the structure inside a query.** Spawning, destroying, adding and removing move entities between tables while the query walks them. A system takes `mut ecs::commands& cmd` instead and records what should happen; it is carried out after the stage. Outside of systems, make the buffer yourself and call `w.apply(mut cmd)`.

**Events:** `cmd.send(sunk{ ... })` or `w.send(...)`, and `ecs::events<sunk>&` as a system's parameter. A system sees each event once. `w.update()` ends the frame: events that are old enough go, and change detection starts a new tick.

Examples: [`systems.ed`](examples/systems.ed), [`err_queries.ed`](examples/err_queries.ed).

## 4. Change detection and hierarchies

A component marked `@ecs::tracked` remembers when it changed. `ecs::filter::make().changed<transform>()` then finds only the entities whose component was handed out as `mut` since the last `update()`. Among a thousand things that stand still, the work is the three that moved.

`w.set_parent(child, parent)` builds a tree. `w.each_descendant(root, f)` calls `f` for the root first, then for everything below it, parents before their children, which is the order transforms need. `w.destroy_recursive(e)` takes the whole branch.

---

## In the engine

A session of Gluttony is an `ecs::world` with a router and a clock. Components live next to the code that uses them, in the core and in plugins, and carry `@std::ecs::persist{ .name = "glt.camera" }`: the name their values are saved under, so a type can be renamed without losing anybody's world. Each pass, [`core/src/render/follow.edh`](https://github.com/Mich-Dich/Gluttony/blob/main/core/src/render/follow.edh) places children after their parents, and only where something changed.

Example: [`engine_follow_parent.ed`](examples/engine_follow_parent.ed).

---

## C++ → Edax at a glance

| EnTT | Edax |
|---|---|
| `entt::registry` | `ecs::world` |
| `r.create()` + `r.emplace<A>(e, ...)` | `w.spawn(a{ ... })` |
| `r.view<P, const V>().each([](P&, const V&) {})` | `w.each([](mut p& a, v& b) { })` |
| `entt::exclude<A>` | `ecs::filter::make().without<a>()` |
| `r.ctx().emplace<T>()` | `w.set_resource(t{ })` |
| a system's order kept by hand | `add_system` and the stages `run` makes from the signatures |
| destroying in a loop, with care | `ecs::commands` |

---

## Your goal

`exercise.ed` has two boats on their way to the harbour at x = 0 and a barge on a rope behind the tug. Write the three systems and `follow`, so that it prints:

```
pass 3: ferry is in the harbour
pass 3: tug is in the harbour
the barge lies at -5.0, 2 in the harbour, 0 under way
1 left, barge alive: false
```

<details>
<summary>Hint 1: "count" and "move"</summary>

"count" has one parameter, `mut pass& p`, and so runs once. "move" is `[](mut position& at, velocity& v, pass& p)`.
</details>

<details>
<summary>Hint 2: "arrive"</summary>

The filter keeps out who is there already. The lambda asks for `ecs::entity e, name& n, position& at, velocity& v, pass& p, mut ecs::commands& cmd` and records with `cmd.send`, `cmd.add` and `cmd.remove<velocity>`.
</details>

<details>
<summary>Hint 3: <code>follow</code></summary>

Two steps: a query that pushes `(e, t.rope)` into a darray, then a loop over it with `w.parent_of(e)`, `w.get<position>(puller)` and `w.get_mut<position>(e)`. During the query the world is busy.
</details>

---

## Try this afterwards

1. Print `w.stages("update")` after `add_systems`.
2. Let "arrive" take `velocity v` without the `&`.
3. Leave out `cmd.remove<velocity>(e)`. What changes in the output?
4. Destroy the tug with `w.destroy(tug)` instead of `destroy_recursive`.

<details>
<summary>Answers</summary>

1. Three stages: each system reads what the one before it writes, so none can share a stage.
2. The library's own check: `a component is passed by reference: write 'velocity&' or 'mut velocity&'`.
3. The boats sail on through the harbour: `0 under way` becomes `2`, and the barge, tied to the tug, ends at `-3.0`.
4. `2 left, barge alive: true`: children stay behind without a parent.
</details>

## Recap

- Entities are handles with a generation, components are plain structs, the lambda's parameters are the query.
- Systems declare what they touch by their signature. Structural changes go through commands.
- `w.update()` ends a frame. `@ecs::tracked` finds what changed.

Next: [std lesson 15](../15-events/README.md), events and state machines.
