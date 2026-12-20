# C and C++ Interop

Edax calls C and C can call Edax through `extern(std::build::language::c)` declarations. Every call into C is `unsafe`. C headers are turned into Edax headers by a build step, and C++ classes are reached through generated C wrappers. C/C++ code is compiled and linked by the build system (see [Edax as a Build System](../../build/build-system.md)).

## Rules

### `extern(language)`
`extern` takes the language as a parameter, the same way `run_time(std::build::mode::debug)`
takes a build mode (see [Checks](../errors/checks.md)). The language is an alternative of `std::build::language` (see [Edax as a Build System](../../build/build-system.md)),
written out in full like every std name: `extern(std::build::language::c)`. There is no implicit namespace; a shorter name is a
`compile_time` constant the user declares: `compile_time std::build::language c = std::build::language::c;` then `extern(c)`.
```edax
extern(std::build::language::c) i32 puts(std::raw_ptr<u8> text);          // one function

extern(std::build::language::c) {                                         // several at once
    std::raw_ptr<mut u8> malloc(usize size);
    void free(std::raw_ptr<mut u8> p);
}

unsafe {
    i32 written = puts(message.as_ptr());
}
```
- **Without a body**, an `extern(std::build::language::c)` function is **imported**: it is defined in C and is always `unsafe` to call.
- **With a body**, it is **exported**: it is Edax code that C can call under its plain name (`int is_even(int)` for `extern(std::build::language::c) bool is_even(i32 x) { ... }`). Edax code calls it like any function, without `unsafe`. A header can declare it and the source define it, as for any function (see [Headers, Sources and Modules](../organization/modules.md)).
- An `extern` block applies its modifiers (`private`, `unsafe`) to every declaration inside; it holds only function declarations.
- Their parameters and results are numbers, `bool`, `char`, simple enums, `std::raw_ptr`, `std::fn_ptr` and `std::option<std::fn_ptr>` (C callbacks; a `std::fn_ptr` is never null, so a callback C may leave out or return as NULL is the option, which is one pointer with `std::none` as NULL) and structs whose fields are all of these. Structs have C's layout (see [Structs](../user-types/structs.md)) and are passed by value following the platform's C calling convention.
- `text.as_ptr()` gives the bytes of a `std::str` as a `std::raw_ptr<u8>`. A `std::str` is not NUL-terminated; a literal for C is written `c"..."` (see [Lexical Structure](../basics/lexical.md)), which is.
- `extern` only accepts `std::build::language::c`. C++ is reached through generated C wrappers (below), never through C++'s own ABI.
- If a foreign function can throw a C++ exception, it must be wrapped so the exception can't cross into Edax. Letting one through aborts the program.

### Importing C headers
A build step turns C headers into a Edax header of `extern` declarations:
```edax
g.import_c_headers(renderer, std::build::c_import{
    .headers   = ["vulkan/vulkan.h"],
    .module    = "vulkan_c",                      // the generated vulkan_c.edh
    .namespace = "vk",                            // its declarations go into namespace vk
});
```
```edax
import vulkan_c;
unsafe {
    vk::VkResult r = vk::vkCreateInstance(std::raw::address_of(info), nullptr, std::raw::address_of(mut instance));
}
```
| C declaration | Becomes |
|---|---|
| Function | An `extern(std::build::language::c)` declaration |
| `struct` | A struct with C's layout |
| `union` | An Edax `union` with the same members (see [Memory Layout](../user-types/layout.md)): writes are safe, reads are `unsafe`. A member that can't be translated leaves an `untranslated_storage` byte array so size and alignment still match |
| `enum` | A simple enum with the underlying type GCC and Clang give it: `i32`, else `u32`, else `i64` or `u64`, the first that holds every value |
| `typedef` | A `type x = ...;` alias (see [Metaprogramming](../compile-time/metaprogramming.md)) |
| `#define` of a number or string literal | A `compile_time` constant |
| Function pointer type | `std::option<std::fn_ptr<R(A...)>>`: C's may be NULL, Edax's `std::fn_ptr` never is. Fields default to `std::none` (NULL); a lambda is passed as `std::some([](...) { ... })` |
| Function-like macro, `inline` function, bit field | Not translated; listed in the step's report with the reason |
| What uses a type that isn't translated (a function taking a callback type that passes a struct by value) | Not translated either; the report names the type |

