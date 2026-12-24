# Dynamic Libraries and Plugins

A program can use code from shared libraries in three ways:

| Kind | Loaded | Declared in `build.ed` | Used through |
|---|---|---|---|
| **Shared library** | When the program starts, by the OS | `g.add_shared_library(...)` of an `edax_target` or a `c_target`, then `g.link` | Ordinary imports and calls, as for a static library |
| **Edax plugin** | At run time, chosen by the program | `g.add_plugin(...)` | `std::plugin_library`: its exported constants and functions; `std::plugin<I>`: an object implementing an interface `I` |
| **The program itself, for its plugins** | It is the program | `g.add_plugin_host(...)` for the program, then `g.link(plugin, program)` | The plugin imports the program's modules and calls them: the code and state of the program that loaded it (see "A program its plugins link") |
| **C library** | At run time, chosen by the program | Nothing (any C shared library) | `std::c_library`: named C functions, called in `unsafe` |
| **Hot-reloaded program** | The program's own code: loaded by a small runner, loaded again on each rebuild | `g.hot_reload(t)` | Nothing: the program is written as usual (see "Hot reload of programs") |

A program may load **several plugins of the same interface** (renderers, importers, scripting back ends) and any number of C libraries, side by side.

## Rules

### Edax plugins: `std::plugin<I>`
A plugin provides one object implementing an interface `I` that the program and the plugin both import.

**In the plugin** (a target added with `g.add_plugin`):
```edax
import renderer_api;                       // declares interface renderer_api::renderer

namespace vulkan_backend {
    @std::plugin_entry
    class renderer : renderer_api::renderer {
        void draw(renderer_api::frame& f) mut override { ... }
        static renderer make() { ... }
    }
}
```
- At most one class is marked `@std::plugin_entry`. It implements the plugin's interface and has a `static` method `make()` that `std::plugin<I>::create` calls. A plugin without one only exports constants and functions (below).
- The build writes the plugin as `<name>.so` into its output folder, `build/<mode>/` unless `build.ed` chooses another (`g.output_dir`, see [Edax as a Build System](../../build/build-system.md)). **Where a program looks for plugins is up to the program:** next to it, in a folder from a config file or the command line, in several places. The build only puts the files where `build.ed` says.

