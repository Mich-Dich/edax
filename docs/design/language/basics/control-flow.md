# Control Flow

## Rules

### General
- The body of `if`, `else`, `for` and `while` is a block `{ ... }` or **one statement** (see [Bodies without braces](#bodies-without-braces)). `match`, function bodies and an `if` used as a value keep their braces (see [Lexical Structure](lexical.md)).
- **Assignment is a statement, not an expression**, so `if (x = 0)` can't be written.
- There is no `++` / `--`. Write `x += 1;`.
- Conditions are `bool` or contextually converted to it (integers, `std::raw_ptr`; see [Built-in Types and Conversions](types.md)).

### Blocks as values
`if`, `match` and plain `{ }` blocks can be used as expressions. Their value is the **last expression without a `;`**:
```edax
std::str label = if (x > 0) { "positive" } else { "non-positive" };
```
- When used as an expression, an `if` must have an `else`, and every branch must produce the same type.
- Branches of type `never` (`return`, `break`, `continue`, `std::panic(...)`) fit with any type.

### `if` / `else`
```edax
if (ptr) { ... }                       // OK: std::raw_ptr in a condition
if (count > 10) { ... } else if (count) { ... } else { ... }
```

### Bodies without braces
The body of `if`, `else`, `for`, `while` and of the `else` after a call is a block or one statement:
```edax
for (std::string& note : chosen.notes)
    std::log::info(f"plugins: {note.as_str()}");

if (count == 0) return;

if (value < 10)
    small += 1;
else if (value < 100)
    medium += 1;
else
    large += 1;

while (queue.pop() is std::some(job))
    job.run();                                    // `job` lives in this one statement
```
- The statement is on the same line or on the next one. A body of several statements needs a block.
- Without braces the compiler checks that **the indentation says what the code does** (E2042):
  - a body that starts a line is indented deeper than its `if`, `else`, `for` or `while`;
  - the statement after the body is not indented deeper than that line, so a second line can't look like part of the body;
  - an `else` that starts a line is indented like its `if`. Where an `if` further out, also written without braces, could take the same `else`, the `if` and its `else` have to start lines of their own.
  ```edax
  if (ready)
      start();
      report();          // error[E2042]: indented like the body of the 'if' above, but is not part of it

  if (ready)
      if (armed)
          launch();
  else                   // error[E2042]: this 'else' is not indented like its 'if' (it belongs to `if (armed)`)
      wait();
  ```
- Braces are still needed (E2005) where one statement can't be the answer:
  - an `if` used as a value: the value of a branch is the last expression **of a block**;
  - a declaration as the body (`if (c) u32 x = 1;`): the name would end with its own statement;
  - a call followed by its own `else` inside an `if` without braces: the `else` could be read as the `if`'s.
- `if (c);` stays an error: an empty statement is never a body.

### `else` after a call
A call to a function marked **`@std::check_result`** (see [Annotations](../compile-time/annotations.md)), written as a statement, may be followed by an `else` block. The block runs when the call returns false:
```edax
std::log::validate(texture.is_valid(), f"texture '{name}' is invalid") else {
    return false;
}
connect(address) else { continue; }          // connect is declared @std::check_result
```
- It means `if (!f(...)) { ... }`, with the call written first.
- The body is a block or one statement, as for `if`.
- Only a call to a `@std::check_result` function may be followed by `else`; such a function returns `bool`. For any other call, write `if (!f(...)) { ... }`.
- `@std::check_result` is for functions that report a failure themselves (log it, count it) and return whether the check passed, like `std::log::validate` and `std::log::ensure`.

### `while`
```edax
while (file.has_more()) {
    ...
}
```
`break` and `continue` work in `while` and `for`.

### `is`: a pattern as a condition
`if` and `while` conditions can test a value against a pattern and bind its parts:
```edax
if (find(items, key) is std::some(index)) {
    use(index);                                   // `index` exists in this branch only
} else {
    std::println("not found");
}

if (event is input::key_event{ .key = k, .state = input::key_state::pressed } && k == input::key::escape) {
    quit();
}

while (queue.pop() is std::some(job)) {
    job.run();
}
```
- `value is pattern` is a `match` with one arm: the pattern syntax is the same (see `match` below). `&& condition` after the pattern is the arm's guard and may use the bound names.
- `if (v is p) { a } else { b }` means `match (v) { p => { a }, _ => { b } }`, and `while (v is p) { body }` loops until the value no longer matches. `break` and `continue` work as in any `while`.
- `!is` is the opposite: `if (v !is p) { a } else { b }` means `match (v) { p => { b }, _ => { a } }`, and `while (v !is p) { body }` loops while the value doesn't match. Names it binds exist in the `else` branch only; it takes no guard.
```edax
if (lookup(name) !is std::some(entry)) {
    return std::error(not_found);
}
```
- The names bound by the pattern exist only in the branch (or loop body). `is` is not an operator: it is written only as the whole condition of `if` and `while`, and not after `if compile_time`.

#### Rejected: `is` with `mut` or reference bindings, and let-else
**Decided by the language owner. Don't propose these again.** They were raised on 2026-12-18 and again on 2026-12-20, and rejected both times.
- **No `if (mut x is ...)`, no `is` that binds `mut` references.** `is` stays the one-arm `match` with the bindings described above.
- **No let-else** (`auto std::some(v) = f() else { return; };` or any other spelling of "bind or leave the scope").
- **Use `match` instead.** It already gives mutable bindings (`match (mut v)`), owned bindings (`match (move v)`) and an arm that leaves the function:
  ```edax
  match (mut slot.window) {
      std::some(w) => w.resize(size),
      std::none    => return,
  }
  ```

### `for`: range-based only
```edax
for (employee& e : employees) { ... }         // immutable reference
for (mut employee& e : employees) { ... }     // mutable reference (employees must be mut)
for (u32 x : numbers) { ... }                 // by value: copy types only
for (employee e : move employees) { ... }     // values taken out: the loop owns the container
for (usize i : 0..employees.length()) { ... } // half-open range
for (u8 b : 0..=255) { ... }                  // inclusive range
for (auto e : employees) { ... }              // what the loop hands out: here an immutable reference
for (auto (name, age) : people) { ... }       // a tuple's parts by name
```
- What a `for` loop can go over:
  - a range `a..b` / `a..=b`;
  - a **container**: a type with `usize length()` and `operator[](usize)`. The loop visits the indices in order. `mut T&` elements need the `mut operator[]` and a `mut` container;
  - **by value** over a container: copy types only (E5001 otherwise), except when the loop owns the container (`move list`, or a temporary such as `make_list()`) and it has a `drain()` stream: then each element is moved into the loop variable, which owns it (`std::darray` has one);
  - a **stream**: a type with a `next()` method that returns a `std::option<T>`. The loop runs until `none`; each element is a value that the loop variable owns. A temporary stream (`file.lines()`) lives until the loop ends.
- **`auto`** takes what the loop hands out: a range's and a stream's values, and references to a container's elements (`mut auto`: mutable ones). A range with only untyped literals has no type for it: `0u32..n`.
- **Names for a tuple's parts:** `for (auto (a, b) : list)` or `for ((T1 a, T2& b) : list)`; `_` skips a part and `mut` goes before a name (`mut auto (a, b)` makes every name `mut`).
  - Over a container the names refer into the element: `auto` and `T&` names are references (`mut` ones change the element and need a `mut` container); a `T` name reads the part's value.
  - Over a stream the element is a value, and its parts move into the names (like a destructuring declaration, see [Tuples and List Literals](tuples-and-lists.md)); a `T&` name is an error there.
- `a..b` and `a..=b` are range expressions. They use the same syntax as range patterns in `match`. Literal bounds take their type from the loop variable.
- There is no C-style `for (;;)`.
- While a loop holds references into a container, the container can't be changed (see [Ownership, Copies, Moves and References](../memory/ownership-and-references.md)).

### `match`
- It is an **expression**, it must be **exhaustive**, and there is **no fallthrough**.
- **Every arm ends with `,`.**
- Patterns: literals, ranges (`0..=9`), enum alternatives (`token::number(x)`, `std::ok(x)`), struct destructuring (`employee{ .age = a, .. }`), `_`, and guards (`x if x > 100`).
- **Bindings:**
  - If the matched expression is a variable, bindings are immutable references.
  - `match (mut v)` makes them mutable references (`v` must be `mut`).
  - The references point into the matched place, so a method can return one as a reference into `this` (`match (mut slot.window) { std::some(w) => return std::some(mut w), ... }`); one into a local can't leave the function.
  - If it is a temporary or `move v`, bindings own the values.
  - A binding of a borrowed value (a variable, a field) can't be moved out: `match (h.text) { std::some(t) => move t, ... }` is an error (E3032), since `h.text` would still hold the string and both would drop it. Match `move v`, a temporary (`std::take(mut h.text)`), or clone the part.

```edax
std::str label = match (code) {
    200 => "ok",
    404 => "not_found",
    _   => "other",
};

match (parse_line(line)) {                     // temporary: e is owned
    std::ok(e)    => employees.push(move e),
    std::error(_) => std::eprintln(f"skipping bad line: {line}"),
}

std::darray<employee> list = match (load(path)) {
    std::ok(l)    => move l,
    std::error(e) => {
        std::eprintln(f"error: {e}");
        return std::exit_code::failure;        // type never: fits any arm
    },
};
```

## Rationale
- **One statement without braces, with checked indentation:** forcing a block around one line adds two tokens and often a line without saying anything, and it reads worse where the body is short (`if (count == 0) return;`, a `for` over one call). The reason other languages force the block is the goto-fail bug: a second, indented line that looks like part of the `if` and isn't, and an `else` that belongs to another `if` than the one it is lined up with. Edax removes that bug instead of the short form: the compiler reads the indentation at exactly those places and refuses code whose layout disagrees with its meaning. Indentation carries no meaning of its own; it is only checked.
- **Assignment as a statement:** together with contextual bool conversion, this rules out the `if (x = 0)` bug completely.
- **No `++`/`--`:** `+= 1` already exists. One way.
- **One range syntax:** loops and patterns use the same `a..b` / `a..=b`; there is no library range type.
- **`,` after every arm:** one rule instead of "comma unless the arm is a block".
- **`else` after a call, only where it's meant:** checks that log or report a failure (`std::log::validate`, see [Logging: `std::log`](../../stdlib/logging/logging.md)) read as one statement, and the recovery is ordinary code in a block instead of an argument to a macro. Limiting it to `@std::check_result` functions keeps `if (!f())` the one way for every other call.
- **`is` in conditions:** most `match` expressions on `std::option` and `std::result` have one interesting arm. `is` writes that arm without a second pattern system: it is the same pattern and the same guard as in `match`.