- A header with a C interface but C++ spelling (`struct clodBounds { ... };` and then `clodBounds` without `struct` or a typedef, as C++ allows) reads the tag as the type's name. A C header never does this, so C headers read as before.
- A C target with `.language = std::build::language::cpp` is compiled with its C++ standard; the default (`c17`, a C standard) gives C++20.

- The step runs the system's C compiler front end on the headers with the target's include directories and defines, so the result matches what C code in the same target sees.
- The generated header is an ordinary file in the build directory; `edaxc expand` isn't needed to read it.

### C++ classes through generated wrappers
C++ can't be called directly. `g.wrap_cpp` generates, for the classes it is given, C wrapper functions (compiled into the C++ target) and a Edax header with a class per C++ class:
```edax
g.wrap_cpp(physics, std::build::cpp_wrap{
    .headers   = ["jolt/Physics/PhysicsSystem.h"],
    .classes   = ["JPH::PhysicsSystem", "JPH::BodyInterface"],
    .templates = ["JPH::Ref<JPH::Shape>"],             // template instances to wrap, written out
    .module    = "jolt",
    .namespace = "jolt",
});
```
- Each wrapped class becomes a Edax `class` that owns the C++ object through a pointer: its constructors become `static` `make` functions, its destructor the Edax destructor, its public methods methods (`const` methods are non-`mut`, others `mut`).
- Wrapped calls are safe to call from Edax: the generated wrapper is the `unsafe` boundary, checked once by the generator.
- **Exceptions:** every wrapper catches C++ exceptions. A method that may throw returns `std::result<T, std::cpp_exception>` (with the exception's `what()` text); one declared `noexcept` returns `T`.
- Templates are wrapped only for the instances listed. Operators, overloaded functions and default arguments get distinct Edax names, listed in the step's report.


### Engine libraries in C++
Engines depend on C++ libraries (physics, UI, audio, platform SDKs). The wrapper generator also covers:

> **Planned:** of this table, only exceptions (as `std::cpp_exception` errors) and strings (`std::string`, `std::string_view`, `const char*`) work today. C++ virtual interfaces implemented in Edax, C++ template instantiations, `@cpp::value`, spans and the Windows ABI are planned.

| Need | How |
|---|---|
| Edax implementing a C++ virtual interface (contact listeners, UI backends, allocator hooks) | `extern(cpp) class my_listener : JPH::ContactListener { ... override ... }`: the generator writes a C++ subclass that forwards each virtual to the Edax method |
| C++ templates | `build.ed` lists the instantiations it needs: `.instantiate = ["JPH::Ref<JPH::Shape>"]`. They're wrapped like classes; edaxc never instantiates C++ templates on its own |
| C++ value types stored inline | `@cpp::value` on a wrapped class whose C++ type is trivially relocatable: stored inside Edax values, not behind a pointer. The generated C++ checks this with a `static_assert` |
| Strings and spans | `std::str` ↔ `std::string_view` and `std::span<T>` ↔ `std::span<T>` convert in wrappers |
| Exceptions | A wrapped call catches every exception at the boundary and returns `std::result<T, std::cpp_exception>` (or panics, per wrapper option). No exception crosses an Edax frame |
| Windows | Wrappers follow the MSVC C++ ABI there; `extern(c)` declarations can name `stdcall`/`vectorcall` |

## Rationale
- **Generated headers instead of hand-written ones:** large C APIs (Vulkan, GLFW) are usable at once and stay in sync with the C headers. What can't be translated faithfully is reported, never guessed.
- **C++ only through C wrappers:** C++'s ABI (name mangling, exceptions, templates) differs per compiler. A generated C layer keeps the boundary simple and makes exceptions into ordinary error values.
- **`extern(std::build::language::c)`, not `extern "C"`:** the language is a name the language already has (`std::build::language::c`), not a string the compiler has to recognize. It reads like the other modifiers with a parameter (`run_time(std::build::mode::debug)`), a typo is a compile error instead of an unknown string, and the block form removes the repetition of long C headers.
- **Full names inside the parentheses:** a bare `extern(c)` or `run_time(debug)` would make the compiler look the name up in a namespace the code never mentions. Writing the full name keeps principle 1 (explicit) and the rule that std names are always `std::`-qualified (see [The Standard Library](../../stdlib/README.md)).
