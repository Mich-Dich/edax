#pragma once
// EIR, Edax's mid-level IR (docs/compiler/eir.md): one function as a control-flow graph of basic
// blocks over places. Every local, move, copy and call is explicit; `&&`, `||`, `if`, loops and
// `return` are blocks and terminators. The LLVM backend generates the functions EIR can express
// from it and the others from the AST.
//
// No LLVM here: the front end, the driver (`edaxc dump-eir`) and the unit tests use it too.

#include "edax/ast.hpp"
#include "edax/source.hpp"
#include "edax/symbols.hpp"
#include "edax/types.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace edax::eir {

using LocalId = std::uint32_t;
using BlockId = std::uint32_t;

// A variable of the function: the result (local 0), a parameter, a variable of the program or a
// temporary of the lowering.
struct Local {
    const types::Type*  type = nullptr;      // void for the result of a function without one
    std::string         name;                // empty for temporaries
    const sema::Symbol* symbol = nullptr;    // the program's variable or parameter, if any
    Span                span;                // where it is declared
    bool                is_param = false;
    bool                is_this  = false;    // a method's receiver (local 1): a reference to the object
    bool                owned    = false;    // its type needs a destructor: it is dropped when it holds a value
};

// A step from an object to a part of it, from a reference or raw pointer to what it points to, or
// from an enum to the payload of one of its alternatives (`(_3 as some)`: whether the enum holds
// that alternative is the code's business, as in MIR).
struct Projection {
    enum class Kind { field, deref, payload, element };
    Kind                kind  = Kind::field;
    const sema::Symbol* field = nullptr;     // `.field`; payload: the alternative
    const types::Type*  type  = nullptr;     // the type of the part, or of the object pointed to
    unsigned            index = 0;           // element: `.0`, `.1` of a tuple
};

// A local or a global variable, or a part of one, or what one points to: `_2.pos.x`, `(*_1).n`, `@std::log::active`.
struct Place {
    LocalId                 local = 0;
    const sema::Symbol*     global = nullptr;        // a global variable instead of a local
    const types::Type*      global_type = nullptr;   // its type
    std::vector<Projection> projections;
    const types::Type*      type = nullptr;  // the type of the whole place (the last projection's)
};

// A value known when compiling: the expression the checker folded (or a literal), or a number the
// lowering made itself (`expr` null: a for-loop's step, the zero a condition compares with).
struct Constant {
    const types::Type* type = nullptr;
    const ast::Expr*   expr = nullptr;
    u128               bits = 0;
};

// A value: a copy of what a place holds, a constant, or the address of a place (`&_2.x`, how references are made).
struct Operand {
    enum class Kind { copy, move, constant, ref };
    Kind               kind = Kind::constant;
    Place              place;               // copy, move, ref
    Constant           constant;            // constant
    const types::Type* ref_type = nullptr;  // ref: the reference type (`mut T&` or `T&`), or the raw pointer type of `&x`

    [[nodiscard]] const types::Type* type() const;
};

