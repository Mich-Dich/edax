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
    };
    Kind                             kind = Kind::use;
    TokenKind                        op   = TokenKind::error;          // binary, checked
    bool                             unchecked = false;                 // binary, unary: the asserts before it did the checking
    ast::UnaryOp                     unary_op = ast::UnaryOp::negate;  // unary
    std::vector<Operand>             operands;
    const types::Type*               type         = nullptr;   // the value's type
    const types::Type*               operand_type = nullptr;   // binary, unary, cast: the (left) operand's type
    const types::Type*               rhs_type     = nullptr;   // binary: the right operand's type (shifts)
    const sema::Symbol*              callee       = nullptr;   // call
    std::vector<const sema::Symbol*> fields;                   // aggregate
    std::string                      cast;                     // cast: the variant ("" for the lossless cast, "truncate", ...)
    const ast::CallExpr*             builtin_call = nullptr;   // builtin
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
    };
    Kind              kind = Kind::assign;
    Place             place;
    Rvalue            value;
    LocalId           local = 0;
    const ast::Check* check = nullptr;   // check: the message, and whether it is an entry check
    bool              if_flag = false;   // drop: only when the flag `local` is set
    const ast::Expr*  message = nullptr; // panic
    std::string       text;              // panic; assert_: the operator (`+`, `/`)
    enum class AssertKind { overflow, division_by_zero, shift_range };
    AssertKind        assert_kind = AssertKind::overflow;
    Span    span;   // the statement of the program it comes from (the debug location)
};

struct Terminator {
    enum class Kind { none, goto_, branch, return_, unreachable };
    Kind    kind = Kind::none;
    Operand condition;          // branch: a bool
    BlockId target    = 0;      // goto; branch when true
    BlockId otherwise = 0;      // branch when false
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

    [[nodiscard]] const types::Type* result() const { return locals.at(0).type; }
    [[nodiscard]] bool               returns_value() const;
};

// The build mode's choices the lowering needs (spec 24): whether + - * wrap instead of being
// checked, whether a shift count is masked instead of checked.
struct Modes {
    bool overflow_wraps = false;
    bool shifts_mask    = false;
    bool prove_checks   = true;   // run prove_checks (EDAX_EIR_PROVE=off: keep every assert)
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

// Drop elaboration (eir.md, "Ownership"): decides for each `drop` whether the place surely holds a
// value (the drop stays), surely doesn't (it goes), or maybe (a flag local tracks it). `lower` runs it.
void elaborate_drops(Function& f, const types::Type* bool_type);

// Check removal (eir.md): a range analysis of the function's integer locals, refined by the
// branches it takes; an assert whose condition holds on every path is removed and listed in
// `f.proven`. `lower` runs it unless the modes say not to.
void prove_checks(Function& f);

// The text form (`edaxc dump-eir`).
std::string print(const Function& f, const std::string& name);

// What is wrong with `f`; empty when it keeps the invariants of eir.md.
std::vector<std::string> verify(const Function& f);

}   // namespace edax::eir