**In the program:**
```edax
std::result<std::plugin<renderer_api::renderer>, std::plugin_error> loaded =
    std::plugin<renderer_api::renderer>::load(std::filesystem::executable_dir() / "plugins" / "vulkan.so");   // wherever the program keeps them

mut std::plugin<renderer_api::renderer> vulkan = loaded?;
vulkan->draw(frame);                        // the plugin's object, through the interface (dynamic dispatch)
```
- **`std::plugin<I>::load(path)`** is a static function of the type that describes what is loaded, so the result's type says what the library must provide. It is `std::plugin_library::open(path)` followed by `std::plugin<I>::create` (below).
- Loading checks that the library's entry class implements **this** `I`, built from the same declaration of `I` (a hash of the interface: its methods and their types), and with the same `edaxc` version. `I` may be the interface the entry class implements or any interface that one extends: the plugin's descriptor lists all of them with the class's itable for each, so an entry `class vulkan : engine::renderer` with `interface renderer : engine::module` loads as `std::plugin<engine::renderer>` and as `std::plugin<engine::module>`. Any mismatch is `std::error(std::plugin_error::incompatible)` with the reason, never a crash at the first call.
- `*p` / `p->` give the object as `I&` (`mut I&` through a `mut` plugin). These are references into the plugin, so they can't outlive it (see [Ownership, Copies, Moves and References](../../language/memory/ownership-and-references.md)).
- **Destroying the `std::plugin` destroys its object and unloads the library.** Values the plugin returned that own memory from the plugin's code must be destroyed first; the borrow rules enforce this for everything that borrows the plugin.
- Edax types (strings, containers, results) can cross the boundary, because both sides are built from the same modules by the same `edaxc`.
- Errors: `std::plugin_error` is `not_found` (also when the file is there but the system can't load it, because a symbol or another library is missing; a line on stderr says which), `not_a_plugin`, `incompatible`, `platform_error`, and for the steps below `symbol_not_found`, `symbol_type_mismatch`, `no_entry`, `already_created` (a plugin with singletons makes one object per load), `state_conflict` (it touches shared state that loaded code holds while calling it) (and `state_changed` for `reload`).

### Opening without creating: `std::plugin_library`
A program often needs to know what a plugin is before it makes anything of it: its name, its version, what it depends on, which subsystem it implements. `std::plugin_library` opens a plugin and reads what it exports by name, typed; the plugin's object is made only by `std::plugin<I>::create`, or never.

**In the plugin**, `@std::plugin_export` marks a `compile_time` constant or a free function:
```edax
import engine_api;                        // declares view struct engine_api::plugin_info and interface engine_api::renderer

namespace vulkan_backend {
    @std::plugin_export
    compile_time engine_api::plugin_info info = engine_api::plugin_info{
        .name         = "vulkan_renderer",
        .version      = std::version{ .major = 1, .minor = 2 },
        .dependencies = ["window", "virtual_file_system"],
    };

    @std::plugin_export
    u32 feature_level(u32 extra) { ... }

    @std::plugin_entry
    class renderer : engine_api::renderer { ... static renderer make() { ... } }
}
```
- An exported constant is stored in the library as read-only data, computed by edaxc. Its type is plain data: numbers, `bool`, `char`, simple enums, `std::str`, `std::span`s and structs of these. A struct holding a `std::str` or `std::span` is a `view struct`: it shows the plugin's memory.
- **Text is `std::str`, not `std::static_str`.** A `std::static_str` is taken to live as long as the program and is never borrow-checked, but a plugin's text goes away when the library is unloaded. As a `std::str` (a view), every copy of it, and every field read out of the constant, borrows the library. A type holding a `std::static_str` can't be exported, and `lib.value<T>` with such a `T` is a compile error.
- An exported function is a free function, not a template, without interface-reference parameters.
- Exports are found by their **name alone**, without the namespace; two exports with one name are an error. The annotation's target is `std::meta::target::variable` or `function`.

**In the program:**
```edax
// discovery: nothing of the plugin is made
std::plugin_library lib = std::plugin_library::open(dir / "vulkan.so")?;
engine_api::plugin_info& info = lib.value<engine_api::plugin_info>("info")?;
bool is_renderer = lib.provides<engine_api::renderer>();
std::plugin_library::function<u32(u32)> level = lib.function<u32(u32)>("feature_level")?;
u32 l = level(2);                              // a safe call: the signature was checked

// activation, when the program needs it
mut std::plugin<engine_api::renderer> r = std::plugin<engine_api::renderer>::create(move lib)?;
```
| Function | Does |
|---|---|
| `std::plugin_library::open(path)` | Loads the library, checks that it is a plugin built by this edaxc. Makes nothing |
| `lib.value<T>(name)` | The exported constant `name` as `T&`. Its name **and** type are checked: the hash of `T`'s name and shape (`std::meta::layout_hash<T>()`: fields, alternatives, element types, size). A plugin built with another `plugin_info` is `symbol_type_mismatch`, not garbage |
| `lib.function<R(A...)>(name)` | The exported function as `std::plugin_library::function<R(A...)>`, checked by signature; called like any function, without `unsafe` |
| `lib.owns_code(address)`, `p.owns_code(address)` | Whether a code or data address (a function pointer's, a constant's) is in the plugin: what must be let go before it is unloaded (`std::ecs::world::forget_code`) |
| `lib.provides<I>()` | Whether the entry class implements `I`, directly or through an interface that extends `I` (the interface hash); makes nothing |
| `std::plugin_library::open_copy(path)` | Opens a copy of the file as a library of its own, with its own singletons, also while the file is loaded already |
| `(move p).close()` | Destroys the entry object of a `std::plugin<I>` and returns the library, still loaded: for a program that lets other objects the plugin made live on and unloads it after the last one |
| `std::plugin<I>::create(move lib)` | Makes the entry object with `make()`; the plugin owns the library from then on. `no_entry` without an entry class, `incompatible` for another interface. On an error the library is unloaded |
| `p.reload(move lib)` | `reload` with a build that is open already, so its exports can be checked first |

- **Everything `lib` gives out borrows it.** `info` is a reference into the library and `level` a view of it, and so are the views read out of `info` (`std::str name = info.name;`), so none of them can outlive `lib`, and `lib` can't be moved into `create` while they are used: copy what is needed into owned values first (`std::string::from(info.name)`). In C++ the same mistake is a dangling `const char*` after `dlclose`; here it is a compile error.
- **Opening runs no plugin code.** The plugin's globals are stored when its code first runs: in `create`, or at the first call of an exported function. The operating system still loads the shared libraries the plugin itself links.
- The interface hash is what a plugin *is*: `provides<I>()` replaces an enum of subsystems in the plugin's description.

### Shared Edax libraries
```edax
std::build::target core = g.add_shared_library(std::build::edax_target{ .name = "core", .root = "core/core.ed" });
std::build::target app  = g.add_executable(std::build::edax_target{ .name = "app", .root = "app/main.ed" });
g.link(app, core);              // app imports core's modules; their code is in libcore.so
```
- The library's modules are those in the directory of its `.root` (and below). Their code is compiled once, into `lib<name>.so` in the programs' directory; programs find it there (`$ORIGIN`).
- A program's root file may stand in that directory too (`core/entry_point.ed` next to `core/core.ed`, with `.root = "core/entry_point.ed"` for the program): the root is the program's own module and is compiled into the program; the library holds every other file it imports.
- Everything the modules define that isn't generic is in the library: functions, methods, `static` variables, vtables and type ids, so there is one of each (`cast::dynamic` works on objects made on either side). Its `static` variables are initialized when the library is loaded.
- **Plugins link it too** (`g.link(plugin, core)`), and share its state, singletons included. Each may import the library's modules under a name of its own (`g.import_modules(plugin, project, "engine")`): the symbols are named after the library, not after the import.
- Programs and plugins look for the library by its file name (SONAME) next to them, so a build folder can be moved.
- Values of any size cross the boundary: parameters and results may be large structs, as inside one program.
- A named `compile_time` constant is each binary's own copy (a plugin can use one the library itself never needed), so don't compare the addresses of constants.
- **Generic code is made where it is used**: `core::biggest<u32>` or `std::darray<core::item>` are instantiated in the program, as for a static library, since the library can't know its users' type arguments.
- Each side has its own copy of the standard library's code, as a plugin has; Edax types cross the boundary because both sides are built from the same modules by the same `edaxc`, in the same mode.
- std's own singletons are per copy by design (a plugin may have them, unlike singletons of the program's modules). `std::trace`'s joins the process's one recording when the plugin is loaded, and `~std::plugin_library` hands the texts of not yet collected records over before it unloads the library (see [Tracing](tracing.md)).
- With shared libraries in the program, whole-program devirtualization is off (the library's code doesn't know the program's classes).
- A failed entry check of a library function names the caller's line for calls inside the library; for calls from a program it names the function only.

### A program its plugins link
```edax
std::build::target engine = g.add_plugin_host(std::build::edax_target{ .name = "engine", .root = "src/main.ed", .modules = "src" });
std::build::target tools  = g.add_plugin(std::build::edax_target{ .name = "tools", .root = "tools/tools.ed" });
g.link(tools, engine);          // tools imports engine's modules; their code and state are the program's
```
- `g.add_plugin_host` makes a program like `g.add_executable`'s, with `main`. Its modules are those in the directory of its `.root` (and below), as a shared Edax library's; the root file itself is the program's own. No library is built: the program is one file.
- A plugin that links it (`g.link(plugin, host)`) doesn't get a copy of those modules. It calls the program's code and uses the program's state, singletons included, so there is one of each for the program and all its plugins. This is what `-rdynamic` gives a C++ program whose plugins use its symbols.
- The plugin finds the program's symbols when the program loads it. Nothing of the program is linked into the plugin and the plugin doesn't name a file it needs, so **only this program can load it**; any other program gets `std::plugin_error::not_found`, and the loader says which symbol is missing.
- A module is in the program when the program imports it, directly or through its other modules. A plugin that imports a module of the program's directory which the program itself never imports can't be loaded (a symbol is missing): keep a list of imports in the root for the modules only plugins use.
- **Only plugins can link it.** A second program or a test that needs the same modules imports them and compiles them in (`g.import_modules`); linking the host from one is an error before anything is built.
- A plugin is built without its host: building a plugin project never rebuilds the program it links, also not a host of another project (`g.target_of`). The program is built when it is asked for; `g.depends_on(host, plugin)` builds the plugins with it.
- What holds for a shared Edax library holds here: everything that isn't generic is the program's (functions, methods, `static` variables, vtables, type ids), generic code is made where it is used, each side has its own copy of the standard library, whole-program devirtualization and link-time optimization across the whole program are off for the host, and the rule for state held across calls (E4235, `state_conflict` when loading) is checked the same way.
- When to take which: a shared Edax library when several programs share the code (an editor and a player that both load the plugins); a plugin host when there is one program.
- Linux only for now (the program's symbols are put into its dynamic symbol table).

### C libraries: `std::c_library`
```edax
mut std::c_library vk = std::c_library::load("libvulkan.so.1")?;
std::c_library::function<std::raw_ptr<u8>(std::raw_ptr<u8>, std::raw_ptr<u8>)> get_proc =
    vk.function<std::raw_ptr<u8>(std::raw_ptr<u8>, std::raw_ptr<u8>)>(c"vkGetInstanceProcAddr")?;
unsafe {
    std::raw_ptr<u8> create = get_proc(nullptr, c"vkCreateInstance");
}
```
- `std::c_library::load(name)` uses the OS's search rules (a file name) or a path.
- `lib.function<R(A...)>(c"symbol")` looks up a C function by name and returns a `std::c_library::function<R(A...)>`. It is a **view** of the library, so it can't outlive it, and calling it is `unsafe`: the compiler can't check that the C function has that signature. Parameter and result types follow the C interop rules (see [C and C++ Interop](../../language/interop/c-interop.md)).
- A missing symbol is `std::error(std::c_library_error::symbol_not_found)`.
- `lib.table<T>()` fills a whole binding at once: every field of the struct `T` is a `std::fn_ptr<...>` named after the C function it holds, looked up by reflection, so adding a function is adding a field. `std::error(name)` names the first missing one. The table's pointers are plain function pointers, not views: whoever keeps the table keeps the library alive with it (`std::audio` keeps both in one class, as `std::windowing::x11` does with its own loader).
```edax
struct maths {
    std::fn_ptr<f64(f64)>       sqrt;
    std::fn_ptr<f64(f64, f64)>  fmax;
}
maths m = libm.table<maths>()?;     // error("fmax") if libm lacked it
unsafe { std::println(f"{m.sqrt(81.0)}"); }
```
- Destroying the `std::c_library` unloads it.

### Hot reload
Any plugin can be replaced while the program runs:
```edax
mut std::plugin<game_api::game> game = std::plugin<game_api::game>::load(path)?;
...
game.reload(path)?;          // the new build of the same plugin, with the state carried over
```
- `reload` checks the new library like `load` (same interface hash, same edaxc) and makes the new build's object with its `make()`. On any error the old build stays loaded and in use.
- If the `@std::plugin_entry` class is also marked `@std::hot_reload_state`, its state is carried over **field by field by name**, using the layout table (name, offset, size, type hash) edaxc puts in each build's descriptor:
  - a field both builds have gets the old value; a field only the new build has keeps the value `make()` gave it; a field only the old build had is destroyed with the old object;
  - a field whose type changed refuses the reload: `std::plugin_error::state_changed`, before anything moved.
  - The values are moved, not copied: the old object, holding the new build's defaults, is destroyed by the old build, then the old library is unloaded.
- Only the entry object's own fields are migrated. A field's type is compared as a whole (its hash covers its layout), so a changed struct inside it counts as a changed type. Function pointers and interface pointers into the old library must not be kept in that state; everything else the plugin rebuilds itself.
- The file may be replaced in place: a path that is loaded already is looked at again, so the new build is loaded while the old one is still there.
- The symbols of a plugin's C and C++ libraries stay inside the plugin. (Exported, some C++ symbols would keep it loaded until the program ends.)
- Values that borrow the old library must be gone first; the borrow rules enforce it, as for unloading.
- `std::filesystem::watch(dir)` reports changed files below a directory (`changes()` without waiting, `wait(ms)`), so a program can rebuild and reload when a source changes.

### Hot reload of programs
A whole program can take new code without restarting: build.ed asks for it, and every rebuild while the program runs is loaded into it.
```edax
// build.ed
std::build::target game = g.add_executable(std::build::edax_target{ .name = "game", .root = "src/main.ed" });
g.hot_reload(game);
```
```
edaxc build                    # debug: build/debug/game (the runner) and build/debug/game.hot.so (the image)
./build/debug/game             # runs; edit a file and `edaxc build` again in another terminal:
hot reload: [game.hot.so] loaded, generation [1], [2741] functions replaced
```
- **What edaxc builds.** In a mode whose `hot_reload()` is true (`debug` and `development`; `release` returns false, see [Build Modes](../../build/build-modes.md)) the program's code (with the standard library's) goes into an **image**, `<name>.hot.so`, and `<name>` is a small **runner** whose `main` calls the image's. The image is written under another name and renamed, so a running program never sees half a file; the runner is only written when it changed. In `debug` the object cache works as in any debug build: an edit recompiles the units it changed (the launcher: 3-4 s from saving a file to the new code running); `development` builds the image as one module. `EDAX_HOT_RELOAD=off` in the environment builds programs as usual (and runs a hot-reloaded one without watching); `EDAX_HOT_RELOAD=on` builds every program for hot reload, also `edaxc build`/`run` of a single file.
- **What the program does.** The entry point starts `std::hot_reload` after the globals are initialized and before `main`. It checks the image's file four times a second; when a build replaced it, the new file is copied to `.edax/hot/<pid>-<n>-<name>.hot.so` next to it (the loader would return the loaded file for the same name) and loaded beside the old images, which stay loaded. Then:
  - **Functions:** each function of the image starts with a jump through its own slot. A new image's function of the same name and type (its signature, the attributes of its parameters, a lambda's captures) is stored into the slots of every older image, so calls from old code, through function pointers, through vtables of objects made before the reload and through closures made before it all run the new code. A function that is running keeps its old code until it returns (the main loop of `main`), but everything it calls is new.
  - **Variables:** global (`static`) and `thread_local` variables are reached through a cell. The new image's cells point at the first image's storage, so the program's state stays as it was: counters keep counting, the log keeps its sinks, a singleton stays the one object. A variable the new build adds starts with its compile-time value.
  - **Constants** whose address matters (type ids, vtables, named constants) are shared the same way when their value didn't change; string literals are each image's own.
