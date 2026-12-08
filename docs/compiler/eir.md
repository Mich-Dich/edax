# EIR: Edax's mid-level IR

EIR sits between the checked AST and LLVM. The checker and the ownership pass decide what a program means; EIR writes that
meaning down explicitly, one function at a time: every local, every move, copy, drop and check is a statement of its own,
and control flow is a graph of basic blocks. Code generation, and the analyses that need more than LLVM can see (check
removal, generators, field-precise borrows, guaranteed moves), work on EIR instead of re-deriving the meaning from the AST.

Status: **E0 to E6 done** (see [Milestones](#milestones)). Functions EIR can express go through it; the others still
take the AST backend. `EDAX_EIR=off` turns EIR off, `edaxc dump-eir <file>` prints it.

## Why

Today `llvm_backend.cpp` generates LLVM straight from the AST. Moves, drop flags, temporaries, implicit conversions and
checks are decided while LLVM instructions are emitted, so:
- **Checks can't be reasoned about.** An overflow or bounds check is a branch hidden in the middle of an expression's code;
  only LLVM sees it, and only after inlining. Merging `xs[i]`, `xs[i + 1]`, `xs[i + 2]` into one check, or proving `i + 1`
  can't overflow when `i < len`, needs the checks as values the compiler can look at (performance §5).
- **Generators need a state machine.** A resumable function is split at its suspension points; the locals that live across
  one go into the frame. That is a transformation of a control-flow graph with explicit locals (generators page).
- **Moves and in-place construction can't be promised.** They are true of the code edaxc generates, but nothing says so
  (performance §3, §4).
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
  code for the call runs with the operands' values). A method's receiver is its first operand: the object's address. Calls are
  rvalues, not terminators: Edax panics end the program, there is no unwinding edge. A call that never returns (`never`)
  is followed by `unreachable`. A call returning a reference gives the address; the lowering keeps it in a temporary and
  uses `*` on it.

### Statements and terminators
- **Statements**: `assign place = rvalue`, `storage_live local` (where a user variable comes into scope: debug information
  starts there), `eval rvalue` (a call whose result is dropped), `check operand` (a `run_time check` of spec 23: panics
  with its message unless the operand is true; `at entry` for a function's entry checks, which name the caller's line),
  `drop place` (destroys the value; after drop elaboration also `drop place if flag`), `panic` (`expect`'s message, or
  "no match arm matched"). Each carries its span; code
  generation sets the debug location from it, and checks use it for their panic messages.
- **Terminators**: `goto`, `branch operand -> [true: b, false: c]`, `return`, `unreachable`.
- `&&`, `||`, `if`, `while`, `for` and `return` become blocks and terminators: nothing in EIR evaluates lazily.

### Invariants (the verifier)
`eir::verify` checks every function the lowering makes before the backend uses it. A function that fails is an internal
error: edaxc prints the problem and the EIR, and generates that function from the AST.
- every block ends in exactly one terminator, and every target is a block of the function;
- every local an operand or place names exists; a projection's field belongs to the struct its base has;
- an assignment's value has the place's type (for checked arithmetic, the operands' type), a branch's operand is `bool`;
- every block can be reached from the entry (the lowering removes the blocks after `return`, `break` and `continue`);
- a `drop if` names a bool flag local;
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
- Bounds checks are the library's: `xs[i]` calls `operator[]` (a `run_time check` in its body), and `*p` / `p->x` call
  `operator*` of a smart pointer; both give an address the place goes through. User-defined operators (`==`, `<=>`,
  `+`, `+=`) are calls; `!=` negates `==`, `<` compares `<=>`'s result with 0.

## Check removal

`eir::prove_checks` (`compiler/src/eir_ranges.cpp`) runs after drop elaboration and removes the asserts it proves:
- **What it knows.** An interval per integer (up to 64 bits) and `bool` local whose address is never taken, per
  program point, and the two halves of each `CheckedAdd` pair. Assignments compute it (`+ - * / % & >>`, casts,
  comparisons that are decided, `Not`); a bool remembers the comparison it came from, and each side of a `branch`
  refines the compared locals (`i < n`: `i` is at most n's upper bound minus one; on the false side, `i >= n`).
- **Loops.** A forward dataflow to a fixed point; from the third change at a block on, a bound that moves goes to the
  type's limit (widening), so it ends.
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
  report and build on); merging and hoisting bounds checks (`xs[i]`, `xs[i + 1]`) needs `operator[]`'s check visible
  where it is called, which is E6b.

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

A function takes the AST path when insights are being collected for it (`edaxc insights` reports what the AST backend
does), when it is `@std::simd::must_vectorize` (loop tagging) or when it has versions (`@std::target_versions`; each
version is generated on its own).
These move to EIR in later milestones.

## Migration

- **Per function, with a fallback.** The backend asks `eir::lower` first; a function it can't express is generated from
  the AST. `EDAX_EIR=off` sends every function down the AST path, `EDAX_EIR=report` prints, per function, which path it
  took and why (for finding the next construct to cover).
- **The suite stays green at every step.** Each milestone extends what lowers and is done when the whole test suite passes
  with EIR on and the benchmarks are not slower.
- **When coverage is complete** (E8), the AST expression code in the backend is deleted and the backend only lowers EIR.

### Coverage

Measured over the 245 programs of `tests/action/run` with `EDAX_EIR=report`:

| After | The programs' own functions | Library functions (distinct) |
|---|---|---|
| E1 | 38 of 778 | 134 of 5,706 |
| E2 | 145 of 778 | 1,793 of 5,706 |
| E3 | 210 of 778 | 3,407 of 5,706 |
| E4 | 256 of 778 | 4,115 of 5,706 |
| E5 | 281 of 778 | 4,532 of 5,706 |

What keeps the others on the AST path, most often first: the compiler's other built-ins (`std::print`, `std::format`,
f-strings), calls of function values and lambdas (E8), `for` over containers, implicit conversions (`literal →
std::string`, upcasts), `for compile_time`, casts of other types, destructuring, methods that consume `this`, tuples.

## Tools

- `edaxc dump-eir <file> [function]`: the EIR of the entry module's functions and methods, or the reason a function isn't
  in EIR yet (with its line and column).
- `EDAX_EIR=report edaxc build ...`: which functions took which path.
- `EDAX_EIR_LIMIT=n`: only the first n functions EIR covers are generated from it, for finding a function whose EIR code
  is wrong by bisection.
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
| E6b | Bounds checks | inline `operator[]` (and other small library functions) into EIR, so that bounds checks are asserts at the call; merge `xs[i]`, `xs[i + 1]`; hoist a loop's checks out of it (performance §5) | planned |
| E7 | Generators and resumables | suspension points, the frame of locals live across them, the state machine (generators page) | planned |
| E8 | The rest, then the AST backend goes | lambdas, interfaces and virtual calls, SIMD, the compiler's other built-ins, methods that consume `this`, compile-time `for`, insights from EIR; delete the AST expression code | planned |

E2 was planned as ownership and E3 as references and methods; they swapped places, because almost every value that needs
dropping is used through methods, and methods over plain data (`std::math`, most of the library's helpers) need no drops.

Guarantees that become statements of the documentation along the way: moves are byte copies (E3), values are built in
place (E2, E3), checks are removed only when proven (E6).
