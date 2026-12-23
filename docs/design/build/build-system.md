# Edax as a Build System

A project is built by **`build.ed`**, a Edax file at the project root. It describes targets (programs, libraries, plugins, tests), build modes, settings, dependencies and custom steps. It builds **Edax and C/C++** code, so a mixed code base needs no CMake.

## Rules

### How `build.ed` runs
- `edaxc` evaluates `build.ed` with its **compile-time interpreter** (see [Compile-Time Evaluation](../language/compile-time/compile-time.md)). It isn't compiled into a program and never runs as one.
- Everything in `build.ed` is declared in **`namespace build`**, and it defines exactly one function there:
  ```edax
  namespace build {
      compile_time void build(mut std::build::graph& g) { ... }
  }
  ```
  The function adds things to `g`. The result is a **build graph**, which `edaxc` then executes, in parallel and incrementally.
- The full language is available: variables, loops, `if`, `match`, helper functions, structs, list literals, `import`s of other build modules (see "Reuse" below).
- **The build script is deterministic.** Like all compile-time code it has no I/O of its own. Its only view of the outside world is through `g` and the reading functions of `std::filesystem` (below), and **every outside value it reads is recorded as an input**:

| Read through | Recorded as input |
|---|---|
| `g.glob("src/**/*.ed")` | The matching file list |
| `std::filesystem::exists`, `list`, `walk`, `read_text`, ... | The paths asked about and the folders listed |
| `g.option(setting, default, help)` | The option value from the command line |
| `g.env("VULKAN_SDK")` | The variable's value |
| `g.find_program("slangc")` | The program's path and hash |
| `g.host()`, `g.target_platform()` | Host and target platform (below) |

  If none of the recorded inputs changed, `edaxc` reuses the previous graph without evaluating `build.ed` again.

### Command line
```
edaxc build [--mode=<mode>] [--target=<platform>] [-D<option>=<value>] [-D?<option>=<value>] [<target>...]
edaxc run   [--mode=<mode>] <target> [-- <program args>]
edaxc test  [--mode=<mode>] [<test>...]
edaxc build --list            # targets, modes and options with their help text
edaxc build --compile-commands  # writes compile_commands.json for IDEs (clangd for the C/C++ parts)
edaxc expand <file> <name>    # prints a declaration with everything annotations generate (see Annotations)
edaxc simd-report <file> [<function>]   # how vector types and operations map to the target's instructions (see SIMD)
```
- `--root=DIR` names the project root (default: the current directory) and `--out-dir=DIR` the build directory (default: `<root>/build`).
- A mode that relaxes a rule prints its note first (see [Build Modes](build-modes.md)). `edaxc test` prints `PASS`/`FAIL` per test and fails when one fails.
- Without `build.ed`, `edaxc build main.ed` builds that one file as a program in `debug` mode.
- Build output goes to `build/<mode>/` (`build/<mode>/<platform>/` when cross-compiling), unless `build.ed` chooses other folders (see "Output folders" below). edaxc's own files go to the hidden `.edax/` inside the output folders: each target's (up-to-date stamps, C objects), and the build's log and timings with the program the build is for. Each folder shows only what was built and keeps its helper files with it.
- What a build prints (the checklist of targets, details, `build.log`, `--progress`, `--details`, `--stop-on-error`) is described in [Build output and diagnostics](build-output.md).

### Targets
| Method | Builds |
|---|---|
| `g.add_executable(std::build::edax_target{...})` | A Edax program: `.root` is its main `.ed` file, relative to the project root |
| `g.add_library(std::build::edax_target{...})` | A static Edax library (one or more modules) |
| `g.add_shared_library(std::build::edax_target{...})` | A shared Edax library, `lib<name>.so`, loaded when the programs that link it start; they find it wherever its output folder is (a relative rpath) (see [Dynamic Libraries and Plugins](../stdlib/system/dynamic-libraries.md)) |
| `g.add_plugin(std::build::edax_target{...})` | A shared library loaded by the program at run time (see [Dynamic Libraries and Plugins](../stdlib/system/dynamic-libraries.md)) |
| `g.add_c_library(std::build::c_target{...})` | A static C or C++ library |
| `g.add_shared_library(std::build::c_target{...})` | A shared C or C++ library, `lib<name>.so`: the programs that link it find it the same way |
| `g.add_test(std::build::edax_target{...})` | A test program, run by `edaxc test`: its `main`, or each of its `@std::test` functions |

