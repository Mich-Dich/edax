# Lexical Structure

## Rules

### Files
| Extension | Meaning |
|---|---|
| `.ed` | Source file (implementation) |
| `.edh` | Header file (interface), see [Headers, Sources and Modules](../organization/modules.md) |

- Source text is UTF-8.
- A `.ed` file without a matching `.edh` is a standalone file. It can't be imported, which suits a program's `main` file.

### Comments
```edax
// line comment
/* block comment, does not nest */
```
There is no separate doc-comment syntax. The comment lines directly above a declaration describe it: `edaxc explain` prints them for diagnostic ids (see [Checks](../errors/checks.md)), and tools show them for any name.

### Identifiers and naming
| Category | Convention | Enforced? |
|---|---|---|
| Keywords | `snake_case` | Yes (compiler) |
| Built-in types | `snake_case` | Yes (compiler) |
| Standard library | `snake_case`, written out in full (see [The Standard Library](../../stdlib/README.md)) | Yes (stdlib authoring rule) |
| User-defined names | Any casing | No |

Identifiers are ASCII letters, digits and `_`, and must not start with a digit. `_` alone is the wildcard (in patterns, and in `_ = expr;`).

### Keywords
```
import  namespace  struct  class  interface  enum  template  type
virtual  override  abstract  operator
public  protected  private  static  extern
mut  move  this
compile_time  run_time  deduce  thread_local
if  else  for  while  break  continue  return  match
true  false  nullptr  default  auto  cast  unsafe
```
**Contextual keywords** are keywords only in one position and ordinary names everywhere else:

| Word | Keyword when | See |
|---|---|---|
| `open` | directly before `class`, `struct` or `view` (`open class shape`) | [Inheritance and interfaces](../user-types/inheritance-and-interfaces.md) |
| `view` | directly before `class` or `struct` (`view class painter`) | [Ownership and references](../memory/ownership-and-references.md) |
| `check` | after `compile_time` or `run_time` and their mode lists (`run_time check (n > 0) else "...";`) | [Checks](../errors/checks.md) |
| `annotation` | directly before `(` at the top of a declaration (`annotation(std::meta::target::field) struct range`) | [Annotations](../compile-time/annotations.md) |
| `distinct` | directly before `type` (`distinct type meters = f32;`) | [Templates](../compile-time/templates.md) |
| `union` | directly before a name and `{` (`union bits { ... }`) | [Memory layout](../user-types/layout.md) |
| `bit` | at the start of an expression, directly before `(` or `<T>(` (`bit(3)`, `bit<u8>(7)`); `u32 bit = 2;` is a name | [Operators](operators.md) |
| `implement` | at the start of a declaration (`implement I for T { ... }`) | [Templates](../compile-time/templates.md) |
| `is` | after the value in an `if` or `while` condition (`if (x is std::some(v))`) | [Control flow](control-flow.md) |
| `implicit` | directly before a parameter's type (`implicit std::call_site where`) | [Functions](../functions/functions.md) |
| `generator`, `resumable` | as a function's return type, with `<T>` (`generator<u32> count_to(u32 n)`) | [Generators and resumable functions](../functions/generators.md) |
| `yield` | at the start of a statement in a generator's body (`yield i;`) | [Generators and resumable functions](../functions/generators.md) |
| `await` | before an expression in a resumable function's body (`await r.read_all(p)`) | [Generators and resumable functions](../functions/generators.md) |
| `singleton` | at the start of a file-scope variable (`singleton counters stats;`) | [Singletons](../memory/singletons.md) |
| `annotated`, `generate`, `wrap` | inside an `annotation` declaration | [Annotations](../compile-time/annotations.md) |

`@` starts an annotation (see [Annotations](../compile-time/annotations.md)); before an expression only `@std::dispatch_hint<T>` (see [Performance](../performance/performance.md)).

A keyword may be used as the name of a field or method, because such names are always reached through `.` or `::`: `std::meta::field` has a field called `type`, read as `f.type`.

Built-in type names, which are reserved like keywords:
```
bool  char  void  never
i8 i16 i32 i64 i128 isize
u8 u16 u32 u64 u128 usize
f16 f32 f64 f128
```
The SIMD vector types `<number type>x<lanes>` (`f32x8`, `u8x32`, `i64x4`, ...) are reserved the same way (see [SIMD](../simd/simd.md)).

