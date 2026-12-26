# Edax

[![CI](https://github.com/Mich-Dich/edax/actions/workflows/ci.yml/badge.svg)](https://github.com/Mich-Dich/edax/actions/workflows/ci.yml)

**Edax** (Latin for "devouring") is a systems programming language that looks like C++ on purpose, but is explicitly simpler, safer and more consistent: immutable by default, no uninitialized values, checked arithmetic, ownership and borrow checks, data races as compile errors, errors as values, and compile-time code instead of macros. `edaxc` compiles it to native code through LLVM.

```edax
import std;

enum sum_error : u8 {
    not_a_number(std::str),
    too_large,
}

// Errors are values: the signature says this can fail.
std::result<u32, sum_error> sum(std::span<std::str> words) {
    mut u32 total = 0;
    for (std::str w : words) {
        u32 n = w.parse<u32>().or_error(sum_error::not_a_number(w))?;   // `?` hands the error up
        total = std::checked_add(total, n).or_error(sum_error::too_large)?;
    }
    return std::ok(total);
}

i32 main() {
    mut std::darray<std::str> words = std::darray<std::str>::from(["12", "30"]);
    words.push("7");
    match (sum(words.as_span())) {
        std::ok(n) => std::println(f"sum = {n}"),
        std::error(sum_error::not_a_number(w)) => std::println(f"'{w}' is not a number"),
        std::error(sum_error::too_large) => std::println("too large"),
    }
    return 0;
}
```

```console
$ edaxc run sum.ed
sum = 49
```

## Where to go

| You want to | Read |
|---|---|
| Install edaxc and write a first program or project | [Wiki: Getting started](https://github.com/Mich-Dich/edax/wiki/Getting-Started) |
| Learn the language coming from C++ | [The course](course/README.md) (13 language lessons, 16 on the standard library and 5 on writing a game for the Gluttony engine, with a checker) |
| Look up how something works and why | [Language design](docs/design/README.md), the reference: one page per topic, with rules, examples and rationale |
| Find the right part of the standard library | [Standard library map](docs/design/stdlib/README.md) |
| Copy a working program | [`example/`](example/README.md) |
| Add physics to a project (Jolt) | [`packages/jolt/`](packages/jolt/README.md) |
| Set up the editor and debugger | [VS Code extension](editors/vscode/README.md) |
| Recipes, FAQ, troubleshooting, roadmap | [The wiki](https://github.com/Mich-Dich/edax/wiki) |

`docs/design/` is the single source of truth for the language and the library. The wiki doesn't copy it: it holds what isn't design (setup, tooling, recipes, FAQ, status) and links into `docs/design/` for the rules.

## Status

**v0.8.0**, Linux only (x86-64, AArch64, RISC-V 64; windowing on X11). Windows is planned, macOS is not. Everything in `docs/design/` is implemented unless its page marks it **Planned**; [`docs/compiler/spec-34-status.md`](docs/compiler/spec-34-status.md) lists what's still open.

### The language

- **Safe by default:** overflow, out-of-bounds access and bad shifts panic; unsafe operations live in a visible `unsafe { }` block; ownership, moves and second-class references checked at compile time; the compiler derives `std::sendable` / `std::shareable`, so **data races are compile errors**.
- **Types:** structs, classes with destructors, inheritance (`open`, `virtual`/`override`), interfaces with default methods, enums with payloads and `match`, tuples, list literals, `distinct type`, singletons, integers up to 128 bits, 8-bit floats, SIMD vector types (`f32x8`, masks, blocks).
- **Generic and compile-time code:** templates with constraints, default arguments and parameter packs; `compile_time` functions, parameters and values; `if`/`for compile_time`; reflection (`std::meta`); registries; annotations that generate members or wrap bodies; checks (custom compile errors and warnings with ids).
- **Functions:** lambdas with named captures, `std::function`, `std::inline_function`, `std::fn_ptr`, `implicit` parameters, `std::call_site`.
- **Interop:** raw pointers, `extern(std::build::language::c)`, C headers turned into modules, C++ classes wrapped through generated C wrappers.
- **Performance:** the safety rules double as optimizer facts (no aliasing `mut` references, no exceptions); `edaxc explain-checks` shows which run-time checks the optimizer removes; `edaxc simd-report` shows what vector code becomes; SIMD multiversioning; `must_vectorize`.

### The standard library

Written in Edax on the `std::raw` intrinsics, and built for speed (within ~1.3x of the fastest C++ container on every [benchmark](bench/README.md), ahead on several):

| Area | What's there |
|---|---|
| Core | `option`/`result`, checked and saturating arithmetic, bits, hashing, versions, formatting and f-strings, `string`/`str` |
| Containers | `darray`, `array`, `span`, `bitset`, SwissTable `hash_map`, B-tree `tree_map`, sorts |
| Memory | `unique_ptr`/`shared_ptr`/`weak_ptr`, allocators and arenas, a global allocator from `build.ed` |
| Concurrency | threads, atomics, `mutex`, `rw_mutex`, conditions, channels, a work-stealing `thread_pool`, `std::parallel` |
| System | files, `std::filesystem` (paths, mount tables / VFS, archives, walks, watching), `std::env`, command-line arguments, time and time zones, logging, crash handling, processes, dynamic libraries, plugins with hot reload |
| Engine | `std::ecs` (worlds, components, queries, systems), events (bus and router), `std::math` (vectors, matrices, quaternions, geometry, colours, OKLCH, easing, noise), images (PNG, QOI, JPEG), TrueType fonts |
| Windowing and graphics | `std::windowing` (several windows, input layers, key bindings, OpenGL share groups, Vulkan surfaces); `std::graphics` with OpenGL and Vulkan generated from the Khronos registries (a call the program's API version doesn't have is a compile error) |
| Vulkan helpers | `std::graphics::vulkan`: device and queues with timeline submits, a VMA-style memory allocator (TLSF, budgets), buffers, images, samplers, uploads, frames in flight, swapchain, bindless descriptors, pipelines and a pipeline cache, debug names and labels |
| Render graph | `std::graphics::graph`: passes declare what they use; the graph culls, orders, places transient memory, inserts barriers per subresource, reuses plans; a Vulkan backend with GPU timings (`example/render_graph/`) |
| UI | `std::ui`: an immediate-mode UI with themes, docking, plots, UIs from types, a node editor and the studio look |
| Build | `std::build`: the API of `build.ed` |

### Packages

Libraries outside the standard library, for any project (`g.dependency` + `g.import_modules` + `g.link`):

| Package | What's there |
|---|---|
| [`packages/jolt`](packages/jolt/README.md) | Rigid body physics on [Jolt Physics](https://github.com/jrouwe/JoltPhysics): shapes (primitives, convex hulls, meshes, height fields, compounds), layers and collision groups, bodies, contacts read after each step, ray / shape casts and overlaps, joints, a character controller, soft bodies, vehicles, ragdolls, saving and restoring the state, debug drawing, stepping on the game's thread pool |

### Tools

- **`edaxc`**: `build`, `run`, `test`, `check`, `emit-llvm`, `explain`, `insights`, `expand`, `explain-checks`, `simd-report`, `package`, `pack`, `registry`, `fix`, and `complete`/`definition` for editors. `edaxc --help` lists them all. `edaxc fix --shorten-names <file>` adds a `namespace x = a::b;` alias for a long namespace written out three or more times and shortens its uses.
- **`build.ed` projects:** a build script written in Edax. Targets (Edax programs, libraries, plugins and tests, C/C++ libraries, system libraries), build modes as classes, settings and options, custom steps that are verified after they run, module roots (`.modules`, `g.mount`, `g.export_modules`, `g.import_modules`) for projects that share code, and packages (git, archives, local folders, CMake projects) pinned in `build.lock`.
- **VS Code** ([`editors/vscode`](editors/vscode/README.md)): highlighting, suggestions, go to definition, code insights, F5 builds and debugs with LLDB and formatters for the std types.

## Building

Requires:

- CMake ≥ 3.25 and Ninja (recommended) or Make
- Clang 18+ or GCC 14+, with `-std=c++2c` support
- LLVM 18, 19, 20 or 21 development files (e.g. `llvm-20-dev`, plus `libzstd-dev` for its CMake exports). CMake takes the first of 18, 20, 21, 19 it finds; `-DEDAX_LLVM_VERSION=21` or `-DLLVM_DIR=...` picks one
- Python 3.10+ (tests and the course checker)
- To link Edax programs: `cc` (GCC or Clang), or set `EDAX_CC` / `--cc=`
- Optional, for the graphics examples and tests: an X server, `libvulkan1` and a Vulkan driver (`mesa-vulkan-drivers` gives lavapipe), `vulkan-validationlayers`

```bash
cmake -S . -B build -G Ninja && cmake --build build -j10      # -> build/compiler/edaxc
cmake --install build --prefix ~/.local                       # optional: edaxc on PATH
```

The install puts `edaxc` in `<prefix>/bin` and the standard library's source (for debuggers and go to definition; the library itself is compiled into `edaxc`) plus the LLDB formatters in `<prefix>/share/edax`. Run it again after each build; `xargs rm < build/install_manifest.txt` removes it.

```bash
edaxc run example/hello.ed                                    # build in a temporary directory and run
edaxc build example/hello.ed                                  # -> example/build/debug/hello
edaxc build --mode=release example/hello.ed                   # -> example/build/release/hello
edaxc check example/zoo.ed                                    # silent, exit 0 when clean
edaxc explain E1003                                           # what a diagnostic code means

# in a folder with a build.ed:
edaxc build                                                   # every program, in debug
edaxc run app --mode=release                                  # build and run one target
edaxc test                                                    # build and run the tests
edaxc build --list                                            # targets, modes and options
```

The example programs: `cmake --build build --target examples` builds them into `build/example/bin`.

## Testing

```bash
scripts/test.sh                     # build + run the unit, feature and action tests
scripts/test.sh --suite feature     # one suite
scripts/test.sh lexer               # filter by name or path
scripts/test.sh --update            # re-record the golden files of action tests
python3 course/check.py --solutions # every course solution prints its expected output
python3 course/check.py --examples  # every course example does what its lesson says
```

| Suite | What | Where |
|---|---|---|
| unit | C++ tests of compiler internals | `tests/unit/test_*.cpp` |
| feature | good/bad `.ed` files per rule, with inline `//~ error[E1009]` annotations | `tests/feature/<chapter>/` |
| action | real `edaxc` runs; stdout, stderr and exit code compared with golden files (`tests/action/run/` runs compiled programs) | `tests/action/**/*.ed` + `.expected` |

Formats and the `XFAIL` workflow: [`docs/testing.md`](docs/testing.md). CTest runs the same suites (`ctest --test-dir build --output-on-failure`). `EDAX_TEST_TIMEOUT` (seconds, default 20) raises the per-test limit for slow machines and debug builds; CI uses 120.

## Layout

| Path | Purpose |
|---|---|
| `compiler/include/edax/`, `compiler/src/` | `libedax`: lexer, parser, modules, resolver, type and ownership checkers, compile-time evaluator, LLVM backend, driver |
| `compiler/include/edax/diagnostic_codes.def` | Every diagnostic code, in one table |
| `compiler/driver/main.cpp` | The `edaxc` executable |
| `library/std/` | The standard library's Edax source, compiled into `edaxc` |
| `docs/design/` | The language and library design: the reference |
| `docs/compiler/` | Compiler status and notes |
| `course/` | The course for C++ developers (language track, `std/` track and `engine/` track) |
| `example/` | Example programs and their `build.ed` |
| `editors/vscode/` | The VS Code extension and LLDB formatters |
| `bench/` | Standard library benchmarks against libstdc++, Abseil and Boost |
| `tests/` | The test suites and `run_tests.py` |
| `scripts/` | `test.sh`, `package_vscode.sh`, `check_wiki_links.py` |

## License

[MIT](LICENSE)

## Credits

Work of others in Edax, all free to use, with its license next to it:

| What | Where | By | License |
|---|---|---|---|
| The MP3 decoder (a port of minimp3) | `library/std/audio/mp3.ed` | lieff ([minimp3](https://github.com/lieff/minimp3)) | CC0 (public domain): `library/std/audio/licenses/LICENSE-minimp3.txt` |
| Pink noise (the coefficients of the "refined" pink noise filter) | `library/std/audio/synth.ed` | Paul Kellett (music-dsp mailing list, musicdsp.org) | Public domain: `library/std/audio/licenses/NOTE-pink-noise.txt` |
| The QOA encoder (follows the reference encoder qoa.h) | `library/std/audio/formats.ed` | Dominic Szablewski ([qoa](https://github.com/phoboslab/qoa)) | MIT: `library/std/audio/licenses/LICENSE-qoa.txt` |
| DM Sans (the built-in sans fonts) | `library/std/text/fonts` | The DM Sans Project Authors | SIL Open Font License: `library/std/text/fonts/OFL.txt` |
| DejaVu Sans Mono (the built-in monospace font) | `library/std/text/fonts` | Bitstream (Vera); the DejaVu changes are public domain | Bitstream Vera license: `library/std/text/fonts/LICENSE-DejaVu.txt` |
