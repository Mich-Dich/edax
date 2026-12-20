# Compile-Time Evaluation

## Rules

### Function modifiers
| Declaration | At compile time? | At run time? |
|---|---|---|
| `T foo(...)` | No | Yes |
| `compile_time T foo(...)` | **Yes** | No |
| `compile_time run_time T foo(...)` | Yes | Yes |

- `run_time` on its own is an error: it's the default.
- A `compile_time` function:
  - may only be called with compile-time arguments,
  - may only call other `compile_time` functions,
  - may not do I/O or touch `static mut`.
- A `compile_time run_time` function follows the same body restrictions, so it behaves identically in both modes.

```edax
compile_time u32 square(u32 x) { return x * x; }

compile_time run_time u32 clamp(u32 x, u32 lo, u32 hi) {
    return if (x < lo) { lo } else if (x > hi) { hi } else { x };
}

u32 a = square(5);                   // compile time
u32 b = square(runtime_value);       // ERROR: argument is not a compile-time value
u32 c = clamp(runtime_value, 0, 10); // run time
```

### Compile-time values
```edax
compile_time usize buffer_size = 4096;      // file scope or local
compile_time u32 area = square(16);
```
- These are immutable, with no storage and no address.
- They can be used as template arguments: `std::array<u8, buffer_size>`.
- Values that need heap memory may be built at compile time. They're stored in **read-only static memory** and can never be changed. This is allowed for types whose fields are numbers, `bool`, `char`, strings, containers of these (`std::darray`, `std::hash_map`, ...) and structs and enums made of these. Types holding resources (files, mutexes, pointers) can't be built at compile time; `nullptr` is the one pointer that exists there (a value that points at nothing, so an empty `std::hash_map` is a constant):
  ```edax
  compile_time std::darray<argument_spec> specs = build_specs();
  ```
- Compile-time code runs these methods of `std::darray` without their bodies: `from`, `with_capacity`, `length`, `is_empty`, `push`, `pop`, `insert`, `remove`, `swap_remove`, `truncate`, `resize`, `clear`, `get`, `contains`, `clone`, `as_span`, `[]`; and of `std::string`: `from`, `with_capacity`, `length`, `is_empty`, `push_str`, `push`, `as_str`, `clear`, `truncate`, `clone` and the text methods below.
- Such a constant, global or local, is used **in place**: reading it, borrowing it, iterating it and `.clone()` work; moving it out is the usual E5001. A function may return a reference to it (`std::meta::runtime_info<T>()` does).
- A lambda without captures may be a compile-time value; it is stored as a `std::fn_ptr`. Its body is run-time code, and it may use the compile-time constants around it without capturing them.
- **Planned:** `std::hash_map` and `std::tree_map` at compile time.

### `compile_time` parameters
A function parameter marked `compile_time` takes a compile-time value and is a compile-time constant in the body; the function is instantiated once per distinct set of such arguments (see [Functions](../functions/functions.md)).

### Strings at compile time
Compile-time code can use `length`, `is_empty`, `starts_with`, `ends_with`, `contains`, `slice(from, to)` and `find(needle)` (a `std::option<usize>`) on strings.

### `if compile_time`
```edax
if compile_time (std::is_integer<T>()) { ... } else { ... }
```
- The condition must be a compile-time `bool`.
- The branch that isn't taken is **not type-checked** for this instantiation, so it may use operations `T` doesn't support.

### `deduce`: return type chosen by branch
Allowed only in templates. It replaces the return type when different `if compile_time` branches return different types:
```edax
template<type T>
deduce double_it(T x) {
    if compile_time (std::is_integer<T>()) {
        return cast<i64>(x) * 2;
    } else if compile_time (std::is_float<T>()) {
        return cast<f64>(x) * 2.0;
    } else {
        std::compile_error("double_it: T must be an integer or a float");
    }
}

i64 a = double_it(42i32);            // → i64
f64 b = double_it(3.14f32);          // → f64
f32 c = double_it(3.14f32);          // ERROR: f64 doesn't convert to f32 implicitly
```
- The return type is fixed **per instantiation**, so arguments may be ordinary run-time values.
- Within one instantiation, every `return` must have the same type.
- If no branch returns for a `T`, that's an error. `std::compile_error(...)` gives a readable message for it.

### Built-in compile-time functions
`std::is_integer<T>()`, `std::is_float<T>()`, `std::is_same<A, B>()`, `std::implements<T, iface>()`, `std::size_of<T>()`, `std::align_of<T>()`, `std::type_name<T>()`.

**`std::at_compile_time()`** is `true` while the compiler evaluates the function and `false` in the compiled program. A `compile_time run_time` function uses it to give the two their own code, when the fast way isn't something the compiler can evaluate (SIMD, C functions, `unsafe` memory):
```edax
compile_time run_time f32 sum(f32 a, f32 b, f32 c, f32 d) {
    if (std::at_compile_time()) {
        return a + b + c + d;                   // plain code for the evaluator
    }
    f32x4 v = [a, b, c, d];
    return v.reduce_add();                      // what the program runs
}
```
It is not a constant: `if compile_time (std::at_compile_time())` is an error. In the compiled program the test is `false` and its branch costs nothing. Both branches must compute the same result; nothing checks that.

Types as compile-time values, reflection (`std::meta`) and `for compile_time` loops are described in [Metaprogramming](metaprogramming.md).

Checks (`compile_time check`, `run_time check`) and the diagnostic functions (`std::compile_error`, `std::compile_warning`, `std::compile_note`) are described in [Checks](../errors/checks.md).

## Rationale
- **`run_time` spelling:** matches `compile_time`, so the two read as a pair.
- **`deduce` alone, with run-time arguments:** one word for one idea; and the branch depends on the *type*, not on the value, so the arguments don't need to be constants.
- **Compile-time heap data in static memory:** tables (command-line option specs, lookup tables) are built by ordinary code at compile time and cost nothing at run time.
