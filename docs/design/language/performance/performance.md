# Performance: What the Compiler Knows and Uses

Edax is meant to be **faster than C++ by default**, not only when written carefully. The language rules give the compiler facts that a C++ compiler never has: references don't alias, nothing can point into itself, nothing throws. This page lists those guarantees, what the compiler does with them, and the controls a program has over optimization.

## Rules

### 1. Aliasing facts go to the optimizer
The aliasing rule (see [Ownership](../memory/ownership-and-references.md)) is a promise the compiler checks, so the optimizer is allowed to rely on it:

| Parameter | What the optimizer is told |
|---|---|
| `mut T&`, and `this` of a `mut` method | Nothing else reaches the object during the call (`noalias`) |
| `T&` and `this` of a non-`mut` method, when `T` is **frozen** | Nothing else reaches it, and it does not change during the call (`noalias readonly`): loads may be kept in registers across calls |
| `T&` of a type that isn't frozen | Nothing |

- **What a reference owns is covered too.** Two `mut std::darray<f32>&` parameters are different objects with different heap buffers, so `a[i]` and `b[j]` never overlap. Loads and stores whose address comes from a parameter (directly, through a local reference, or as the result of a method of it that returns a reference into `this`) are put in that parameter's alias scope, marked as not overlapping the other parameters' scopes. The scopes survive inlining, where they matter most: there the buffer pointers are loaded from the objects, and a C++ compiler has to assume that `px[i]` and `vx[i]` can be the same float.
- **Spans are borrows too.** A `std::span<mut T>` parameter is the only way to its elements during the call, and a `std::span<T>` of a frozen `T` sees elements that don't change. A span is a value, so the compiler marks the parameter (`"edax-span"`) and gives the accesses through it a scope of their own, before inlining and again once callees are inlined into the function: a system written as a lambda that a generic `each` calls per element still vectorizes without a run-time overlap check.
- **Lambdas get the same facts as functions:** a lambda's `mut T&` parameter is `noalias`, a `T&` of a frozen type `noalias readonly`, and its spans are scoped.
- A **frozen** type is one whose bytes can't change through an immutable reference: numbers, `bool`, `char`, raw and function pointers, SIMD values, and structs, classes, payload enums, tuples and arrays made only of these. A type marked `@std::interior_mutable` is not frozen, and neither is anything containing one: `std::atomic`, `std::mutex`, `std::rw_mutex` and `std::condition` change through `T&` (atomics and locks on their own fields). A `std::darray<T>&` is frozen: its elements live behind a pointer, and the object itself doesn't change.
- A type whose methods change its own fields through `T&` in `unsafe` code must be marked `@std::interior_mutable`; without the mark that is undefined behaviour.
- `unsafe` code that changes a frozen value through a `T&`, or reaches a `mut T&`'s object another way, has undefined behaviour (see [Raw Pointers and `unsafe`](../memory/raw-pointers-and-unsafe.md)).

### 1b. Cache awareness
- **Layout first:** a field-generating template (see [Metaprogramming](../compile-time/metaprogramming.md)) stores each field of a component in a column of its own, so a loop over one field loads only that field's cache lines and reads unit-stride memory that vectorizes; `bench/ecs_soa` is 0.7x the time of hand-written C++ SoA.
- `std::cache_line_size` is the target's cache line (64 on x86-64, 128 on Apple ARM, or a target description's `.cache_line`). `@std::layout{ .align = std::cache_line_size }` keeps data that threads write apart from other data ("false sharing"), as `std::cache_aligned<T>` does.
- `xs.prefetch(i)` and `prefetch_for_write(i)` on darrays and spans start loading an element that a loop will reach out of order (through an index list or handles); past the end they do nothing (see [Sequences](../../stdlib/containers/sequences.md)). They are `std::raw::prefetch_read` / `prefetch_write`, which never fault.

