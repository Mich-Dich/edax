# Shaders at run time: `std::graphics::shaders`

A shader goes through two compilers. Its **source** (GLSL, HLSL) becomes **SPIR-V**, and the driver turns SPIR-V into the GPU's own code when a pipeline is made. The second step always happens on the player's machine, for their GPU (`std::graphics::vulkan`'s `pipeline_cache` keeps its results between runs). `std::graphics::shaders` does the first step while the program runs, which is what an engine needs for:

- **hot reload** while developing: edit a shader, see it in the running game;
- **variants** made while running (feature macros, material permutations, quality settings);
- **mods and user content** that bring their own shaders;
- **shipping sources** instead of SPIR-V.

The same SPIR-V can also be made by the build (`std::build::shaders`, see [Edax as a Build System](../../build/build-system.md)) for what doesn't change; both give a [`std::graphics::spirv::module`](spirv.md) to check and to make a pipeline from.

```edax
namespace shaders = std::graphics::shaders;

mut shaders::compiler c = shaders::compiler::make()?;          // loads libshaderc
c.add_include_dir(std::filesystem::path::relative("shaders/include"));
c.define("MAX_LIGHTS", "64");

std::graphics::spirv::module vs = c.compile_file(std::filesystem::path::relative("shaders/mesh.vert"), shaders::options{})?;
vs.verify_vertex_input<vertex, instance>()?;                     // against the program's structs
vk::shader<vk13> module = vk::shader<vk13>::make(gpu, vs.bytes())?;
```

## Rules

### The compiler
- `compiler::make()` loads libshaderc (the shaderc library of the Vulkan SDK and of Linux distributions, glslang inside) and makes a compiler. A program that never calls it doesn't need the library installed; when it is missing, `make` returns an error saying so.
- One compiler per thread that compiles at the same time; it can be sent to another thread.
- `define(name, value)` adds `#define name value` to every compile; `add_include_dir(dir)` adds a folder for `#include`.

### Compiling
- `compile(source, name, options)` compiles text; `name` is the file name in messages and the folder `"..."` includes start from. `compile_file(path, options)` reads the file first and takes the stage from its extension (`.vert`, `.frag`, `.comp`, `.geom`, `.tesc`, `.tese`, `.task`, `.mesh`, `.rgen`, `.rahit`, `.rchit`, `.rmiss`, `.rint`, `.rcall`; `stage_of("vert")` answers for an extension).
- `options`: `stage` (`from_source` reads `#pragma shader_stage(...)`), `language` (`glsl` or `hlsl`), `entry` (HLSL's entry function), `optimization` (`none`, `size`, `speed`), `debug_info` (for RenderDoc and Nsight), `vulkan_minor` (the Vulkan version the SPIR-V is for, 1.0 to 1.3).
- The result is a [`spirv::module`](spirv.md): the SPIR-V (`bytes()`) and its reflection, with `verify_vertex_input`, `verify_block` and `verify_push_constants` to check it against the program's structs before a pipeline is made from it.
- An error is the compiler's messages, with file and line: `shaders/mesh.vert:12: error: 'nope' : undeclared identifier`. `warnings()` has the last compile's warnings.

### Files
- Sources and includes are read through the **file table of the file that calls** `compile` or `compile_file` (see [Filesystem](../io/filesystem.md)): from the project's folders while developing, from an archive or a mod's folder in a shipped game, without changing the code.
- `#include "file"` looks next to the including file first, then in the include folders in the order they were added; `#include <file>` only in the include folders.

### Hot reload
With a [watcher](../io/filesystem.md) on the shader folder, a changed file is compiled again and checked; the old pipeline stays when either fails:
```edax
mut std::filesystem::watcher changes = std::filesystem::watch(std::filesystem::path::relative("shaders"))?;
// every frame:
for (std::filesystem::path file : changes.changes()) {
    if (shaders::stage_of(file.extension()).is_none()) {
        continue;
    }
    match (c.compile_file(file, shaders::options{})) {
        std::ok(module) => rebuild_pipeline(file, module),
        std::error(e) => std::log::error(f"{e}"),
    }
}
```

## Rationale
- **libshaderc, loaded when asked for:** it compiles GLSL and HLSL with one small C API, ships with the Vulkan SDK and every Linux distribution, and is what most engines use for this. Loading it at run time keeps it out of programs that don't compile shaders, and lets a shipped game leave it out.
- **The file table for sources and includes:** a game reads its shaders where it reads everything else, so the same code works on loose files and in a packed archive.
- **A module, not bytes:** what was compiled while the program runs can't be checked at compile time; the module carries the reflection, so the checks of [`std::graphics::spirv`](spirv.md) run before the GPU sees the shader.
- **Slang** (`slangc` in the build step) has its own C++ API; a run-time binding is planned.