// A computation whose value goes into a place (or nowhere, for `eval`).
struct Rvalue {
    enum class Kind {
        use,         // operands[0]
        binary,      // operands[0] op operands[1]: checked as spec 16 requires (overflow, division) unless
                     // `unchecked` (the lowering wrote the checks out as `assert`s before it)
        checked,     // `CheckedAdd(a, b)`: the pair (a op b wrapped, whether it overflowed), for + - *
        unary,       // unary_op operands[0]: negate, logical_not (on a bool), bit_not
        aggregate,   // a struct value: operands[i] goes into fields[i]; the other fields take their defaults
        default_,    // `default` of `type`
        cast,        // `cast<type>(operands[0])`, `cast::truncate<type>(...)`, ... between numbers, `bool` and `char`
        call,        // callee(operands...)
        tag_is,      // whether the enum operands[0] (a `ref` to it) holds `alternative`: a bool
        alternative, // the enum value `alternative`, with operands[0] as its payload if it carries one
        builtin,     // one of the compiler's own functions or methods (`std::raw::write`, `p.offset(n)`,
                     // `x.max(y)`): `builtin_call`, with its receiver and arguments' values in operands
        resume,      // `g.next()`: runs the generator operands[0] (a `mut` reference to it) to its next `yield`;
                     // a `std::option` of what it yields, `none` once it has ended. A resumable's
                     // `poll`: operands[1] is the waker; `some` of its result once it returns
        closure,     // the value of `lambda`: operands[i] goes into its i-th capture (a `ref` for a reference capture)
        callable,    // the closure operands[0] as `type`, a `std::function` (its captures on the heap),
                     // `std::inline_function` or `std::fn_ptr` (spec 18)
        list,        // the list literal `list` as `type` (a std::array, a raw array, a span of a
                     // temporary or static array): operands[i] is element i
        clone,       // a copy of the object operands[0] (a `ref` to it) made by its clone (spec 05)
        tuple,       // `(a, b)`: operands[i] is element i of `type`
        format_args, // the f-string `format` as a `std::format_args` (spec 19): a function that writes it,
                     // and the addresses of the locals its holes read (they are read when it is formatted)
        convert,     // operands[0] converted as `conversion` says to `type` (spec 07, 19, 34): a string
                     // literal to a std::string, a pointer (or smart pointer) to its base's, a distinct
                     // type's value
        equal,       // a defaulted `operator==`: whether the objects operands[0] and operands[1] (`ref`s)
                     // are equal field by field (spec 16)
    };
    Kind                             kind = Kind::use;
    TokenKind                        op   = TokenKind::error;          // binary, checked
    bool                             unchecked = false;                 // binary, unary: the asserts before it did the checking;
                                                                        // call: the callee's entry checks are `check`
                                                                        // statements before it (the call skips them)
    ast::UnaryOp                     unary_op = ast::UnaryOp::negate;  // unary
    std::vector<Operand>             operands;
    const types::Type*               type         = nullptr;   // the value's type
    const types::Type*               operand_type = nullptr;   // binary, unary, cast: the (left) operand's type
    const types::Type*               rhs_type     = nullptr;   // binary: the right operand's type (shifts)
    const sema::Symbol*              callee       = nullptr;   // call of a function
    // call of a lambda: operands[0] refers to its closure, the arguments follow; closure: the lambda.
    // A call with neither `callee` nor `lambda` calls the function value operands[0]: a `std::fn_ptr`
    // (its value) or a `std::function` / `std::inline_function` (a `ref` to it).
    const ast::LambdaExpr*           lambda       = nullptr;
    // call of a method of a class with a vtable (spec 07): the object's own implementation (the
    // backend calls the only one directly when no class overrides it); of an interface: operands[0]
    // is the interface reference (an object address and its table), the method comes from the table.
    enum class Dispatch { direct, virtual_, interface };
    Dispatch                         dispatch     = Dispatch::direct;
    // `@std::dispatch_hint<T>` on a dynamic call (performance §8): the class compared with first.
    const sema::Symbol*              hint         = nullptr;
    Span                             name_span;   // a call's callee name, where the backend's insights point
    const ast::CallExpr*             call_expr    = nullptr;   // a call written as one (insights read its arguments)
    const ast::ListExpr*             list         = nullptr;   // list
    const ast::LiteralExpr*          format       = nullptr;   // format_args
    ast::Expr::Conversion            conversion   = ast::Expr::Conversion::none;   // convert
    std::vector<const sema::Symbol*> fields;                   // aggregate
    std::string                      cast;                     // cast: the variant ("" for the lossless cast, "truncate", ...)
    const ast::CallExpr*             builtin_call = nullptr;   // builtin
    // builtin: an operation the backend generates from this expression (an operator on SIMD values,
    // a lane `v[i]`, a checked or dynamic cast, ...), its operands' values in `operands`
    const ast::Expr*                 builtin_expr = nullptr;
    bool                             by_address   = false;     // builtin_expr: the operands are the objects' addresses
    // builtin: the locals the AST code reads by name (and may change through a method), so that
    // analyses don't assume what they hold
    std::vector<LocalId>             reads;
    // builtin of std::print & co.: the holes (or argument) EIR evaluated, in order, whose values are
    // operands[i]; the AST code formats them (and reads the other holes itself)
    std::vector<const ast::Expr*>    evaluated;
    const sema::Symbol*              alternative  = nullptr;   // tag_is, alternative
    Span                             span;                     // the expression: panic messages name it
};