### 2. Parameter passing is the compiler's choice
- An immutable `T&` of a **small frozen type** (at most four scalar fields, a `vec4`) may be passed in registers instead of by address. A `T&` guarantees that the object doesn't change during the call, so the two are indistinguishable.
- Implemented by LLVM's argument promotion on `noalias readonly` references; in a `release` build the program is one module and every Edax function is internal, so all callers change with it (in a `development` build, compiled in units, only for functions no other unit calls).
- The other way round, a **large value** (128 bytes or more: a struct holding arrays, a table of function pointers) is never passed, returned or copied as one register value: it is passed and returned through a pointer to the caller's memory and copied with `memcpy`. Code generation stays fast however large a struct is.
- So the guideline for inputs is always `T&`, never "by value for small types". `extern` functions keep the C ABI.

### 2b. Branches that only choose a value are removed
- In a loop, `if (c) { a[i] = x; b[i] = y; }` after `a[i]` and `b[i]` were already written in the same iteration becomes `a[i] = c ? x : a[i]; b[i] = c ? y : b[i];`. The earlier stores show the addresses are valid and written by this thread, so the stores can't fault or race. The loop then has no branch and vectorizes on every CPU level, without masked stores.

### 2c. Structs of numbers become SIMD code
Arithmetic on small structs of the same number type is turned into vector instructions: the four multiplies and adds of `a * k + b` on a `vec4` become one multiply and one add on a register (LLVM's SLP vectorizer, which is on in every optimized build mode).
- This is what makes `std::math` and any user type of the same shape (a colour, a complex number, a 2D point) fast without SIMD code in the source: a `mat4` product through a tree of matrices is 16 vector multiplies, as with hand-written intrinsics.
- Loops over plain numbers are vectorized across iterations, as before (the loop vectorizer runs first).
- Where the choice between the two matters and the compiler takes the worse one, the library says what it means with `std::simd` (see [SIMD](../simd/simd.md)): `mat4 * vec4` does, because a loop over matrices was otherwise vectorized four iterations at a time with every element fetched by a shuffle, at a third of the speed.
- `edaxc simd-report` shows what a function became.

### 3. Every value can be moved by copying its bytes
- References can't be stored and views can't outlive their source, so **no Edax value points into itself**. Moving a value is a copy of its bytes; the moved-from value is not destroyed.
- Growing a `std::darray`, rehashing a map, `std::swap` and sorting are `memcpy`/`memmove` for every element type. There is no "is it nothrow-movable" question as in C++.
- In the generated code a move or copy of a large value into a place is **one** copy, from the source to the destination (also in debug builds): `big b = move a;` is one `memmove` of `a`'s bytes into `b`.
- C++ objects that must not move stay behind a pointer in their wrappers (see [C and C++ Interop](../interop/c-interop.md)).

### 4. In-place construction
These are built where they go, with no temporary made and copied, in every build mode (the compiler does it, not the optimizer):
- **A call's result** that initializes or is assigned to a variable, a field of one (`p.x = make()`), or what a reference refers to (`xs[i] = make()`, `r.field = make()`): the callee writes it there. Not when the callee could reach that place while it runs: an argument refers to it (`v = next(v)`), the variable's address is taken somewhere, or the place is behind a reference and an argument holds a reference. Then the result goes through a temporary.
- **A `T{...}` or `default`** assigned to a place: its fields are stored there one by one (the given ones evaluated first), and a field's default struct is built in its field. A field given by a call (`pair{ .x = make(1), .y = make(2) }`) is built in its field, under the rule above.
- **The returned value:** `return make();`, `return T{...};`, and a variable that every `return` returns (`mut T r = ...; r.n = 1; return r;`, not dropped or moved elsewhere) are built in the caller's place for the result.
- **Not covered:** a value passed to a function (`xs.push(make())` builds the argument, then `push` copies it into the darray), and a value assigned over one that needs dropping (`s = make_string()` makes the new one, drops the old, then moves the new one in).
- Values below 128 bytes travel in registers; these rules matter for the larger ones.

### 5. Checks that can't fail are removed
Bounds, overflow and shift checks stay in every safe mode. The compiler removes the ones it can prove never fire:
- the index of `for (usize i : 0..xs.length())` into `xs`, when `xs` isn't resized in the loop (the borrow rules prove that it isn't);
- the indexes of a loop up to `n` from outside (`out[i] = a[i] + b[i + 1]`): one test before the loop (`n <= a.length()`, `n < b.length()`) chooses a copy of it without them, the loop as written otherwise, so a panic stays where it was (see [EIR](../../../compiler/eir.md#loops-checked-before-they-run));
- a run of indexes `xs[i]`, `xs[i + 1]`, `xs[i + 2]` outside a loop: LLVM merges them when it can prove them itself;
- overflow of `i + 1` when `i < len`: the mid-level IR proves it (see [EIR](../../../compiler/eir.md#check-removal)), as it
  proves the index of `while (i < xs.length()) xs[i]` and `if (i < xs.length()) xs[i]`.

What is left doesn't keep a small function from being inlined: the code that reports a failed check doesn't count for the size of a function of up to 64 instructions, so an index function with three checked additions is inlined like one without them, and the caller's facts can then remove its checks.

A program can add facts:

| Function | Safe? | Meaning |
|---|---|---|
| `std::assume(condition)` | Yes | The optimizer may rely on `condition`. Checked (a panic at the call) in every mode that doesn't allow undefined behaviour. Write one fact per call: `std::assume(a.length() == n); std::assume(b.length() == n);` gives two facts, `std::assume(x && y)` only their combination |
| `std::unreachable()` | Yes | Returns `never`. Panics when reached in a safe mode; removed as a path in a mode that allows undefined behaviour |
| `std::raw::assume(c)`, `std::raw::unreachable()` | `unsafe` | The unchecked intrinsics both are written with |

**Seeing what is left:** `@std::no_checks_left` on a hot function makes every check the optimizer couldn't remove a compile error that names the check's place, when the program is built (like `@std::simd::must_vectorize`, see [SIMD](../simd/simd.md)). The checks of `std::assume` and `std::unreachable` don't count: the program asked for them. `edaxc explain-checks <file>` lists every check of the file's functions (bounds, overflow, the entry checks of what they call) with `kept` or `removed`, as a release build optimizes them, and `before` for a check a loop's copy runs without because one test before the loop covers it (the loop as written, taken when the test fails, still has it). Each function is looked at on its own, for any arguments: a check that only goes away because one caller passes a constant is `kept`.
```
$ edaxc explain-checks physics/integrate.ed
physics/integrate.ed: 3 run-time checks, 2 removed by the optimizer, 1 kept
  removed  physics/integrate.ed:9:19  the checks of std::darray<f32>::[]
  kept     physics/integrate.ed:15:12  index out of bounds
  removed  physics/integrate.ed:19:12  integer overflow in '*' (u32)
```
```
error[E6004]: 1 run-time check is left in a '@std::no_checks_left' function
  --> physics/integrate.ed:16:6
   = note: a check at physics/integrate.ed:18:17
```

### 6. Optimization control
| Control | Scope | Effect |
|---|---|---|
| The mode's `optimization()` (see [Build Modes](../../build/build-modes.md)) | The build | `none`, `basic` (the `development` mode), `size`, `speed` |
| `g.optimize_files(t, "math/**/*.ed", level)` (see [Build System](../../build/build-system.md)) | Files of a target | The math and the hot code at `speed` in a debug build, or one file at `none` to debug it in a release build |
| The mode's `std_optimization()` (see [Build Modes](../../build/build-modes.md)) | The standard library | `speed` in every built-in mode: the library is fast in debug builds too |
| `@std::optimize{ .level = ... };` after the imports of a `.ed` file | One file | Every function, method and lambda of the file at that level, in every program that compiles the file (a hot module says so itself, where it is written) |
| `@std::optimize{ .level = ... }` | One function | The same for a single function |

- **Which one wins:** a function's own `@std::optimize`, then its file's, then `g.optimize_files`, then the mode (`std_optimization()` for the standard library). A function's file is the one its body is in, not the header that declares it. A file annotation is only allowed in a `.ed` file (E3073 in a header), after the imports and before the first declaration (E2038).
- Functions at `none` are compiled as written (no inlining into or out of them), whatever the rest of the build does.
- Cross-module inlining needs nothing: a program is compiled as one unit, so a small function of another module inlines like a local one.

### 7. Floating point
- The default is **strict IEEE**: no fused multiply-add unless written, no reordering. The same program gives the same results on every machine.
- `x.mul_add(y, z)` is always one fused operation (see [Built-in Types](../basics/types.md)).
- `@std::float_mode{ ... }` relaxes the float operations written in one function:

| Field | Allows |
|---|---|
| `.contract` | `a * b + c` becomes one fused multiply-add |
| `.reassociate` | Sums are reordered: vectorized reductions |
| `.finite_only` | The optimizer assumes no NaN or infinity |
| `.no_signed_zeros` | `-0.0` and `0.0` are treated alike |
| `.reciprocal` | `a / b` may become `a * (1 / b)`; approximate math functions |

- A mode whose `float_determinism()` returns `strict` (lockstep multiplayer, replays) makes every `@std::float_mode` a compile error, including in packages.

### 8. Dynamic dispatch
- A call through a reference whose exact class is known (a class that isn't `open`, a value just created) is a direct call.
- **Whole-program devirtualization:** the compiler sees the whole program, so it knows every class and every type implementing an interface. A virtual call that no derived class overrides, and an interface call with one implementing type in the program, are direct calls (and can be inlined); `edaxc insights` shows them as `devirtualized`. Not in plugins, nor in a program that loads plugins (`std::plugin<I>`), nor across shared Edax libraries: there the types aren't all known.
- `@std::dispatch_hint<circle>` written directly before a call through an interface or a virtual method makes a guarded direct call: the object's table is compared with `circle`'s, a match calls `circle`'s implementation directly (where it can be inlined), any other class takes the dynamic call. Speculative devirtualization, written where it's wanted; `edaxc insights` shows such calls as `speculative`. On a call that is already direct the hint does nothing.
  ```edax
  f32 total_area(std::span<std::unique_ptr<shape>> shapes) {
      mut f32 sum = 0.0;
      for (std::unique_ptr<shape>& s : shapes) { sum += @std::dispatch_hint<circle> s->area(); }   // most shapes are circles
      return sum;
  }
  ```

### 9. Measured, not claimed
`bench/` runs each workload in Edax and in C++ (`clang`/`gcc -O2`, libstdc++, Abseil, Boost) and fails when the checksums differ. Every optimization of this page lands with a benchmark that shows it.

## Examples

### A kernel that a C++ compiler can't optimize as well
```edax
void integrate(std::span<mut f32> positions, std::span<f32> velocities, f32 dt) {
    for (usize i : 0..positions.length()) {
        positions[i] += velocities[i] * dt;   // positions and velocities don't overlap: vectorized without a runtime overlap check
    }
}
```

### Debugging one function in a release build
```edax
@std::optimize{ .level = std::build::optimization::none }
void resolve_contacts(mut physics::world& w) { ... }   // every local visible in the debugger
```

### A hot module that is always optimized
```edax
import std;
import render::mesh;

@std::optimize{ .level = std::build::optimization::speed };    // the whole file, in every build

void skin_vertices(...) { ... }
```

### A playable debug build
```edax
compile_time void build(mut std::build::graph& g) {
    std::build::target game = g.add_executable(std::build::edax_target{ .name = "game", .root = "game/main.ed" });
    g.optimize_files(game, "engine/math/**/*.ed", std::build::optimization::speed);
}
```

## Rationale
- **Guarantees instead of hints:** C++ has `__restrict` and `[[assume]]`, but they're unchecked promises that most code never makes. Edax checks the aliasing rule, so every function gets the benefit without writing anything.
- **Frozen types only for `readonly`:** synchronized types legitimately change through `T&`. Marking them read-only would let the optimizer cache a value another thread is changing.
- **Byte-copy moves:** they follow from second-class references. C++ needs move constructors, `noexcept` and "trivially relocatable" proposals for the same result.
- **Strict floats by default:** results that differ between debug and release, or between two players' machines, are bugs that are very hard to find. Speed is one annotation away, and it's visible where it applies.
- **Per-function and per-file optimization:** an engine's debug build is only useful if it runs at a playable frame rate. Optimizing the hot code while keeping the rest debuggable is the common answer, and it belongs in the build description, not in compiler flags.
