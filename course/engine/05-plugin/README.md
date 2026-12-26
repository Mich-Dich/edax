# Engine lesson 5: A plugin

A script belongs to one entity. Some things belong to nobody: the weather, the tide, a rule that holds for every boat at once. For those you write a **plugin**. The renderer, the editor and the ocean of Gluttony are plugins, written against the same interface that you use here.

**You will learn:** `plugin_info`, `GLT::api::module` and its hooks, state for each session, components with the plugin's code, and how a plugin is built and found.

**You will build:** a plugin that burns the boats' fuel (`exercise.ed`).

Examples are in [`examples/`](examples); `python3 course/check.py e5 --examples` checks them.

---

## 1. Two declarations

```edax
@std::plugin_export
compile_time GLT::api::plugin_info info = GLT::api::plugin_info{
    .name = "tide",
    .display_name = "Tide",
    .load_phase = GLT::api::phase::application_init,
    .ticks = true,                                  // without it no update hook is called
    .dependencies = [],
};

@std::plugin_entry
class tide_plugin : GLT::api::module {
    static tide_plugin make() { return tide_plugin{}; }
    ...
}
```

The engine reads `info` without running any of the plugin's code: that is how the launcher lists plugins. `target` is for the plugin that fills one of the engine's parts (`"renderer"`, `"physics"`, ...). Without it a plugin is an extension, and a project may run any number of those.

## 2. The hooks

| Hook | Called |
|---|---|
| `on_activate`, `on_deactivate` | the plugin comes and goes: register with `ctx.services`, subscribe to events |
| `on_update` | once a pass |
| `on_session_start`, `on_session_end` | for every session |
| `on_session_update` | once a pass for every session |

**A session is a world that runs.** The editor has one that it edits, Play makes another, and a multiplayer test runs several at once. State that belongs to a game therefore lives **in the session's world**, as components and resources, and not in fields of the plugin class. The question to ask about each field: if two games ran side by side, would they share it?

`ctx.running` is false while the game is paused, and always in the editor's own world.

The contexts are views. Keep copies, posters and inboxes, never a context.

## 3. Components from a plugin

```edax
void on_session_start(mut GLT::api::session_context& ctx) mut override {
    ctx.world.register_component<tide>();
    ctx.world.set_resource(water_level{});
}
```

`register_component` in the hook ties the type to this plugin's code. When the plugin is unloaded, the world turns its values into stored bytes, and they come back when the type is registered again. That is how a component survives a hot reload, and why a world can be opened, and saved again, without the plugin that made it. The name in `@std::ecs::persist` is what the bytes are kept under.

`GLT::inspect::register_component<tide>(...)` in `on_activate` shows it in the Inspector, with the rows made from its fields.

Example: [`tide.ed`](examples/tide.ed).

## 4. Building it

A game's code is one such plugin, called `game`. The editor writes it with your first script. The interesting part of its [`build.ed`](../../../example/harbour/code/build.ed):

```edax
std::build::project engine = graph.dependency(std::build::local{ .path = core_folder });
std::build::target game = graph.add_plugin(std::build::edax_target{ .name = "game", .root = "src/plugin.ed", .modules = "src" });
graph.import_modules(game, engine, "engine");
graph.link(game, graph.target_of(engine, "engine"));       // its code and state: in the program that loads the plugin
```

The plugin uses the engine's headers and is linked against the running engine itself, not against a copy. So `GLT::application` in your plugin is the one the engine uses. The lesson's programs compile the engine's modules in instead, because they run without it.

---

## Your goal

Fill in the hooks of `fuel_plugin` in `exercise.ed`, so that it prints:

```
5.0 l burnt, 1 tank(s) empty
the tug ran dry
the ferry has 38.0 l left
```

<details>
<summary>Hint 1: one query</summary>

`ctx.world.each([seconds, mut &dry](GLT::world::name& n, mut fuel_tank& t, mut fuel_log& log) { ... })` has all it needs. What burns is `(t.burns * seconds).min(t.left)`, so the last litre isn't counted twice.
</details>

<details>
<summary>Hint 2: the event</summary>

Collect the names of the boats that ran dry in a darray and post after the query: `ctx.events.post(tank_empty{ ... })`. A tank that was empty before is skipped at the start, so each boat is told once.
</details>

---

## Try this afterwards

1. Keep the litres in a field of `fuel_plugin` instead of the resource. What goes wrong in the editor?
2. Leave out `.ticks = true`. Does the exercise notice?
3. Move the plugin into [`example/harbour`](../../../example/harbour/README.md).

<details>
<summary>Answers</summary>

1. Play a second time and the count goes on from the first game: the plugin outlives the sessions.
2. No, the stage calls the hook anyway. The engine wouldn't: your boats would sail for free, without any message.
3. The hooks go into `game_entry` in `code/src/plugin.ed`, its `info` gets `.ticks = true`, and the components move into a module of their own that `scripts.edh` imports.
</details>

## Recap

- `info` describes, the entry class acts, the hooks say when.
- A game's state lives in its session's world.
- Components registered by the plugin outlive a reload and even a missing plugin.

That's the course. [`example/harbour`](../../../example/harbour/README.md) puts the lessons together, and Gluttony's own [`docs/scripting.md`](https://github.com/Mich-Dich/Gluttony/blob/main/docs/scripting.md) and the plugins in its `plugin/` folder are the best next reading.