struct Statement {
    enum class Kind {
        assign,         // place = value
        storage_live,   // the program's variable `local` comes into scope (the debugger shows it from here)
        eval,           // value, for its effects (a call whose result isn't used)
        check,          // a `run_time check` (spec 23): panics with its message unless value (a bool) holds
        assert_,        // a check of spec 16 written out: `value.operands[0]` must hold (shift: is the count),
                        // the rest go into the message; see AssertKind
        panic,          // ends the program with `message` (an expression, `expect`'s) or `text` (`no match arm matched`)
        drop,           // destroys the value in place. Before drop elaboration: if it holds one; after:
                        // always, or when the flag `local` is set (then the flag is cleared)
        note,           // only with Modes::insights: what `edaxc insights` reports about the code here
                        // (see NoteKind); nothing runs
    };
    // note: what it is about. The backend reads the notes in `seq` order (the program's order;
    // versioned loops copy theirs) after generating the function.
    //   cond_enter / cond_leave   code that may not run (a branch of `if`, `match`, `&&`, `||`)
    //   loop_enter / loop_leave   a loop's body (`local`: its trip count + 1 when known, else 0)
    //   owned                     the named local `local` owns a value from here, `expr` its initializer
    //   call                      a call of `symbol`, `expr` the CallExpr, `span` the callee's name
    //   move / moved              `move x` (`expr`) / the named local `local` no longer owns its value
    //   implicit_move             `return x` of the owned local `expr` names
    //   copy                      `expr`, a place, used by value as a `type`
    //   conversion / condition    `expr` converted (its Expr::conversion) / used as a condition
    //   format                    an f-string formatted into a heap buffer (`span` the call's name)
    //   drops                     `dropped` (innermost scope first) are dropped at `span`; `text`: "drop" or "exit-drop"
    enum class NoteKind { cond_enter, cond_leave, loop_enter, loop_leave, owned, call, move, moved, implicit_move, copy, conversion,
                          condition, format, drops };
    NoteKind             note   = NoteKind::cond_enter;
    std::uint32_t        seq    = 0;
    const ast::Expr*     expr   = nullptr;
    const sema::Symbol*  symbol = nullptr;
    const types::Type*   type   = nullptr;
    std::vector<LocalId> dropped;
    Kind              kind = Kind::assign;
    Place             place;
    Rvalue            value;
    LocalId           local = 0;
    const ast::Check* check = nullptr;   // check: the message, and whether it is an entry check
    // check: an entry check of the function called after it (`text` names it), evaluated at the
    // call. Its condition was lowered with the callee's parameters as these locals (`this` as
    // `bound_this`, 0: none); the message reads them too. `site` is the call.
    std::vector<std::pair<const sema::Symbol*, LocalId>> bindings;
    LocalId           bound_this = 0;
    Span              site;
    bool              if_flag = false;   // drop: only when the flag `local` is set
    const ast::Expr*  message = nullptr; // panic
    std::string       text;              // panic; assert_: the operator (`+`, `/`)
    enum class AssertKind { overflow, division_by_zero, shift_range };
    AssertKind        assert_kind = AssertKind::overflow;
    Span    span;   // the statement of the program it comes from (the debug location)
};

struct Terminator {
    // yield_: a generator stops and hands out what its `yield_local` holds (at block 0: stops before
    // its body runs, handing out nothing). It goes on at `target` when resumed, or runs `otherwise`
    // (which drops what it owns) when it is destroyed instead.
    enum class Kind { none, goto_, branch, return_, unreachable, yield_ };
    Kind    kind = Kind::none;
    bool    dropped = false;    // return_: the end of a yield's drop path (the generator or resumable is destroyed)
    Operand condition;          // branch: a bool
    BlockId target    = 0;      // goto; branch when true; yield_: where it resumes
    BlockId otherwise = 0;      // branch when false; yield_: where it is destroyed
    bool    back_edge = false;  // goto: the back edge of a `for` over a range or a container, `span` the loop (must_vectorize)
    Span    span;
};

struct Block {
    std::vector<Statement> statements;
    Terminator             terminator;
    std::string            label;   // what the block is for (`while.cond`, `arm.next`): the LLVM block's name
};

// A check the range analysis proved and removed (eir.md, "Check removal").
struct ProvenCheck {
    Span        span;   // the operation
    std::string what;   // "overflow in +", "division by zero in /", ...
};

// One function in EIR. Block 0 is the entry; locals 1..param_count are the parameters in order.
struct Function {
    const sema::Symbol*      symbol = nullptr;
    std::vector<Local>       locals;
    std::size_t              param_count = 0;
    std::vector<Block>       blocks;
    std::vector<ProvenCheck> proven;   // the asserts prove_checks removed
    // Checks a loop's copy doesn't need: the loop runs as that copy when a test before it holds
    // (`n <= (*xs).count`), as written otherwise (eir.md, "Loops checked before they run").
    std::vector<ProvenCheck> hoisted;
    bool                     is_generator = false;
    LocalId                  yield_local  = 0;   // a generator: the local `yield` hands out
    // A resumable function (functions/generators.md): a generator whose `yield_`s are the `await`s
    // that found what they wait for not ready (polling it gives `none` there), and whose `return`
    // gives `some` of its result. `waker_local` holds the waker of the current poll (not part of
    // its frame: every poll brings its own).
    bool                     is_resumable = false;
    LocalId                  waker_local  = 0;