### Literals
| Kind | Examples | Notes |
|---|---|---|
| Integer | `42`, `0xFF`, `0b1010`, `0o17`, `1_000_000` | `_` separators are allowed anywhere after the first digit |
| Integer with suffix | `42u32`, `0xFFu8`, `7usize` | Suffix = any integer type name |
| Float | `1.0`, `0.5`, `1e-3`, `2.5e10` | A float must contain `.` or `e` |
| Float with suffix | `1.0f32`, `3.14f64`, `0.5f16`, `0.1f128` | An `f128` literal keeps all its digits (up to 36 significant) |
| Bool | `true`, `false` | |
| Char | `'a'`, `'\n'`, `'\u{1F600}'` | Type `char` |
| String | `"hello\n"` | Type `std::static_str`, never interpolated (see [Strings](../../stdlib/text/strings.md)) |
| Raw string | `r"C:\path\no\escapes"` | No escape processing |
| C string | `c"r+b"` | A NUL-terminated `std::raw_ptr<u8>` for C functions (see [Raw Pointers and `unsafe`](../memory/raw-pointers-and-unsafe.md)); escapes as in `"..."`, but `\0` is an error |
| Format string | `f"x = {x}"` | Interpolated (see [Strings](../../stdlib/text/strings.md)) |
| Null pointer | `nullptr` | Only for `std::raw_ptr` (see [Raw Pointers and `unsafe`](../memory/raw-pointers-and-unsafe.md)) |

Unsuffixed literals take their type from context (see [Built-in Types and Conversions](types.md)).

### Text over several lines
A string literal ends on its line. To spread text over lines, write pieces next to each other: **adjacent string literals are one literal**, joined by the compiler (nothing happens at run time).
- The first piece's prefix decides: plain and raw pieces mix (each piece keeps its own escape rule), and a C string takes plain pieces.
- **The `f` of the first piece makes every piece an f-string:** holes, specs and `{{` / `}}` work in the continued pieces without writing `f` again. Writing `f` on a later piece is allowed but changes nothing.
- `f` on a later piece only, or a raw or C piece after an f-string, is an error (E2040). A hole ends in its own piece.
- Comments may stand between the pieces.

```edax
std::error(problem) => std::log::error(f"input: the binding of {std::type_name<T>()}.{f.name}"
    " is wrong: {problem.as_str()}"),

std::static_str usage = "usage: edaxc run <file>\n"
    "       edaxc build [target]\n";
```

### Statements, `;` and braces
- `;` ends **statements** and **declarations without a body** (`void f();` in a header).
- A `}` that closes a type, function, block or control-flow statement is **never** followed by `;`.
- A declaration whose initializer ends in `}` still ends with `;`, because the declaration is the statement:
  ```edax
  u32 x = match (code) { 0 => 1, _ => 2, };
  auto f = [](u32 x) { return x + 1; };
  ```
- Braces are **mandatory** for `match`, every function body and an `if` used as a value. The body of `if`, `else`, `for` and `while` is a block or one statement; without braces the compiler checks its indentation (see [Control Flow](control-flow.md#bodies-without-braces)).

## Examples
```edax
struct point {
    f64 x = 0.0;
    f64 y = 0.0;
}

enum color : u8 {
    red = 0,
    green,
}

void log(std::str message);    // header declaration: ';' ends it
```

## Rationale
- **No `;` after types:** C needs it for `struct x {...} instance;`. Edax doesn't have that form, so the `;` only causes errors when it's forgotten.
- **Braces where they say something:** a body of one statement can stand without them, and the goto-fail bug (a second line that looks like part of the `if`) is caught by the compiler checking the indentation there. `match`, function bodies and blocks used as values keep their braces: their value is the last expression of the block (see [Control Flow](control-flow.md)).
- **Adjacent literals instead of `+` or `\` at the line end:** joining happens at compile time, so an f-string stays one non-allocating `std::format_args` and `+` keeps meaning arithmetic or a run-time concatenation. Coming from C and C++, nothing is new. One `f` for all pieces because a line break in the middle of a message shouldn't silently print `{x}` literally.
- **Contextual keywords:** words like `open` and `implicit` are useful as names elsewhere (`std::file::open`), so they're reserved only where they mean something.
