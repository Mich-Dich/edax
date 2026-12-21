# Edax changes (2026-12-21)

Written straight into `~/workspace/edax`. Nothing was committed.

- **`@std::optimize` as a file annotation** (`library/std/std.edh`, `check.cpp`, `llvm_backend.cpp`, `symbols.hpp`):
  `@std::optimize{ .level = std::build::optimization::speed };` after the imports of a `.ed` file sets the level of
  every function, method and lambda of the file. Order: the function's own annotation, the file's, `g.optimize_files`,
  the mode. Docs: `performance.md` section 6, `build-modes.md`. Tests: `feature/34-performance/file_optimize*.ed`.
- **The object cache in debug builds with optimized files** (`llvm_backend.cpp`): a mode that doesn't optimize goes
  through the cache even when files or functions ask for `speed`; their units are optimized like the library's. Before,
  one optimized file made the whole program one module: Gluttony's engine rebuilt an edit in 150 s instead of 59 s.

# Edax changes (2026-12-20)

Written straight into `~/workspace/edax`. Nothing was committed.

## Language
- **Rejected for good: `is` with `mut`/reference bindings, and let-else.** Recorded in
  `docs/design/language/basics/control-flow.md` ("Rejected" section): raised 2026-12-18 and 2026-12-20, use `match`.
- **`std::any_ref` / `std::any_mut`** (`library/std/std.edh`, `std.ed`): type-erased references with a type id;
  `of`, `get<T>() -> std::option<T&>` / `std::option<mut T&>`, `is<T>()`, `type_id()`, `as_ref()`. No `unsafe` at the use.
- **Classes follow the struct privacy rule** (`parser.cpp`, `resolve.cpp`, `check.cpp`): what the `.edh` declares is
  public, what only the `.ed` adds is private. `protected:` stays (it must be in the header); `public:` only ends a
  protected section; `private:` is E2021. A class differs from a struct by a destructor, inheritance and `protected:`.
  `cpp_wrap.cpp` and `graphics_registry.cpp` no longer write labels.
- **Run-time initialization before `main`:** only `singleton`, in import order (docs only).
- **`unsafe @std::never_zero`** (E4234 without `unsafe`), and **W4232** for an `unsafe std::sendable` / `std::shareable`
  promise the compiler can prove anyway. The redundant promises in std were removed.
- **`std::raw::address_of(x)` / `std::raw::address_of(mut x)`** replace `&x` / `mut &x` (E2041 for the old form,
  E4030 for a wrong argument count).
- **`std::is_plain_bits<T>()` and the constraint `std::plain_bits`** (`compile_time.cpp`, `check.cpp`).
- **`type id = u32;`** at file and namespace scope (short form of `compile_time type`). C typedefs import as `type`.
- **C unions import as Edax `union`** (`c_import.cpp`), with `untranslated_storage` when a member can't be translated.
- **`std::log::assert` is now `std::log::ensure`** (`ensure_failed` too).
- **W4151:** `_ =` in front of a call whose result nothing requires to be used. About 230 were removed in std.
- **`edaxc fix --shorten-names <file> [--min-uses=N] [--dry-run] [--root=DIR]`** (`driver.cpp`): adds
  `namespace last = a::b;` for a namespace written out in full N (default 3) times and shortens its uses; the file is
  re-checked and left alone when that fails.
- `std/graphics/layout.ed` accepts `std::padding<N>` fields in GPU blocks; `vulkan/memory.ed` fixes an ambiguous compare.

## Migrated
std, tests, course (code and READMEs), example, bench (`bench/edax`, `bench/compile`), packages/jolt.
`bench/cpp` and other non-Edax files are untouched.

## Docs
classes, structs, modules, control-flow, variables, lexical (contextual keywords), raw pointers, C interop,
namespaces (aliases, orphan rule), annotations (fifth capability row, chapter links), metaprogramming
(reflection privacy), templates (stream vocabulary, experimental marks), generators and SIMD (experimental),
layout, threads, logging, utilities (`any_ref`/`any_mut`), stdlib README, design README (principle 2, startup),
error handling (W4151), README (`edaxc fix`).

## Tests
New: `feature/13-pointers-unsafe/address_of*`, `feature/27-threads/redundant_promises`,
`feature/34-performance/plain_bits`, `feature/20-std/any_references`, `feature/06-classes/access_labels`,
`feature/11-error-handling/redundant_discard`, `action/run/file_scope_type_alias`, `action/run/any_references`,
`action/cli/fix_shorten_names` (+ `fix_project/`). Goldens updated where labels, `&` or sizes changed.
In the cloud: unit 203/203, feature 242/242, action 129/134. The 5 failures (`cpp_habit_notes`,
`std_graphics_spirv_errors`, `employees_symbols`, `header_rule_errors`, `run/std_graphics_spirv`) failed the same
way before these changes (files not copied to the cloud, or stale goldens). Course: every solution and example passes.

`tests/action/run/log_assert.ed` keeps its name (files can't be deleted from here); it tests `ensure`.

## SIMD (later the same day)
- **Vector math:** `v.sin()`, `cos`, `tan`, `exp`, `exp2`, `log`, `log2` and `v.pow(w)` on float vectors (`check.cpp`,
  `llvm_backend.cpp` `vector_math`). Inline polynomials in the vector registers, no call per lane: about 1 ulp for f32,
  1–2 ulp for f64; the scalar functions' edge cases. Without SSE4.1/FMA they use no rounding or FMA instructions.
- **8-wide noise** (`library/std/math/noise.ed/.edh`): `perlin(x, y, seed)`, `perlin(x, y, z, seed)`,
  `fbm(x, y, octaves, lacunarity, gain, seed)` and `fbm(x, y, z, ...)` on `f32x8` lanes, bit for bit the f32 results.
- **Fixed: `@std::simd::multiversion` copies called their callees at the build's level.** A `f32x8` passed from an AVX2
  copy to a helper arrived in the wrong registers (wrong results in debug builds). Now each copy calls copies of its
  callees made for its level, all the way down (`level_variant_of`), as the docs said. A multiversion function can't take
  or return a vector wider than 16 bytes by value (E4210): its dispatcher couldn't pass it on.
- **Fixed: copies were named `name@level`;** in a plugin `.so` the linker read that as a symbol version and failed. They
  are `name.cpu.level` now.
- **Fixed: the default heap ignored alignments past 16 bytes** (`std.ed`, `global_allocator`): a `darray` of a struct
  holding an `f32x8` crashed at `x86_64_v3` (aligned AVX stores into a 16-byte aligned block).
- Tests: `action/run/simd_math`, `noise_simd`, `aligned_heap`, `multiversion_callees`; `feature/21-simd/vectors` and
  `multiversion_bad` extended. Docs: `simd.md` (vector math, multiversion), `stdlib/math/math.md` (8-wide noise).
- Cloud: unit 203/203, feature 242/242, action 133/138 (the same 5 as before).