    [[nodiscard]] const types::Type* result() const { return locals.at(0).type; }
    [[nodiscard]] bool               returns_value() const;
};

// The blocks `t` can go to.
std::vector<BlockId> successors(const Terminator& t);

// A generator's locals that must live in its frame (eir.md, "Generators"): its parameters, the
// program's variables, those whose address is taken, and those that hold a value while it waits at
// a `yield` (live where it resumes or is destroyed). The others are ordinary stack slots of the
// resume function. Indexed by local; the result (local 0) is never in the frame.
std::vector<bool> frame_locals(const Function& f);

// Whether a value kept across a `yield` may hold the address of one of the generator's own locals
// (a loop over a local container, a reference to a local, an inner generator borrowing one). Such a
// generator must stay where it started: moved after its first `next()`, those addresses would point
// into the old place.
bool holds_own_addresses(const Function& f);

// The build mode's choices the lowering needs (spec 24): whether + - * wrap instead of being
// checked, whether a shift count is masked instead of checked.
struct Modes {
    bool overflow_wraps = false;
    bool shifts_mask    = false;
    bool prove_checks   = true;   // run prove_checks (EDAX_EIR_PROVE=off: keep every assert)
    bool insights       = false;  // emit notes for `edaxc insights`
};

// The EIR of a function, or why it can't be expressed yet (then `where` is the construct).
struct Lowered {
    std::optional<Function> function;
    std::string             reason;
    Span                    where;
};

// Lowers the checked body of the function `fn` (milestone E1: scalars, plain structs, control
// flow, calls of free functions; see eir.md).
Lowered lower(const sema::Symbol* fn, types::TypeContext& tc, Modes modes = {});

// The body of a lambda (spec 18): local 1 refers to its closure (`mut` when a capture is), the
// parameters follow; a capture is a place in the closure (through it, for a reference capture).
Lowered lower_lambda(const ast::LambdaExpr& lambda, types::TypeContext& tc, Modes modes = {});

// Drop elaboration (eir.md, "Ownership"): decides for each `drop` whether the place surely holds a
// value (the drop stays), surely doesn't (it goes), or maybe (a flag local tracks it). `lower` runs it.
void elaborate_drops(Function& f, const types::Type* bool_type);

// What calling a function may change in the objects its reference (and raw pointer) parameters
// refer to, and whether what it returns may point into one of them (eir.md, "Effects"). Range
// analysis uses it to keep what it knows about a local across a call that borrows it mutably:
// `xs[i] = v` (`operator[]` changes no field of the darray) keeps `xs.count`.
struct Effects {
    struct Param {
        bool                             all = false;           // may change any part of it
        std::vector<const sema::Symbol*> fields;                // else: these fields of it (none: nothing)
        bool                             result_into = false;   // the result may point into it
    };
    std::vector<Param> params;   // indexed by local: 1..param_count (entry 0 unused)
};

// The effects of `f`, from its statements; the effects of what it calls come from `tc` (null:
// anything may change).
Effects summarize_effects(const Function& f, types::TypeContext* tc);

// The effects of calling `fn` (lowered and summarized once per thread), or null when they aren't
// known (no body, not expressible in EIR, or a call of itself in progress).
const Effects* effects_of(const sema::Symbol* fn, types::TypeContext& tc);

// Check removal (eir.md): a range analysis of the function's integer locals, refined by the
// branches it takes; an assert whose condition holds on every path is removed and listed in
// `f.proven`. `lower` runs it unless the modes say not to. With `tc`, calls keep what they don't
// change (their effects); without it a call may change whatever it borrows mutably.
void prove_checks(Function& f, types::TypeContext* tc = nullptr);

// Whether a value of type `t` surely holds no reference or view (ownership-and-references.md: only
// `view` types store references): what safe code puts into it can't point into another local. A
// raw pointer field may, but only `unsafe` code makes one from an address. False when unsure.
bool holds_no_references(const types::Type* t, int depth = 0);

// The returned variable built in place (performance §4): when every value the function returns is
// the same local of a struct, array or tuple type (`big x = ...; x.tag = 1; return x;`) and nothing drops it or reads it by name
// from the AST's code, that local becomes the result (local 0) and the `_0 = move _t` go. It is
// then built where the caller wants the result (the backend passes that place). The local left
// over gets `void_type` (no slot).
void place_result(Function& f, const types::Type* void_type);

// The text form (`edaxc dump-eir`).
std::string print(const Function& f, const std::string& name);

// What is wrong with `f`; empty when it keeps the invariants of eir.md.
std::vector<std::string> verify(const Function& f);

}   // namespace edax::eir
