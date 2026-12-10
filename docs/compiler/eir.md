# EIR: Edax's mid-level IR

EIR sits between the checked AST and LLVM. The checker and the ownership pass decide what a program means; EIR writes that
meaning down explicitly, one function at a time: every local, every move, copy, drop and check is a statement of its own,
and control flow is a graph of basic blocks. Code generation, and the analyses that need more than LLVM can see (check
removal, generators, field-precise borrows, guaranteed moves), work on EIR instead of re-deriving the meaning from the AST.

Status: **E0 to E8e done** (see [Milestones](#milestones)). Every function and lambda is generated from its EIR; the AST
backend's function bodies and control flow are gone. A construct EIR can't express is an error (E6001) that names it.
`edaxc dump-eir <file>` prints EIR.

## Why

Today `llvm_backend.cpp` generates LLVM straight from the AST. Moves, drop flags, temporaries, implicit conversions and
checks are decided while LLVM instructions are emitted, so:
- **Checks can't be reasoned about.** An overflow or bounds check is a branch hidden in the middle of an expression's code;
  only LLVM sees it, and only after inlining. Merging `xs[i]`, `xs[i + 1]`, `xs[i + 2]` into one check, or proving `i + 1`
  can't overflow when `i < len`, needs the checks as values the compiler can look at (performance §5).
- **Generators need a state machine.** A resumable function is split at its suspension points; the locals that live across
  one go into the frame. That is a transformation of a control-flow graph with explicit locals (generators page).
- **Moves and in-place construction can't be promised.** They were true of the code edaxc generated, but nothing said so
  (performance §3, §4). Now they are: see [Built in place](#built-in-place).
- **The backend is one 570 KB file** where semantics and LLVM details are mixed.

## Shape

EIR is a control-flow graph over **places**, like Rust's MIR. It is not SSA: locals are assigned many times, and LLVM's
`mem2reg`/SROA turn them into registers. An SSA view for the optimizations that want one (check removal) is built from EIR
later (E6), not stored.

```
fn sum_to(_1: u32) -> u32 {
    let _0: u32;                // the result
    let _1: u32;                // n
    let _2: u32;                // total
    let _3: u32;                // for.end
    let _4: u32;                // for.i
    let _5: bool;
    let _6: u32;                // i

    bb0: {
        storage_live _2;
        _2 = const 0_u32;
        _3 = copy _1;
        _4 = const 0_u32;
        goto -> bb1;
    }

    bb1: {
        _5 = Lt(copy _4, copy _3);
        branch copy _5 -> [true: bb2, false: bb4];
    }

    bb2: {
        storage_live _6;
        _6 = copy _4;
        _2 = Add(copy _2, copy _6) checked;
        goto -> bb3;
    }

    bb3: {
        _4 = AddWrap(copy _4, const 1_u32);
        goto -> bb1;
    }

    bb4: {
        _0 = copy _2;
        return;
    }
}
```

### Functions and locals
- A **function** has locals, basic blocks (block 0 is the entry) and the symbol it belongs to.
- **Local 0** is the result (of type `void` in a function without one; the printer leaves it out then). Locals 1..n are
  the parameters, in order. Then the program's variables and the temporaries the lowering makes.
- A local has a type (`types::Type`, interned: EIR adds no type system of its own), a name (empty for temporaries), its
  symbol and the span of its declaration. User variables and parameters are what a debugger shows.

### Places, operands, values
- A **place** is a local or a global variable (`@std::log::active`) followed by **projections**: `.field`, `*` from a
  reference or raw pointer to what it points to, and `as alternative` from an enum to that alternative's payload.
  `_2.pos.x`, `(*_1).n` and `(_3 as some)` are places; whether the enum holds the alternative is the code's business
  (a tag test before it), as in MIR. `[index]` comes with the milestone that needs it. A reference variable, `this` and a reference field stand for the object they
  refer to: the lowering adds the `*`.
- An **operand** is `copy place`, `move place`, `const value` or `&place` / `&mut place` (the address of a place: how a
  reference is made, and `&x` giving a raw pointer). A move says the source holds nothing afterwards: reading a whole local
  that needs dropping is a move, reading anything else a copy (bit for bit, as the AST backend does).
- An **rvalue** computes a value: `use operand`, `Binary(op, a, b)` (with `checked` when it panics on overflow or division by
  zero, spec 16), `Unary(op, a)`, `Aggregate(type, operands)` (a struct literal: the fields written, in the order
  written; the others take their defaults), `cast<T>(a)` (and its variants, between numbers, `bool`, `char` and raw
  pointers), `default T`, `Call(f, operands)`, `Is(&place, alt)` (whether the enum holds `alt`: the tag, or the niche, compared),
  `alt(payload)` (an enum value), `builtin f(operands)` (one of the compiler's own functions or methods:
  `std::raw::read` / `write` / `allocate` / atomics, `p.offset(n)`, `s.length()`, the number methods; the backend's own
  code for the call runs with the operands' values; `std::print`, `println`, `eprint`, `eprintln` and `format` take no
  operands: their argument only reads, so the backend's code evaluates it, f-string holes included), `Resume(&mut g)`
  (runs the generator `g` to its next `yield`: a `std::option` of the value). A method's receiver is its first operand: the object's address. Calls are
  rvalues, not terminators: Edax panics end the program, there is no unwinding edge. A call that never returns (`never`)
  is followed by `unreachable`. A call returning a reference gives the address; the lowering keeps it in a temporary and
  uses `*` on it.

### Statements and terminators
- **Statements**: `assign place = rvalue`, `storage_live local` (where a user variable comes into scope: debug information
  starts there), `eval rvalue` (a call whose result is dropped), `check operand` (a `run_time check` of spec 23: panics
  with its message unless the operand is true; `at entry` for a function's entry checks, which name the caller's line),
  `drop place` (destroys the value; after drop elaboration also `drop place if flag`), `panic` (`expect`'s message, or
  "no match arm matched"), `note` (only with `edaxc insights`: what it reports here; nothing runs). Each carries its span; code
  generation sets the debug location from it, and checks use it for their panic messages.
- **Terminators**: `goto`, `branch operand -> [true: b, false: c]`, `return`, `unreachable`, and in a generator
  `yield _n -> [resume: b, drop: c]` (it stops, handing out what `_n` holds; see [Generators](#generators)). Block 0 of a
  generator is only `start -> [resume: b, drop: c]`.
- `&&`, `||`, `if`, `while`, `for` and `return` become blocks and terminators: nothing in EIR evaluates lazily.

### Invariants (the verifier)
`eir::verify` checks every function the lowering makes before the backend uses it. A function that fails is an internal
error: edaxc prints the problem and the EIR, and generates that function from the AST.
- every block ends in exactly one terminator, and every target is a block of the function;
- every local an operand or place names exists; a projection's field belongs to the struct its base has;
- an assignment's value has the place's type (for checked arithmetic, the operands' type), a branch's operand is `bool`;
- every block can be reached from the entry (the lowering removes the blocks after `return`, `break` and `continue`);
- a `drop if` names a bool flag local;
- a `yield` is in a generator, which has its yield local; a `Resume` takes the generator's address;
- that local 0 is assigned before each `return` is not checked yet.

## Lowering (AST → EIR)

`eir::lower(function)` walks the checked body (`compiler/src/eir_lower.cpp`). It needs the checker's results only:
expression types, the symbols names resolve to, compile-time constants. When it meets something the current milestone
doesn't cover it stops and returns the reason ("calls of methods", "values that need dropping"); the backend then
generates the function from the AST as before. Coverage is all or nothing per function, so a function is never half one
way and half the other.

The rules are the AST backend's, written once:
- **Evaluation order:** left to right, as the backend does it. Compound assignment reads the target, then evaluates the
  right side (`x += f()` reads `x` first).
- **Blocks with values:** `if` and blocks used as expressions assign their value to a temporary in each arm.
- **Conditions:** an integer or raw pointer used as a condition is compared with zero (spec 02).
- **`for` over a range:** the bounds are evaluated once; the counter steps with a wrapping add (it can't overflow: it stops
  before `hi`); `..=` keeps a "go on" flag so `0..=u8::max` ends.
- **`for` over a container** (`length()` and `operator[]`): a reference to the container is taken once, `length()` is
  called once, and the index runs from 0 with a wrapping add; the loop variable is the reference `operator[]` returns, or
  a copy of the element for a value variable (copy types only). A loop that takes the elements (`drain()`) stays on the
  AST path.
- **`for` over a stream or a generator:** `next()` (`Resume` for a generator) into a `std::option` temporary until it
  is `none`; the payload of each `some` moves into the loop variable, which the body's scope owns.
- **Compile-time values:** an expression the checker folded is a `const` operand; so are literals and `-` before an
  integer literal (`-128i8` doesn't overflow).
- **Short circuits:** `a && b` writes `a` into a bool temporary and branches on it; only then is `b` evaluated into it.

## Checks

The checks of spec 16 are statements of their own, so that an analysis can see them (E6 removes the ones it proves):
- `a + b`, `a - b`, `a * b` on integers: `_p = CheckedAdd(a, b)` gives the pair (wrapped result, overflowed);
  `assert Not(_p.1) else overflow(+, a, b)`; the value is `_p.0`.
- `a / b`, `a % b`: `assert Ne(b, 0) else division_by_zero(/)`; for a signed `/` also
  `assert Not(BitAnd(Eq(a, MIN), Eq(b, -1))) else overflow(/, a, b)`; then a `Div` / `Rem` that checks nothing.
- `a << n`, `a >> n`: `assert shift_count_in_range(<<, n)`, then the shift. `-a`: `assert Ne(a, MIN) else overflow(-, a)`.
- The assert names what the panic message shows (the operator, the operands), so the message is the one the AST
  backend gives, word for word. A mode that wraps (`overflow = wrap`) or masks shifts (`shifts = mask`, spec 24) leaves
  the operation as it was: the lowering gets the mode (`eir::Modes`).
- Bounds checks are the library's: `xs[i]` calls `operator[]` (an entry check, `run_time check (i < this.count)`), and
  `*p` / `p->x` call `operator*` of a smart pointer; both give an address the place goes through. Entry checks that read
  only the arguments are `check` statements at the call (see [Bounds checks](#bounds-checks)). User-defined operators (`==`, `<=>`,
  `+`, `+=`) are calls; `!=` negates `==`, `<` compares `<=>`'s result with 0.

## Check removal

`eir::prove_checks` (`compiler/src/eir_ranges.cpp`) runs after drop elaboration and removes the asserts it proves:
- **What it knows.** An interval per integer (up to 64 bits) and `bool` local whose address is never taken, per
  program point, and the two halves of each `CheckedAdd` pair. Assignments compute it (`+ - * / % & >>`, casts,
  comparisons that are decided, `Not`); a bool remembers the comparison it came from, and each side of a `branch`
  refines the compared locals (`i < n`: `i` is at most n's upper bound minus one; on the false side, `i >= n`).
- **Loops.** A forward dataflow to a fixed point; from the third change at a block where edges join, a bound that moves
  goes to the type's limit (widening), so it ends. A block with one way in (a loop body) is never widened: it keeps what
  the loop condition refined, so `while (i < n) { i += 1; }` proves the `+`.
- **What it removes.** An assert whose condition is true for every value left: `i + 1` after `i < n`, `x / 2`, a
  shift by a constant or by a count below the width, `(x & 15) + (x & 15)` on a `u8`. A counter bounded only by the
  number of rounds (`c += 1` in a loop) is beyond intervals: it stays (LLVM's own analysis often removes it later).
- **Reporting.** `Function::proven` lists them; `dump-eir` ends a function with them, `edaxc explain-checks` shows them
  as "proven by EIR's range analysis", `EDAX_EIR=report` gives "n of m checks proven" per function, and
  `EDAX_EIR_PROVE=off` keeps every assert.
- **Soundness.** Besides the unit tests, 500 random functions (u8 to u32, signed and unsigned, nested `if` and loops,
  every checked operator) gave the same output and the same panics with and without it, on 4 inputs each.
- **What it changes.** Over the test programs' EIR functions, 737 of 2,811 distinct checks are proven. Optimized
  binaries don't change: LLVM removed those checks too. What E6 adds is knowing it before LLVM (and in a form EIR can
  report and build on).

## Bounds checks

Spec 23 evaluates a function's entry checks at the call. EIR does that literally (E6b), so the check of `xs[i]` is in
the caller, where the loop around it is:
- **At the call.** A direct call of a function whose run_time entry checks read only its parameters, `this`, their fields
  and constants (no calls, no user-defined operators), and whose parameters are plain values or references, gets them as
  statements before it: each argument goes into a local, the condition is lowered over those locals (`this` too), and
  `check _c at the call of std::darray<u64>::[]` names the callee. The call is marked `checked before`; the backend calls
  a copy of the callee without its entry checks (`<name>.checked_before`). Generators, resumables, CPU-level versions,
  extern and abstract functions keep their checks inside.
- **The message.** The panic is the one the callee gives: the caller's line, the message built from the callee's
  parameters (the backend reads them from the locals holding the arguments), and for checks outside std the note naming
  the check.
- **Getters.** A method that only returns a field of `this` (`usize length() { return this.count; }`) is not called: its
  value is read where it is (`_3 = copy (*_4).count`).
- **What range analysis adds.** Relations between *terms*: a key plus a number. A key is a tracked local, a constant,
  or a stable place, a field of what a reference parameter refers to (`(*_1).count`) or of a local or parameter whose
  address no raw pointer, move or stored value takes (`_1.count` of a `std::span`, of a local `std::darray`); what
  a statement changes of it is forgotten there (see [What calls change](#what-calls-change)). The aliasing rule keeps such an object as it is while
  the function runs (not for a type marked `@std::interior_mutable`, and not in generators or resumables, whose caller
  runs between their steps). A copy remembers what it equals, a reference what it refers to, and the `.0` of a
  `CheckedAdd` / `CheckedSub` with a constant is its operand plus or minus it (it is read only after the assert that
  it didn't overflow). Each side of a branch on `<`, `<=`, `>`, `>=`, `==` adds facts `a + g < b`, and a query also
  goes through one key in between (`i < n`, `n <= count`: `i < count`). A comparison the facts decide is a constant;
  an unsigned `a - b` with `b <= a` known can't wrap. Proven: `for (usize i : 0..xs.length()) xs[i]`,
  `while (i < xs.length())`, `if (i < xs.length())`, `xs[i] * xs[i + 1]` after `i + 1 < xs.length()`,
  `xs[xs.length() - 1]` after `xs.length() > 0`, and a `grid::cell(x, y)` check `x < this.width && y < this.height`
  inside a loop over both.
- **What it leaves.** `xs[i]` with an index from outside; a length a call in the loop may change (`xs.pop()`). The
  condition's temporaries of a removed check go too.

## Loops checked before they run

A loop up to a bound from outside (`for (usize i : 0..n) out[i] = a[i] + b[i]`) can't be proven: `n` may be too large.
E6c checks that once, before the loop, without changing what the program does:
- **Which loops.** An innermost loop whose head (`for.cond`, `while.cond`) branches on `i < bound`, where the bound is a
  constant or a local the loop doesn't change, with one way in, no `yield`, at most 64 blocks, and bounds checks at a
  call whose container is a place outside the loop (`(*_1).count`, through the reference the loop takes again each
  round).
- **The copy.** Its blocks are copied (`for.body.checked_before`). Before the loop, one test per container
  (`loop.check_before`: `bound <= (*xs).count`, or `bound < (*xs).count` when an index is `i + 1`) chooses the copy, and
  any failing test the loop as written. Range analysis then runs again, once for all the loops copied: in a copy,
  `i < bound` and the test prove the checks. A copy where it proves none is cut off with its tests.
- **The same program.** Both ways run the same statements; the copy only lacks checks proven never to fail on it. When
  a test fails, the loop as written panics at the same index, after the same work.
- **Reporting.** `Function::hoisted` lists the checks the copy doesn't need; `dump-eir` ends with "checked before the
  loop, so not in its copy". `explain-checks` lists them as `before` ("checked before the loop: its copy runs without
  it") and counts them among the kept ones, since the loop as written has them; `@std::no_checks_left` still reports
  them.
- A run `xs[i]`, `xs[i + 1]`, `xs[i + 2]` outside a loop stays three checks: one test for all of them would have to be
  made without overflowing and give the same panic. LLVM merges them when it can.
- **Soundness.** 520 random functions (loops and `if`s over `std::darray` and `std::span` with `<`, `<=`, `!=`, `+ 1`
  bounds and shifted indexes, up to the length or to a bound from outside) panicked and printed the same with and
  without range analysis and the loops' copies.

## What calls change

Up to E9 a local or a `mut` reference parameter lent mutably anywhere (`xs[i] = v` lends `&mut xs` to `operator[]`)
was not stable at all: its length was unknown everywhere, and a loop over a local `std::darray` up to `n` kept its checks.
E10 forgets only what a statement may change, where it runs:
- **Where references point.** `Origins` follows, to a fixed point over the whole function, what each reference and raw
  pointer local may point into: a root (a stable local, or what a reference parameter refers to) and, when known, its
  first field. `&mut _1`, `&(*_2).items`, a pointer made from one (`p.offset(i)`) and a call's result its effects say
  may point into an argument all point into their root.
- **What a statement changes.** A write or `drop` through a place, a `mut` argument (mapped through the callee's
  effects), and the locals a builtin's AST code reads by name. Range analysis removes, at that statement, the facts
  about those roots and fields (`kill`); a write to `xs.items[i]` leaves `xs.count` alone.
- **Effects of a function** (`summarize_effects`, `effects_of`): per parameter, the fields of what it refers to that the
  function may change (`all` when unsure), and whether the result may point into it. They come from the callee's own
  EIR, lowered without proving its checks, cached per type context, with a guard for recursion (a function being
  summarized changes everything). `operator[] mut` of `std::darray` changes none of its fields; `push` changes
  `count`. Generators and resumables change everything.
- **Escapes.** A reference kept where it can't be followed (a struct, tuple, list, closure, callable, `std::format_args`,
  a moved value) makes its root unstable everywhere, as does a raw pointer to it. A builtin's AST code (`std::println`
  with a hole `{total(xs)}`) only changes what it reads at that statement when it can't keep a reference: its result is
  dropped or holds none, and every local it reads is a reference or holds none (only `view` types store references).
- **Proven now.** `for (usize i : 0..n) { xs[i] = xs[i] + 1.0; }` over a local or a `mut std::darray<f32>&` parameter
  runs as a copy without checks after one test `n <= xs.count`; `for (usize i : 0..xs.length())` is proven outright.
  A loop calling `xs.push(...)` or a function that does keeps its checks.
- **Soundness.** 316 random programs that end (loops over a local and a `mut` reference parameter, writes through `[]`, calls that
  keep, grow, shrink or replace the darray, also in `std::println` holes, references to elements) printed and panicked
  the same with and without range analysis, in debug and release builds.

## Built in place

What performance §3–4 promise, made by `place_result` (EIR) and the backend:
- **The returned variable.** `place_result` runs after drop elaboration: when every `_0 = copy|move _t` names the same
  local `_t` of a struct, array or tuple type, `_0` appears nowhere else, `_t` is not a parameter, not dropped, and not
  read by name by a builtin's AST code, every use of `_t` becomes `_0` and those statements go. `_t` keeps its index
  with type `void` (no slot); `_0` takes its name for the debugger.
- **The result slot is the caller's.** The backend marks `_0`'s slot `edax.result`; for a function whose large result
  goes through a pointer (`lower_aggregates`), that slot is the pointer. A `return` of what is there copies nothing.
- **A call into a place** (`in_place`): `place = f(...)` with the place a local whose address nothing takes (no `ref`
  operand, no builtin reading it by name, no entry-check binding) and that no argument names, or `(*_r).…` through
  one reference local when no argument holds a reference (`holds_no_references`). The backend computes the place first
  and marks the call `edax.in_place`; `lower_aggregates` passes the store's address as the call's result pointer.
  Calls whose old value needs dropping never take this path: the lowering builds those in a temporary, drops, moves.
- **Literals** (`built_in_place`): `place = T{...}` and `place = default T` of a struct store each field into the
  place (given operands evaluated first), and a defaulted struct field is built in its field. Not into a global.
- **Call fields of a literal** (`find_field_calls`): `_t = f(...); ...; place = T{ .x = move _t, ... }` in one block,
  `_t` an unnamed temporary used only there, the call allowed into `place.x` by the rule above, and nothing in between
  touching `place`'s local (or holding a reference, through a deref): the call writes `place.x` and the literal skips it.
- **Moves.** A large load whose one use is a store with no write in between is copied once, from the source at the
  store (`memmove`: the two may be one object).
- **Tests.** Unit tests count the `memcpy`/`memmove` in the unoptimized IR of the cases above, and check that `v =
  keep(v)` and `p.x = from(p)` keep their temporary.

## Enums and `match`

- **Values.** An enum whose payloads need no drop is copied bit for bit; one that needs a drop is owned like a struct.
  `std::some(x)` moves `x` into the payload (a reference payload, `std::option<T&>`, takes the address).
- **`match`** (spec 07, 10) tests the arms in order: each arm a chain of `Is` and comparisons (literals, ranges, fields,
  payloads) that leaves for the next arm at the first that fails; then its bindings, its guard, its body. A place is
  matched where it is: a binding copies a part that needs no drop, and otherwise refers to it (`match (mut x)`: always
  refers, so writes go to `x`). A temporary or `move x` belongs to the match: a binding takes its payload (then nothing
  of it is dropped), or the match's end drops it. After the last arm: `panic "no match arm matched"`.
- **`r?`** tests the tag; on `none` / `error` the function's result becomes `none` / `error(payload)`, every scope is
  dropped and the function returns.
- **`value_or`, `expect`** consume the receiver; `value_or` evaluates its argument first and drops whichever of the
  two is not returned (and an `error` payload). The queries (`is_some`, `is_ok`, ...) read the tag in place.
- Blocks keep a label (`arm.next`, `while.cond`, ...): the LLVM block's name, and the printer shows it.

## Ownership

Values whose type needs a destructor (spec 12) are moved and dropped explicitly, with the AST backend's rules:
- **Scopes.** Each block, loop body and the function's parameters are a scope with the locals it owns, in the order they
  took their values. A variable joins after its initializer's temporaries, so it is dropped before them. The end of a
  scope drops them last first; `return` drops every scope's, `break` and `continue` those from the loop's scope inwards.
- **Temporaries** are dropped at the end of their statement, last made first; those of a variable's initializer last until
  the end of the block, unless the variable is a number, `bool` or `char` (they may be borrowed from). A value nobody
  takes (`make();`) is dropped at once. A loop condition that makes one is not in EIR yet.
- **Moves.** Passing a whole local by value, returning it, storing it into a variable or field, or using it as a block's
  value moves it (`move _3`). Assigning to a place that holds a value drops the old one after the new one is computed.
- **Drop elaboration** (`eir::elaborate_drops`). The lowering drops every owned local wherever its scope says, without
  asking whether it still holds a value. A forward dataflow pass then finds, for each `drop`, whether the local holds a
  value on every path (the drop stays), on none (it goes) or on some: only then does the local get a bool flag
  (`drop.name`), set where it takes a value and cleared where it moves, and the drop becomes `drop _3 if _9`. Most
  functions need no flag at all; the AST backend keeps one for every owned local.

## Generators

A function returning `generator<T>` (functions/generators.md) is lowered like any other, with three differences:
- Its result is `void`; a **yield local** of type `T` is added after the parameters.
- Block 0 is only `start -> [resume: bb1, drop: bb2]`: calling the generator runs nothing.
- `yield v;` evaluates `v` into the yield local, then ends the block with `yield _n -> [resume: b, drop: c]`. Block `b`
  continues the statement (its temporaries end there); block `c` drops everything alive at that point, as a `return`
  would, and returns. Drop elaboration treats both edges as ordinary edges, so a flag is added only where a local is
  alive on some paths into a yield and not on others.

`return;` and the end of the body end the generator. Everything else (ownership, checks, check removal) is unchanged, and a
generator's body must be in EIR: a construct EIR doesn't cover yet is an error there (E6001, naming the construct).

**The frame.** `eir::frame_locals` picks what the generator's value holds: the parameters, the program's variables, every
local whose address is taken, and every local live at the start of a block a `yield` goes to (backward liveness over the
graph). Temporaries that live inside one stretch between yields are stack slots of the resume function. The value is
`{ u32 resume point, the frame locals... }`, sized and laid out when code generation reaches the generator
(`TypeContext::set_generator_frame`).

**The functions.** Code generation makes three:
- the generator itself: stores the parameters into a frame and returns it, waiting at its start (resume point 0);
- `<name>.resume(frame, destroy) -> std::option<T>`: the EIR body over the frame. Its entry switches on the resume point:
  point 0 enters block 0 (whose `start` goes to the body, or to its drop path when destroying), point k a small block
  that goes to the k-th yield's resume or drop target. A `yield` stores k + 1 and returns `some(value)`; a `return`
  stores the "ended" point (`0xffffffff`) and returns `none`; the switch's default (ended) returns `none`;
- `<name>.resume.drop(frame)`: `resume(frame, true)`, the generator type's destructor. It drops what is alive where the
  generator waits: nothing once it has ended, the parameters when it never started.

**Addresses of itself.** A frame may hold the address of its own part: a loop over a local container keeps a reference to
it, an inner generator borrows a local list. `eir::holds_own_addresses` finds such generators (an address of a frame local
flowing, through copies and calls, into a local that is live across a yield). Their frame gets one more field: where the
generator was when it last resumed. Resuming it anywhere else panics ("was moved after it started"); before the first
`next()`, and after it has ended, it may move freely. Generators without such addresses move like any value.

## Resumable functions

A function returning `resumable<T>` (functions/generators.md, rule 2) is a generator turned around: it is **polled**, it
stops where something it awaits isn't ready, and it gives its result when it returns. In EIR (`Function::is_resumable`):
- Its result local 0 is `T`, as in an ordinary function; there is no yield local. A **waker local** (`mut std::waker&`)
  follows the parameters. It is not part of the frame: every poll brings its own, and the entry of the poll function
  stores it there.
- Block 0 is `start -> [resume: bb1, drop: bb2]`, as for a generator: calling it runs nothing.
- `await v` makes `v`'s address (a place is polled where it is; a temporary belongs to the statement, dropped at its end
  or on a drop path), then loops:
  ```
  bb_poll (await.poll): {
      _p = T::poll(&mut (*_v), copy _waker);      // or Poll(&mut (*_v), copy _waker) for an awaited resumable
      _r = Is(&_p, some);
      branch copy _r -> [true: bb_ready, false: bb_wait];
  }
  bb_wait (await.wait): { await -> [resume: bb_resume, drop: bb_drop]; }   // stop; when polled again: poll again
  bb_ready (await.ready): { _x = move (_p as some); ... }
  ```
  The suspension is the generator's `yield_` terminator; the drop path's `return` is marked `dropped`.
- `r.poll(mut w)` (and an awaited resumable) is `Rvalue::resume` with the waker as its second operand.

Code generation shares the generators' (`<name>.poll(frame, destroy, waker) -> std::option<T>`, the same frame and
resume points, the same "moved after it started" check). The differences: a suspension stores its resume point and
returns `none`; a `return` stores "ended" and returns `some(result)`, while the end of a drop path returns `none`; polling
an ended resumable panics ("resumable 'f' was polled after it finished"), destroying it does nothing.

## Lambdas

A lambda (spec 18) is a value, its closure, and a body that is a function of its own (E8a):
- **The closure.** `_4 = Closure(copy _1, &mut _3)`: one operand per capture, in order: a copy (`[x]`), a move
  (`[move x]`: drop elaboration sees it), an address (`[&x]`, `[mut &x]`) or the value of an init capture
  (`[n = 0u32]`). A closure whose captures need no drop is copied bit for bit; one that owns a capture (a
  `std::string` moved in) is owned and dropped like a struct.
- **Its body.** `eir::lower_lambda`: local 1 refers to the closure (`mut` when a capture is `mut`), the parameters
  follow. A capture is a place in the closure, `(*_1).0`, or through it for a reference capture, `(*(*_1).1)`. The
  backend still lets the AST code it runs (panic messages, `std::print`) read a capture where it is.
- **Calls.** `CallLambda(&_4, args)` passes the closure's address first; inside a template, `f(x)` on a `F` that is a
  lambda type is the same call. `CallValue(f, args)` calls a `std::fn_ptr` (its value) or a `std::function` /
  `std::inline_function` (its address; a temporary one is dropped after the statement).
- **To a callable.** `cast<std::function<u32(u32)>>(_2)` makes a `std::function` (captures on the heap), a
  `std::inline_function` (in place) or a `std::fn_ptr` (no captures) of a closure; a `std::function` is owned.
- `dump-eir` prints each lambda's body after the function it is in: `fn lambda at 11:16 in sum_with(...)`.
- **Casts** (E8a too): a distinct type to its value and back (`cast<f32>(r)` of a `std::math::radians`), a tag enum to
  its number, and `cast::reinterpret` between raw and function pointers (functions loaded by name: Vulkan, C
  libraries).
- **What it changed.** See [Coverage](#coverage): the programs' own functions went from 487 to 553 (most stopped only at
  a lambda or a call of one), and 82 of their 83 lambdas are in EIR.

## Arrays, lists and helpers

E8b:
- **Arrays.** A raw array (`std::raw::array<T, N>`, the field of `std::array`) is plain when its elements are, owned
  when they need dropping; so `std::array` values, results and variables are in EIR. Indexing stays `operator[]`, whose
  check range analysis proves for a constant index below `N`.
- **Lists.** `_0 = std::array<u32, 3> [const 1_u32, const 2_u32, const 3_u32]`: one value of the list's type (a
  `std::array`, a raw array, a `std::span` / `std::span_mut`) from its elements' operands. The backend lays them out
  as the AST backend does: static data when they are all constants, else a temporary array in the frame for a span.
- **The compiler's own helpers.** `std::raw::copy` and the futexes join the raw built-ins; `std::bit_cast`,
  `std::trailing_zeros` & co., `std::checked_*` and `std::saturating_*` are built-ins over their arguments' values.
  A `std::str` method (`s.starts_with(x)`, `byte`, `slice`, `parse`, ...) is a call of its library function with the
  text first.
- **`clone()`** of a value that needs no drop is a copy; of one that does, `Clone(&x)` (the backend's clone of the
  type: a class's `clone()`, a struct's or enum's parts).
- **Range analysis** also names the fields of a local whose parts are never written, lent mutably or moved (a
  `std::span` local): a new value of the whole local forgets what was known about it.

## The rest of the language

E8c:
- **Methods that consume `this`** (spec 06). The method's `this` is still local 1, a reference, and the body starts
  with `self = move (*_1)`: the object is the method's local from there on, dropped last unless it is moved away
  (`return this;`, a call of another consuming method). The caller moves the object into a local nobody drops and
  passes its address; through a pointer (`p->finish()`) it stays on the AST path. A consuming call inside an argument
  of `std::print` & co. keeps the caller on the AST path too (that code can't tell EIR the object moved).
- **Tuples.** `(a, b)` is `Rvalue::Kind::tuple`; `p.0` an element projection. Plain when every element is, owned when
  one needs dropping.
- **Destructuring.** `auto (a, b) = pair();` puts the tuple in a local nobody drops and moves each element into its
  variable; a `_` element that needs dropping is dropped there. Over a container's elements (`for (auto (a, b) : xs)`)
  the names are references into the element.
- **`for compile_time`** runs the checked copies the checker made one after the other; `break` leaves them,
  `continue` goes to the next copy. Reflection: `f.get(value)` (also `f.get(mut value) = 0`) is the field's place;
  `a.is(value)` an `Is` test, `a.get(value)` a `std::option` of a reference to the payload, `a.make(p)` the alternative.
- **A defaulted `operator==`** is `Equal(&a, &b)`: the backend compares field by field (`!=` negates it).
- **Implicit conversions.** `convert<T>(x)`: a string literal to a `std::string` (`std::string::from`), a smart
  pointer to one of a base or an interface, a distinct type's value. A constant operand is the value before EIR's
  conversion (the backend reads it without the AST's).
- **`std::format_args`** (spec 19): an f-string passed unformatted is `FormatArgs(the f-string)`, the AST backend's
  writer function and the addresses of the locals its holes read (in a lambda, of its captures). Its holes must only
  read. The value is plain: passed, moved and given to `std::print` like any other.
- **Cost.** Range analysis keeps state only for the locals it tracks (numbers, the pairs of checked arithmetic,
  references), walks blocks in reverse postorder, and copies all the loops worth copying (see [Loops checked before
  they run](#loops-checked-before-they-run)) before one more run, cutting off the copies that proved nothing. With
  that, building `std_ui_tables` takes 2.0 s of CPU with EIR and 1.6 s without.

## Dynamic dispatch and SIMD

E8d:
- **Classes with a base or a vtable** are values like structs: plain when every field (the bases' too) is and no class
  in the chain has a destructor, owned otherwise. A struct literal names the bases' fields too; the backend writes the
  vtable pointer.
- **Virtual calls.** `a.legs()` on a class with a vtable is a call marked `virtual` (`Rvalue::dispatch`), the object's
  address first. The backend calls the only implementation directly when no class overrides the method (spec 34 §8),
  else the one in the object's vtable; a method that isn't virtual is called directly. A virtual call's entry checks
  stay in the method (the override's are the ones that count).
- **Interface references** (`I&`, an object address and a table) are plain values: a parameter, local, result or
  field (of a `view` struct) holds one. An object becomes one as a `ref` operand of the interface type, for which the
  backend adds the class's table; one interface becomes another by a `convert` (the other table). `w.weight()` on one
  is a call marked `through the table`: the backend loads the method from the table, or calls the only implementation
  directly. `p->m()` and `(*p).m()` on a smart pointer to an interface (`std::unique_ptr<I>`) go through its
  `operator*`.
- **SIMD.** Vectors and masks are plain values. An operator on them (`v * w`, `-v`, a lane `v[i]`, a cast between
  vector types) is a `simd(...)` built-in: the backend generates it from the expression with its operands' values,
  with the lane rules and checks of the AST backend. So are `f32x8::splat(x)`, the vector methods, the span loads and
  stores, `std::simd::` intrinsics and list literals of vector type.
- **What stays.** `cast::dynamic` and `@std::dispatch_hint`; `@std::simd::must_vectorize` functions (E8e).

## The last constructs

E8e:
- **What only reads, the AST code computes.** An expression EIR has no lowering for that only reads (no moves, no
  control flow, no wrapped body, a value that isn't a reference) is a `Computed(...)` built-in: the lowering rolls back
  what it started, and the backend generates the expression from the AST with the locals where EIR keeps them. Its
  `reads` are the locals it reads, which the range analysis forgets and `remove_unread` keeps. The holes of
  `std::print` & co. that don't only read are evaluated by EIR first and handed over as values.
- **Errors and panics.** `map_error` / `or_error` on `std::result` and `std::option`, `expect` on `void` results,
  `value_or` of references, `std::panic` (a built-in of type `never`), functions returning `never`.
- **References to the value of `if` / `match`** (`u32& r = if (c) { a } else { b };`): each branch stores the address
  of the place it names into one local; the reference is through it.
- **Casts.** `cast::checked` and the casts of distinct types are built-ins on the underlying value; `cast::dynamic`
  compares the object's table (`by_address`). Distinct-type arithmetic (`d + e`, `-d`, `d += e`) works on the
  underlying values.
- **Assignments.** `x += y` through a user `operator+` is `x = x + y` (the old value dropped after the new one is made).
- **Wrapped bodies** (`std::meta::wrapped_body()`, annotations section 8): the function's own body is lowered in
  place; its `return` and `?` store the body's value into a local and go on after it, dropping only the body's scopes.
- **Loops that take a container's elements** (`for (std::string s : names())` over a temporary): the container moves
  into its `drain()`, and the loop runs over the stream it gives.
- **Patterns and tuples.** Tuple patterns in `match` (`(0, _)`); `for ((std::string& name, u32 n) : pairs)` with copy
  bindings next to references; tuples of references (`(mut T&, U&)`, an address per element) as results and
  destructured; `clone()` of a tuple.
- **Unions** are plain values when their members are; every member is at the start.
- **`@std::dispatch_hint<T>`**: the call carries the hinted class (`hinted T` in the printout); the backend compares the
  object's table with T's and calls T's implementation directly when they match.
- **`@std::simd::must_vectorize`**: the back edge of a `for` over a range or a container is marked
  (`Terminator::back_edge`); the backend tags it for the vectorizer check.
- **Insights from EIR.** With `edaxc insights`, the lowering writes `note` statements in the program's order: code
  that may not run or repeats, named locals that own a value, calls, moves, copies, conversions, conditions and the
  named locals each scope end drops. The backend reads them after generating the function (copies made for loops that
  run checked before keep one), so insights describe the code EIR makes: a check the range analysis proved is not a
  "can panic", a drop after a move that always happens is not shown, the stack frame counts EIR's locals, a call that
  goes to one implementation names it.

## Interface templates

E9 is a language feature more than an EIR one; EIR needed little for it:
- **Interface references to generators.** A generator's value referred to as a `std::sequence<T>` (a resumable's as a
  `std::awaitable<U>`) is a `ref` operand of the interface type like a struct's; the backend's table for it has the
  generator's drop, no type id, and a thunk that resumes it (`evens.resume.next`). Interfaces those can be are never
  devirtualized: the generators implementing them are not among the program's types.
- **`for` and `await` through a table.** `for (u32 x : s)` over a `std::sequence<T>&` and `await a` on a
  `std::awaitable<U>&` call `next` / `poll` as an interface call.
- **Loop conditions with temporaries that need dropping** (`while (s.pull().is_some())`): the condition has a scope of
  its own, dropped before the branch, on each test.

## Code generation (EIR → LLVM)

In `llvm_backend.cpp`, next to the AST path (`gen_function_eir`), reusing the backend's helpers so that the result is the
same program: `arith` (checked arithmetic with the exact panic messages), `compare_op`, `check`, `loc_global`, debug
information (`debug_at`, `debug_variable`), alias scopes, float modes, the call-site variants of functions with entry
checks.
- Each local is an `alloca` in the entry block; places are GEPs; operands are loads. Optimized builds see the same code
  after SROA; unoptimized builds have a few more loads and stores.
- Each EIR block is one LLVM block, made when first needed and numbered in the order the lowering made them, which is
  the AST backend's order: LLVM's block placement then lays the code out the same (an EIR-first order cost
  `std::str::split` 5% in E3's first try).

Expressions that only read and have no lowering of their own, and the built-ins whose code is the AST backend's
(`simd(...)`, the f-string writers), are generated by the backend's expression code (`gen_expr`) with the operands EIR
computed. The backend's function bodies, statements and control flow (blocks, `if`, `match`, loops, `return`, `?`,
wrapped bodies) are gone: EIR is the only path.

## Migration

- **Per function, with a fallback (until E8e).** The backend asked `eir::lower` first; a function it couldn't express was
  generated from the AST. Since E8e there is no fallback: such a function is error E6001, naming the construct.
  `EDAX_EIR=report` prints, per function, how many of its checks the range analysis proved.
- **The suite stays green at every step.** Each milestone extends what lowers and is done when the whole test suite passes
  with EIR on and the benchmarks are not slower.
- **When coverage is complete** (E8e), the AST function bodies and control flow in the backend are deleted and the backend
  only lowers EIR. Its expression code stays for what EIR hands to it (see [Code generation](#code-generation-eir--llvm)).

### Coverage

Measured over the programs of `tests/action/run` with `EDAX_EIR=report` (245 of them until E6, 247 with E7's
generator tests, 253 with E8a, 256 with E8c, 257 with E8d, 259 with E8e; lambdas not counted: 84 of 84 are in EIR after
E8c):

| After | The programs' own functions | Library functions (distinct) |
|---|---|---|
| E1 | 38 of 778 | 134 of 5,706 |
| E2 | 145 of 778 | 1,793 of 5,706 |
| E3 | 210 of 778 | 3,407 of 5,706 |
| E4 | 256 of 778 | 4,115 of 5,706 |
| E5 | 281 of 778 | 4,532 of 5,706 |
| E7 | 487 of 788 | 4,719 of 5,706 |
| E8a | 553 of 817 | 5,061 of 5,709 |
| E8b | 617 of 817 | 5,314 of 5,662 |
| E8c | 747 of 850 | 5,467 of 5,632 |
| E8d | 788 of 867 | 5,496 of 5,617 |
| E8e | 874 of 874 | 5,473 of 5,473 |

E7 added `std::print` & co., `std::format` and `for` over containers and streams, which generators need inside them.
After E8e every function of these programs, of `tests/action`, `tests/feature`, the course, the examples and the
benchmarks is in EIR.

## Tools

- `edaxc dump-eir <file> [function]`: the EIR of the entry module's functions and methods, or the reason a function isn't
  in EIR yet (with its line and column).
- `EDAX_EIR=report edaxc build ...`: every function, with how many of its checks were proven.
- Unit tests build small functions and check the printed EIR; action tests compare `dump-eir` output.

## Milestones

| | Milestone | What lowers / what it enables | Status |
|---|---|---|---|
| E0 | Design, data structures, printer, verifier | this page; `eir.hpp`, `eir.cpp` | done |
| E1 | Scalars and control flow | numbers, `bool`, `char`; locals, assignment, compound assignment; arithmetic, comparisons, `&&`/`||`, `!`, `-`, `~`, casts; `if`/`else` (values too), `while`, `for` over integer ranges, `break`, `continue`, `return`; calls of free functions with value parameters; plain-data structs (literals, `default`, fields, field assignment) | done |
| E2 | References, methods, pointers | `this` and methods (not virtual, not consuming `this`), static methods; reference variables, parameters and results, `&place` operands and `*` projections (a derived object referred to as its base); raw pointers (copies, `==`, `!=`, `nullptr`, conditions, `*p`, `p->x`, `&x`, casts); `std::str` values and literals (`==`, `<`, ...); enums without payloads (alternatives, `==`); global variables as places; `run_time check` statements and entry checks (the call-site variants too); calls of `extern` functions | done |
| E3 | Ownership | values that need dropping: `drop` statements, moves as `move` operands, drop flags only where the dataflow pass needs them (drop elaboration); temporaries' lifetimes; destructors' bodies; `std::string` → `std::str`; reference fields in struct literals; compile-time parameters; the compiler's raw, pointer, `std::str` and number built-ins | done |
| E4 | Enums and `match` | enums with payloads (values, owned ones too), `as alternative` projections, `Is` tag tests, `match` with literal, range, alternative, struct and binding patterns and guards, `std::option` / `std::result` (`?`, `value_or`, `expect`, the queries); also classes of plain data (`std::span`), function pointers as values, compile-time values of any kind | done |
| E5 | Explicit checks | overflow, division and shift checks as `assert` statements with their messages (`CheckedAdd` pairs, unchecked `Div` / shifts after them, tuple element projections); indexing through `operator[]`, `operator*` and `->` of smart pointers, user-defined operators | done |
| E6 | Check removal | interval analysis with branch refinement and widening; proven asserts removed and reported (`dump-eir`, `explain-checks`, `EDAX_EIR=report`) | done |
| E6b | Bounds checks | entry checks at the call (`operator[]`'s bounds check too) and calls of the copy without them; getters read in place; relations over stable places in range analysis, which proves the index of loops over a length (see [Bounds checks](#bounds-checks)); no widening in loop bodies | done |
| E6c | Offsets and loops checked before they run | relations with offsets (`xs[i + 1]` after `i + 1 < n`, `xs[len - 1]`), through one key in between; `a - b` with `b <= a`; innermost loops up to a bound from outside run as a copy without bounds checks when a test before them holds (see [Loops checked before they run](#loops-checked-before-they-run)); runs outside loops stay with LLVM | done |
| E7 | Generators | `generator<T>` functions, `yield`, `next()` and `for` over them; the frame of the locals live across yields, the resume function, drops where a generator waits, the check for one moved after it started (see [Generators](#generators)); also `for` over containers and streams, `std::print` & co. and `std::format` | done |
| E7b | Resumable functions | `resumable<T>`, `await` (on a resumable or any value with `std::option<T> poll(mut std::waker& w) mut`), `std::waker`, `r.poll(mut w)`; on the generators' frames (see [Resumable functions](#resumable-functions)) | done |
| E8a | Lambdas and function values | closures (every capture kind, owned ones dropped), lambda bodies as EIR functions, calls of lambdas, `std::fn_ptr` and `std::function`, lambdas to callables; casts of distinct types, tag enums and function pointers (see [Lambdas](#lambdas)) | done |
| E8b | Arrays and the compiler's own helpers | raw arrays and `std::array` values, list literals (arrays, spans); `std::raw::copy`, futexes, `std::bit_cast`, bit counts, `checked_*` / `saturating_*`; the `std::str` methods; `clone()` (see [Arrays, lists and helpers](#arrays-lists-and-helpers)) | done |
| E8c | The rest of the language | methods that consume `this`, tuples and destructuring, `for compile_time` and reflection (`f.get`, `a.is` / `a.get` / `a.make`), defaulted `==`, implicit conversions, `std::format_args`; range analysis made cheaper for large functions (see [The rest of the language](#the-rest-of-the-language)) | done |
| E8d | Dynamic dispatch and SIMD | classes with a base or a vtable as values, virtual calls, interface references and calls (fields, smart pointers, between interfaces), SIMD vectors, masks and their operators (see [Dynamic dispatch and SIMD](#dynamic-dispatch-and-simd)) | done |
| E8e | The AST backend goes | what is left (`map_error` / `or_error`, `std::panic`, references to the value of `if` / `match`, arguments of `std::print` that don't only read, `cast::checked` / `cast::dynamic`, `@std::dispatch_hint`, wrapped bodies, loops that take a container's elements, tuple patterns, tuples of references, unions); insights and `@std::simd::must_vectorize` from EIR; every function from EIR; the AST function bodies and control flow deleted (see [The last constructs](#the-last-constructs)) | done |
| E9 | Interface templates | `template<type T> interface I`: instances implemented by types and type templates, extending each other, defaults with the instance's types, deduction from the implemented instance; generators as `std::sequence<T>` and resumables as `std::awaitable<U>` (interface references through a table of their own, `for` and `await` through the table), `std::boxed_generator<T>` and `std::boxed_awaitable<T>`, generators and resumables calling themselves through a box (see [Interface templates](#interface-templates)) | done |
| E10 | What calls change | where references and pointers point (`Origins`), what each statement changes, effect summaries of callees; stable locals and `mut` reference parameters forgotten only where something changes them; `explain-checks` shows checks a loop's copy runs without as `before` (see [What calls change](#what-calls-change)) | done |
| E11 | Built in place | the returned variable as the result (`place_result`), the result slot as the caller's pointer, calls into the place they initialize or are assigned to, literals field by field, call fields of a literal, a move as one copy (see [Built in place](#built-in-place)) | done |

E2 was planned as ownership and E3 as references and methods; they swapped places, because almost every value that needs
dropping is used through methods, and methods over plain data (`std::math`, most of the library's helpers) need no drops.

Guarantees that become statements of the documentation along the way: moves are byte copies (E3), values are built in
place (E2, E3), checks are removed only when proven (E6).