Each method returns a **target handle** (`std::build::target`), a small copy type used to connect targets:
```edax
std::build::target core = g.add_library(std::build::edax_target{ .name = "core", .root = "core/core.ed" });
std::build::target app  = g.add_executable(std::build::edax_target{ .name = "app", .root = "app/main.ed" });
g.link(app, core);              // app imports core's modules and links it
```

C and C++ targets:
```edax
std::build::target vma = g.add_c_library(std::build::c_target{
    .name     = "vma",
    .language = std::build::language::cpp,
    .standard = std::build::cpp_standard::cpp20,
});
g.add_sources(vma, g.glob("vendor/VulkanMemoryAllocator/src/*.cpp"));
g.add_include_dirs(vma, ["vendor/VulkanMemoryAllocator/include"], std::build::visibility::shared);
g.define(vma, "VMA_STATIC_VULKAN_FUNCTIONS", "0");
```
- `visibility::shared` means "applies to the target and to everything that links it", like CMake's `PUBLIC`; `visibility::own` keeps it to the target (`PRIVATE`); `visibility::users` applies only to what links it (`INTERFACE`). (`public`/`private` are keywords, so the alternatives have other names.)
- `.whole = true` links every object file of a static library into what links it, also one that nothing refers to: code that registers itself as it is loaded (`__attribute__((constructor))`, a C++ static initializer), which a linker would otherwise leave out (`--whole-archive`).
- Methods that take several values take a list: a list literal (see [Built-in Types and Conversions](../language/basics/types.md)) or what `g.glob` returns.
- **Edax calling C and C++:** `g.import_c_headers` turns C headers into a Edax header, and `g.wrap_cpp` makes C++ classes usable from Edax through generated C wrappers (see [C and C++ Interop](../language/interop/c-interop.md)).

### Target platforms
`g.target_platform()` returns a `std::build::platform`: the triple (`x86_64-linux-gnu`, `thumbv7em-none-eabihf`) and its **capabilities**:

| Capability | Meaning |
|---|---|
| `std::build::capability::os` | An operating system is present |
| `threads` | `std::thread`, the thread pool and blocking synchronization work |
| `heap` | The global allocator exists |
| `files` | `std::file` and `std::filesystem` work |
| `dynamic_libraries` | Shared libraries and plugins can be loaded |
| `simd` | The CPU has vector registers (otherwise vector types are computed lane by lane, see [SIMD](../language/simd/simd.md)) |

- The platform also has a **CPU level**: `std::build::cpu::x86_64_v2`, `x86_64_v3`, `x86_64_v4`, `armv8`, `armv9`, ..., set with `edaxc build --cpu=<level>` or in the target description. It decides which instructions vector code may use; `std::build::target_has_cpu_feature(std::build::cpu_feature::avx2)` tests a single feature at compile time.
- Code asks with the `compile_time` function `std::build::target_has(std::build::capability::threads)`.
- Standard-library functions that need a capability say so with an entry check, so using `std::thread::spawn` on a target without threads is a compile error at the call, with the library's message (see [Checks](../language/errors/checks.md)).
- A user target description (a struct passed to `edaxc --target=<file>`) can declare a custom bare-metal platform and its capabilities.

