# Undo and redo for a world: `std::ecs::edit`

Undo for a `std::ecs::world` without the code that changes the world doing anything: the history watches the world.

`import std;` is enough; the module loads when a file names `std::ecs::edit`.

## Rules
```edax
std::ecs::edit::begin(mut world);
...the user's tools...
std::ecs::edit::end(mut world, clock, mouse_held, true);
std::ecs::edit::undo(mut world);              // in a frame, between begin and end
```
- **A frame of the user's tools** is what happens between `begin` and `end`. Every entity added, changed or removed there is part of the step being made.
- **A step is done** when the user lets go: `held` is false and nothing changed for a moment (`clock` in seconds). A drag is one step.
- **What the world does by itself** (systems, loading, anything outside `begin` and `end`) is taken in silently and never undone. `end(..., record = false)` takes a frame's changes in the same way.
- **What a step keeps:** each entity's components that can be saved (`world.save_entities`), from before and after. Undo and redo put back whole entities; what isn't saved is made again by whoever makes it.
- **Handles:** an entity removed and brought back gets a new handle. `current(history, e)` is what an old handle is now.
- **`undo` and `redo`** return the step's label; `next_undo` and `next_redo` say what they would do.
- **`name(world, label)`** names the step being made, `finish(world)` ends it now, `forget(world)` drops every step.
- **Labels:** a step is named after what it changed ("Change buoy 1", "Delete 3 entities"). The `describer` resource tells the history what an entity is called; without it a single entity is "an entity".
- **The history** is the resource `std::ecs::edit::history` of the world (`done`, `undone`, `limit`).

## Rationale
- **Watching instead of commands:** with a command per edit, every tool, panel and plugin has to write its changes twice, and one that forgets breaks undo for everyone. The world already knows what changed.
- **Whole entities:** a step that stores entities as they are saved needs no knowledge of the components, so new component types are undoable the day they exist.