- **When it restarts instead.** New code can't use old objects whose layout it doesn't know. When a struct, class or enum is laid out differently in the new build (a field added, removed, reordered or retyped), or a variable the program computes when it starts is new or changed, the runtime prints why and runs the program again in the same process (`std::process::command::replace()`: the same process id, terminal and arguments):
  ```
  hot reload: the layout of [GLT::launcher::state] changed: restarting
  ```
  A new image that can't be loaded (a missing symbol of a C library) is reported and ignored; the old code keeps running.
- **In the program.** Nothing is needed. `std::hot_reload::generation()` counts the reloads, for code that caches what old code computed (layouts, registered callbacks): compare it with the value seen last. `std::hot_reload::active()` says whether the program runs from an image and watches it.
  ```edax
  mut u32 seen = std::hot_reload::generation();
  while (running) {
      if (std::hot_reload::generation() != seen) {   // new code: rebuild what the old code cached
          seen = std::hot_reload::generation();
          layout = build_layout();
      }
      ...
  }
  ```
- **Limits.**
  - A lambda keeps its name when code around it moves, not when its own text changes: a closure made before the reload runs its old code if the lambda itself was edited (a lambda made after the reload is new code).
  - The new image's state starts where the old one's is; code that ran only at start (in `main` before the loop) doesn't run again.
  - Linux; the runner finds the image next to itself (`rpath $ORIGIN`). Old images are never unloaded (a reload costs the image's size in memory); the last four copies stay on disk for debuggers, older ones are deleted, and copies of processes that are gone are deleted when a program starts.
  - Each function call pays a load and a compare, each use of a global a load, each use of a thread-local a call: debug builds only.

### Requirements
- The target must have the `dynamic_libraries` capability (see [Edax as a Build System](../../build/build-system.md)); otherwise `load` is a compile error.
- `std::plugin<I>` is `std::sendable`, and `std::shareable` when `I` is (`interface asset_registry : std::shareable`): then several threads may call its non-`mut` methods at once, and every implementation in every plugin must be shareable. `std::c_library` is `std::sendable` only.
- Events between a program and its plugins go through a `std::event::router`: posters and inboxes are values, and the router keeps no plugin code (see [Events](../events/events.md)). Call `deliver()` before unloading a plugin.
- A plugin may declare singletons in its own files: they belong to its one entry object (a second `create` of the same loaded library is `already_created`), are destroyed when it is unloaded, and only the entry object's methods may use them; a singleton of the program's modules can't be compiled into a plugin; in a shared library that both link there is one, used by both (see [Singletons](../../language/memory/singletons.md), "State shared with plugins"). The program may keep its loaded plugins in a singleton too.

## Rationale
- **Hot reload without a program structure:** reloading plugins needs the program to be split along an interface and its state to be declared. Hot reload of programs keeps the program as it is: the price is paid in debug builds (a slot per function, a cell per variable), and what can't be patched safely, changed layouts, restarts the program instead of running new code on old objects.
- **Loading lives on the type that is loaded:** `std::plugin<I>::load` and `std::c_library::load` say *what* you get, not just "a library". A Edax plugin is checked against its interface when it's loaded, so a wrong plugin is an error value, not undefined behaviour.
- **Two run-time kinds:** C libraries need nothing from their authors and stay unchecked, so they're `unsafe` at every call. Edax plugins carry their interface's identity, so calls into them are safe and fully typed.
- **Unloading by destruction, protected by borrows:** an unloaded library is a classic source of crashes (a function pointer into freed code). Making everything taken from a library a view of it turns that into a compile error.