### Modes, settings and options
```edax
namespace build {
    open class profile : std::build::mode::release_with_debug_info { ... }    // see Build Modes

    // Enable the Vulkan validation layers.
    compile_time std::build::setting<bool> vulkan_validation = default;

    compile_time void build(mut std::build::graph& g) {
        g.add_mode(profile);
        bool validation = g.option(vulkan_validation, std::build::mode_is(std::build::mode::debug),
                                   "Enable the Vulkan validation layers");
        g.set(app, vulkan_validation, validation);            // visible to app's code
        g.set_mode(vma, std::build::mode::release);           // always optimize this dependency
    }
}
```
- Build modes are described in [Build Modes](build-modes.md).
- **A setting is a declared name**, a `compile_time std::build::setting<T>` constant. `T` is `bool`, an integer type, `std::static_str` or a simple enum. A misspelled setting is an unknown name on both sides, the build script and the code.
- **Options** make a setting configurable on the command line: `g.option(vulkan_validation, default, help)` reads `-Dvulkan_validation=true` (the setting's name, without its namespace) and returns the value. An option the `build.ed` doesn't have is an error; `-D?name=value` gives it only to a `build.ed` that has it and is ignored otherwise (a tool building projects of several versions: an editor passing `-D?engine=...`).
- **Code reads a setting** with its `compile_time` methods:
  ```edax
  // in app's code
  compile_time bool validation = build::vulkan_validation.value();
  ```
  `value()` is a compile error when the build didn't `set` the setting for this target, so there are no silently missing `#define`s.
- **Per-file optimization:** `g.optimize_files(t, "engine/math/**/*.ed", std::build::optimization::speed)` optimizes the files of `t` that match (relative to the project root, or a package's root, so imported modules match too) at that level, whatever the mode. A function belongs to the file its body is in: `**/*.ed` reaches the functions a header declares, and a header only needs to match for the bodies written in it (templates, methods written in the class). A debug build stays playable; one file can be kept at `none` in a release build (see [Performance](../language/performance/performance.md)). A pattern that starts with `<std>/` names the standard library's files instead (`g.optimize_files(t, "<std>/graphics/**", std::build::optimization::size)`), overriding the mode's `std_optimization()` for them.
- **Target CPU:** `g.target_cpu(t, std::build::cpu::x86_64_v3)` checks and compiles the Edax code of `t` for a CPU level instead of the platform's baseline: `std::build::target_has_cpu_feature` answers for that level, and the program needs such a CPU to run. A level of another architecture is an error when `t` is built.
- **Hot reload:** `g.hot_reload(t)` builds the program `t` as a runner and an image, `<name>.hot.so`, in the modes whose `hot_reload()` is true (`debug`, `development`); the running program loads each rebuild of the image (see [Dynamic Libraries](../stdlib/system/dynamic-libraries.md), "Hot reload of programs"). Only a program (`add_executable`) can ask for it.
- **Per-file values:** `g.set_for_files(t, "net/*.ed", setting, value)` passes a value to the files of `t` matching a glob (relative to the directory of the target's root file; a glob that matches nothing is an error). `setting.value_at(where)`, where `where` is a `std::call_site`, gives the file's value, else the target's, else `std::none`.
- Settings may be declared in any module both sides import; the standard library declares its own (e.g. the logger's levels, see [Logging](../stdlib/logging/logging.md)).

### Output folders
Where each target's file goes is the project's choice:
```edax
g.output_dir("{build}/{name}/{mode}");            // every target: build/launcher/debug, build/engine/debug, ...
g.output_dir(terrain, "../bin/{mode}/plugins");   // one target differs: next to the project folder
```
- The folder is relative to the project's folder (the one with `build.ed`), wherever edaxc is started from; `..` and absolute paths are allowed. Without `g.output_dir` it is `{build}/{mode}` (`{build}/{mode}/<--target>` when cross-compiling).
- Placeholders: `{build}` (the build directory: `<project>/build`, or `--out-dir`), `{name}` (the target), `{project}` (the project's folder name), `{mode}` (the mode it is built in), `{kind}` (`program`, `test`, `library`, `plugin`, `c_library`), `{platform}` (the target triple), `{os}` (`linux`, `windows`, `macos`, `none`), `{arch}` (the triple's CPU: `x86_64`, `aarch64`, ...), `{cpu}` (the CPU level, `g.target_cpu`'s if set). Any other `{...}` is an error in `build.ed`.
- A program is `<name>`, a plugin `<name>.so`, a shared library `lib<name>.so`. Two targets that would write the same file are an error.
- **edaxc doesn't decide where a program looks for plugins.** A plugin is an output like any other; the program loads it from whatever path it chooses (`std::plugin<I>::load(path)`), from its own folder, a config file or the command line.
- Shared libraries are linked with an rpath relative to the file that loads them (`$ORIGIN/../../engine/debug`), so the build folder can be moved or packed as a whole.
- The build's log and timings are in the `.edax/` of the program the build is for (the last program built, so the launcher rather than what it depends on; without a program, the first output). `g.output(std::build::output{ .log_dir = "..." })` chooses another folder.
- `--bin-dir=DIR` puts every output in one folder, whatever `build.ed` says.

- **Run-time files next to a program:** `g.add_copy(std::build::copy_spec{ .from = "asset", .next_to = editor, .to = "editor", .exclude = ["*.psd"] })` copies the files of a folder of the project into a folder next to the target's output (`<output folder>/editor/...`; `.to` empty keeps the folder's name). The target is built after the copy, and the files are copied again when one changes. `.exclude` takes the same patterns as an archive's (`*` within a name, `**` across folders).

### Reading files and folders
`build.ed` reads files and folders with `std::filesystem`, the same functions a program uses:
```edax
std::filesystem::relative_path plugins = std::filesystem::path::relative("plugins");
for (std::filesystem::walk_entry<std::filesystem::relative_path> e : std::filesystem::walk(plugins, std::filesystem::walk_options{ .max_depth = 0 }).expect("plugins")) {
    if (e.is_directory() && std::filesystem::exists(e.path / "build.ed")) {
        std::build::project p = g.dependency(std::build::local{ .path = e.path.as_str() });
        g.depends_on(engine, g.target_of(p, e.name()));
    }
}
```
- What runs: `exists`, `is_file`, `is_directory`, `is_link`, `info`, `list`, `walk`, `walk_all`, `read_text`, `read_bytes`; the methods of `path` (`parent`, `file_name`, `stem`, `extension`, `with_extension`, `normalized`, `as_str`, ...), `/`, and the methods of the entries they return. Text that was read can be used with `as_str`, `length`, `is_empty`, `slice`, `find`, `contains`, `starts_with` and `ends_with`.
- **Relative paths start in the project's folder** (the one with `build.ed`), like `g.glob` and `g.output_dir`, wherever `edaxc` was started. Absolute paths are read as they are. Mount tables don't apply.
- `walk` gives its entries to a `for` loop; build.ed has no streams, so `next()` and `skip_children()` don't run there.
- **Reading only:** `write_text`, `write_bytes`, `create_directories`, `rename` and `remove` are an error in `build.ed`. A file the build makes is the output of a step (below), so it is declared and verified.
- Text computed in `build.ed` (`e.path.as_str()`, an entry's `name()`, a file's contents) can be passed where `std::build` takes a `std::static_str`: at compile time all text lives as long as the build.

### Building other projects first
A target can need another target at run time without linking it, for example a launcher and the plugins it loads, also from another project:
```edax
std::build::project tools = g.dependency(std::build::local{ .path = "plugins/terrain" });
std::build::target  terrain = g.target_of(tools, "terrain");   // runs plugins/terrain/build.ed
g.depends_on(launcher, terrain);                               // built before the launcher, not linked
g.output_dir(terrain, "{build}/launcher/{mode}/plugins");      // optional: where the launcher looks
```
- `g.depends_on(t, first)` builds `first` whenever `t` is built (also with `edaxc run t`), and before it. When `first` fails, `t` isn't built (`not built: needs ...`). A cycle is an error.
- A dependency's targets keep the output folders of its own `build.ed` (relative to its own folder; `{build}` is this build's directory) unless this `build.ed` sets one with `g.output_dir`.
- A dependency's `build.ed` doesn't see this build's `-D` options. Its own options (`g.option`) are given where it is named, as `-D` would give them to a build of its own: `g.dependency(std::build::local{ .path = "../edax/packages/jolt" }, [("jolt_double_precision", "true")])`. A name its `build.ed` doesn't read is an error (`the build.ed of '...' has no option '...'`). A project is evaluated once per build, so the first `build.ed` that names it decides its options.
- Settings of single targets: this `build.ed` passes values on with `g.set(g.target_of(...), name, value)`, which applies to that target as if its own `build.ed` had set it (how `std::trace::read_options(mut g).apply(mut g, plugin)` turns tracing off in the plugins a program builds).
- `edaxc build` without target names also builds the programs and plugins this `build.ed` names with `g.target_of`. A `build.ed` above several projects can build them all:
  ```edax
  std::build::project core     = g.dependency(std::build::local{ .path = "core" });
  std::build::project launcher = g.dependency(std::build::local{ .path = "launcher" });
  g.depends_on(g.target_of(launcher, "launcher"), g.target_of(core, "engine"));
  ```
- **A dependency's `build.ed` works as it does on its own:** its steps run in its own folder (relative arguments, inputs and outputs start there), and its packages and its own dependencies are fetched and built with this build. Their targets link where its `build.ed` says. The versions of its packages are locked in this build's `build.lock`.
- `edaxc build --root=core` builds one project from another folder.
- `edaxc build` in the dependency's own folder still builds it on its own.

### Module roots
Module names are folders and files (see [Headers, Sources and Modules](../language/organization/modules.md)). A target says where its names start, and which other folders it reads modules from, each under a name of its own:
```edax
// core/build.ed
std::build::target engine = g.add_executable(std::build::edax_target{
    .name = "engine", .root = "src/entry_point.ed", .modules = "src" });   // import util::log; is src/util/log.edh
g.export_modules(engine, "engine", "src");                                // other projects import it as engine::...

// plugins/renderer/build.ed
std::build::project core = g.dependency(std::build::local{ .path = "../../core" });
std::build::target renderer = g.add_plugin(std::build::edax_target{
    .name = "renderer", .root = "src/plugin.ed", .modules = "src" });
g.import_modules(renderer, core, "engine");          // import engine::plugin_system::i_plugin;
g.mount(renderer, "shaders", "../../shared/shader_types");   // a plain folder: import shaders::material;
```
- **`.modules`** is the folder the target's own names start in, relative to the project; "" (the default) is the project's folder.
- **The first word of an import picks the folder.** A word that names a mount reads from the mounted folder; any other import reads from `.modules`. There is no search path: a name means one file, and adding a mount never changes what an existing import finds. `std` is the standard library's root.
- **A mount's name can't also be a folder (or module) of the target's own root:** `import engine::x` would mean two files, so that's an error that names both.
- **`g.export_modules(t, name, folder)`** says what other projects get when they import this project's modules as `name`: `folder`, relative to the project. Exporting only an API folder (`"src/api"`) keeps the rest out of other projects' imports.
- **`g.import_modules(t, project, name)`** mounts what `project` (a `g.dependency`) exports as `name`. The exported files keep their own project's names among themselves: the engine's files import `util::util` from the engine's `src`, while the plugin's `util::util` is its own.
- **`g.mount(t, name, folder)`** mounts a plain folder of the project (shared code, generated files). Its files import each other with the mount's name (`shaders::common`), like the target's own files do.
- **A file is one module whatever it's called:** the engine names a file `plugin_system::i_plugin` and a plugin names the same file `engine::plugin_system::i_plugin`; it is one module, with the same types.
- **Projects may import each other's modules:** the engine can build its plugins first (`g.depends_on`) while the plugins import the engine's modules. Each project's `build.ed` is read once.
- **Imported modules are compiled into the target that imports them** (like the standard library into each plugin). Interfaces, structs and templates (a plugin API) are what imports are for; state that has to be shared at run time belongs in a shared library that both link.
- **A library around C code:** when the exported files import a C module of their own project (a C target with `g.import_c_headers`, linked by the project's library), the importing target links that library (`g.link(t, g.target_of(project, "name"))`) and the files find their C module as they do at home. This is how `packages/jolt` is used: `g.import_modules(game, jolt, "jolt")` for the Edax API and `g.link(game, g.target_of(jolt, "jolt"))` for Jolt's code.
- **A file on its own** (`edaxc check file.ed`, the editor's completion and go to definition) gets the module roots of the target in the nearest `build.ed` whose `.modules` folder holds it. `--modules=DIR` and `--mount=NAME=DIR` give them by hand.
- Errors name the folder and where the mount was declared: "cannot find module 'engine::util::nope': looked for ../../core/src/util/nope.edh; 'engine' is the folder ../../core/src (g.import_modules in build.ed, exported by ../../core/build.ed)".

### Names from `build.ed`
- `build.ed` declares everything in `namespace build`, and **every target of the project imports it automatically**. Code names its declarations like any other: `build::profile` in a mode list (`run_time(build::profile) check`), `build::vulkan_validation.value()` for a setting, and types the build defines for shared use.
- `build.ed` itself can't declare global names; `namespace build` is reserved for it.

### Custom steps: tools and generated files
A step runs a program with **declared** inputs and outputs. The program is either a target of the same build (a Edax tool) or an external program:
```edax
std::build::program slangc = g.find_program("slangc");
for (std::build::path shader : g.glob("shaders/*.slang")) {
    std::build::path spirv = g.output_path(shader.with_extension("spv"));
    std::build::step s = g.add_step(std::build::step_spec{ .name = "compile shader", .program = slangc });
    g.add_arguments(s, [shader.text, "-o", spirv.text]);
    g.add_inputs(s, [shader]);
    g.add_outputs(s, [spirv]);
    g.depends_on(app, s);
}
```
- A step only runs when an input changed (or its outputs are missing).
- **Steps are verified after they run:** every declared output must exist, and a step that created or changed any other file in the project or the build directory fails the build, with the list of undeclared files. This keeps incremental builds correct without an OS sandbox.
- Steps run in parallel whenever the graph allows it.
- `g.output_path(file)` is `<build dir>/gen/<file>`. **`std::embed` finds a generated file by its source's path:** a file that isn't where the embedding source file points is looked for at the same place inside the build's generated files, so `std::embed("../shaders/mesh.vert.spv")` finds what a step made from `shaders/mesh.vert`.
- `g.has_program(name)` says whether a program is installed (to choose between tools); `path.with_suffix(".spv")` adds to a path.

### Shaders
Shaders that don't change while the program runs can be compiled by the build; those that do (hot reload, variants, mods) are compiled by the program itself with [`std::graphics::shaders`](../stdlib/graphics/shaders.md). `std::build::shaders` compiles shaders to SPIR-V as steps (the step above, written once):
```edax
std::build::shaders::compile_all(mut g, app, "shaders/*.vert");
std::build::shaders::compile(mut g, app, "shaders/sky.slang", std::build::shaders::options{ .entry = "main", .stage = "fragment" });
```
- GLSL goes through `glslangValidator` (or `glslc` when only it is installed), with the stage from the extension (`.vert`, `.frag`, `.comp`, `.mesh`, `.task`, `.rgen`, ...); Slang through `slangc`. `options` chooses the compiler, the Vulkan version (`"vulkan1.3"`), Slang's entry and stage, and debug information.
- The output is `<build dir>/gen/<source>.spv`; the program embeds it by its source's path (above) and can check it against its structs at compile time with [`std::graphics::spirv`](../stdlib/graphics/spirv.md).
- Files a shader `#include`s aren't inputs of its step yet: touch the shader after changing one.
- A plugin's own build.ed compiles its own shaders: its steps run in its folder (see "Building other projects first").

### Packages
Outside code (Edax, C and C++ libraries, including CMake projects) comes in as **packages**: where it comes from, where it goes in the tree, and which targets link it:
```edax
std::build::package glfw = g.package(std::build::package_spec{
    .source = std::build::git{ .url = "https://github.com/glfw/glfw", .tag = "3.4" },
    .path   = "vendor/glfw",
});
g.link(app, glfw.target("glfw"));
```
Fetching, version locking (`build.lock`), CMake projects and the converter are described in [Packages](packages.md).

### Reuse
Build logic can live in ordinary modules and be imported:
```edax
// build.ed
import build_support::vulkan;          // build_support/vulkan.ed

namespace build {
    compile_time void build(mut std::build::graph& g) {
        std::build::target vulkan = build_support::vulkan::add(mut g);
        ...
    }
}
```
Imported modules follow the same rules: `compile_time` only, with the outside world reachable only through `g`.

## Example: an engine with C++ dependencies and shaders
```edax
// build.ed
import std::build;

namespace build {
    open class profile : std::build::mode::release_with_debug_info {
        compile_time bool link_time_optimization() override { return true; }
    }

    // Enable the Vulkan validation layers.
    compile_time std::build::setting<bool> vulkan_validation = default;

    compile_time void build(mut std::build::graph& g) {
        g.add_mode(profile);

        bool validation = g.option(vulkan_validation,
            std::build::mode_is(std::build::mode::debug),
            "Enable the Vulkan validation layers");

        // --- C/C++ dependencies -----------------------------------------
        std::build::target imgui = g.add_c_library(std::build::c_target{
            .name = "imgui",
            .language = std::build::language::cpp,
            .standard = std::build::cpp_standard::cpp20,
        });
        g.add_sources(imgui, g.glob("vendor/imgui/*.cpp"));
        g.add_include_dirs(imgui, ["vendor/imgui"], std::build::visibility::shared);
        g.set_mode(imgui, std::build::mode::release);

        std::build::target vulkan = g.add_system_library(std::build::system_library{
            .name = "vulkan",
            .root = g.env("VULKAN_SDK"),
        });

        // --- Edax code --------------------------------------------------
        std::build::target core = g.add_library(std::build::edax_target{ .name = "core", .root = "core/core.ed" });

        std::build::target renderer = g.add_library(std::build::edax_target{ .name = "renderer", .root = "renderer/renderer.ed" });
        g.link(renderer, core);
        g.link(renderer, imgui);
        g.link(renderer, vulkan);
        g.set(renderer, vulkan_validation, validation);

        std::build::target app = g.add_executable(std::build::edax_target{ .name = "engine", .root = "app/main.ed" });
        g.link(app, renderer);

        // --- Generated files --------------------------------------------
        std::build::program slangc = g.find_program("slangc");
        for (std::build::path shader : g.glob("shaders/*.slang")) {
            std::build::path spirv = g.output_path(shader.with_extension("spv"));
            std::build::step s = g.add_step(std::build::step_spec{ .name = "slang", .program = slangc });
            g.add_arguments(s, [shader.text, "-o", spirv.text]);
            g.add_inputs(s, [shader]);
            g.add_outputs(s, [spirv]);
            g.depends_on(app, s);
        }

        // --- Tests ------------------------------------------------------
        for (std::build::path test : g.glob("tests/*.ed")) {
            std::build::target t = g.add_test(std::build::edax_target{ .name = test.stem(), .root = test.text });
            g.link(t, core);
        }
    }
}
```
```
edaxc build                         # debug, validation on
edaxc build --mode=profile          # profile, validation off
edaxc run engine -Dvulkan_validation=true --mode=release
edaxc test
```

## Rationale
- **One language:** build logic uses the same syntax, types and error messages as the code it builds. There is no second language like CMake's to learn.
- **Evaluated at compile time:** the build script can't do I/O except through recorded inputs, so builds are reproducible and the graph can be cached reliably. Anything that needs real I/O (code generators, shader compilers) is a step with declared inputs and outputs, which keeps incremental builds correct.
- **A graph, not a script that does the building:** evaluating `build.ed` only *describes* the work. `edaxc` decides the order, the parallelism and what is up to date.
- **`namespace build`, imported everywhere:** build declarations follow the normal namespace rules, so code reaches them by an ordinary name and nothing is implicit about where they live.
- **Settings are declared names:** like diagnostic ids, a typo is an unknown name on both sides instead of a string that never matches.
- **Verify steps instead of sandboxing them:** a check after each step is portable and catches every undeclared write; an OS sandbox would be platform-specific.
- **Capabilities instead of separate libraries:** one standard library for every target; what a target can't do is a compile error at the call, in the library's words.
- **Pinned packages and `build.lock`:** a build from the same commit always uses the same package sources (see [Packages](packages.md)).
- **Settings instead of `#define`s:** values from the build reach the code as typed `compile_time` constants, and a missing one is an error instead of an empty macro.
