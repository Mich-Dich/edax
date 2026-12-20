// EIR: lowering a checked function body (docs/compiler/eir.md, "Lowering"). The rules are the AST
// backend's (llvm_backend.cpp), written down as statements: evaluation left to right, a compound
// assignment reads its target before the right side, an integer condition is compared with zero,
// a `for` over a range evaluates its bounds once and steps a hidden counter.

#include "edax/eir.hpp"
#include "edax/ast_walk.hpp"

#include "edax/compile_time.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <map>
#include <set>
#include <utility>

namespace edax::eir {

namespace {

using namespace ast;
using sema::Symbol;
using sema::SymbolKind;
using types::Kind;

struct Unsupported {
    std::string reason;
    Span        where;
};

const FunctionDecl* body_decl(const Symbol* s) {
    if (s->definition && s->definition->kind == DeclKind::function) return &s->definition->as<FunctionDecl>();
    return s->function();
}

std::vector<const Symbol*> fields_of(const Symbol* s) {
    std::vector<const Symbol*> out;
    for (const Symbol* m : s->member_order) {
        if (m->kind == SymbolKind::field && !m->is_static) out.push_back(m);
    }
    return out;
}

// The fields of `s` and of its bases, the bases' first (as a struct literal names them).
std::vector<const Symbol*> all_fields_of(const Symbol* s) {
    std::vector<const Symbol*> out;
    if (const Symbol* base = s->base_class()) out = all_fields_of(base);
    for (const Symbol* f : fields_of(s)) out.push_back(f);
    return out;
}

bool is_scalar(const types::Type* t) {
    return t && (t->is_integer() || t->is_float() || t->is(Kind::bool_) || t->is(Kind::char_));
}

// An enum none of whose alternatives carries anything: its values are its tag, an integer.
bool is_tag_enum(const types::Type* t) {
    if (!t || !t->is(Kind::user) || !t->symbol || t->symbol->kind != SymbolKind::enum_) return false;
    for (const Symbol* a : t->symbol->member_order) {
        if (a->alternative && a->alternative->payload) return false;
    }
    return true;
}

// `std::str`: a view of bytes, `{ pointer, length }`, copied like a number.
bool is_str(const types::Type* t) { return t && (t->is(Kind::static_str) || (t->is(Kind::external) && t->name == "std::str")); }

bool is_interface(const types::Type* t) { return t && t->is(Kind::user) && t->symbol && t->symbol->kind == SymbolKind::interface; }

// Whether objects of `s` start with a vtable pointer (its own or a base's): its methods are called through it.
bool has_vtable(const Symbol* s) {
    for (; s; s = s->base_class()) {
        if (s->has_vtable_pointer()) return true;
    }
    return false;
}

// Whether an object of type `t` is a `base` (the same type, or derived from it).
bool derives(const types::Type* t, const types::Type* base) {
    if (t == base) return true;
    if (!t || !base || !t->is(Kind::user) || !base->is(Kind::user)) return false;
    for (const Symbol* s = t->symbol; s; s = s->base_class()) {
        if (s == base->symbol) return true;
    }
    return false;
}

bool has_self(const Symbol* s) {
    const FunctionDecl* f = body_decl(s);
    return s->parent && f && !f->is_static;
}

// Whether `s` is a template, or a member of one, that has no arguments.
bool uninstantiated(const Symbol* s, const FunctionDecl* f) {
    bool in_template = s->parent && s->parent->decl && s->parent->decl->is_template && !s->parent->template_of;
    return (f->is_template && !s->template_of) || in_template;
}

class Lowerer {
public:
    Lowerer(types::TypeContext& tc, Modes modes) : tc_(tc), modes_(modes) {}

    Function run(const Symbol* s) {
        const FunctionDecl* f = body_decl(s);
        if (!f || !f->body) fail(s->span, "functions without a body");
        if (s->kind != SymbolKind::function && s->kind != SymbolKind::method) fail(s->span, "this kind of function");
        if (uninstantiated(s, f)) fail(s->span, "templates");
        if (f->is_extern && f->abi == "cpp") fail(s->span, "extern functions");   // an extern(c) body is an Edax function C calls through a wrapper
        if (f->is_move && (f->is_generator || f->is_resumable)) fail(s->span, "methods that consume 'this'");
        const auto* subst = sema::substitution_of(s);
        fn_.symbol        = s;
        const types::Type* result = tc_.void_();
        if (f->result) result = f->result->kind == TypeKind::deduce ? f->deduced_result : tc_.lower(*f->result, subst);
        if (!result) fail(s->span, "this 'deduce' function");
        const types::Type* yields = nullptr;
        if (f->is_generator) {   // the body hands out values with `yield` and returns nothing
            if (!result->is(Kind::generator)) fail(f->result->span, "this generator");
            yields = result->inner;
            if (!valued(yields)) fail(f->result->span, "generators of " + types::to_string(yields));
            result           = tc_.void_();
            fn_.is_generator = true;
        }
        if (f->is_resumable) {   // the body returns its result; `await` stops it until what it waits for is ready
            if (!result->is_resumable() || !f->waker_type) fail(f->result->span, "this resumable function");
            result           = result->inner;
            fn_.is_resumable = true;
        }
        if (result->is(Kind::never)) result = tc_.void_();   // it never returns: no value to keep
        if (!result->is(Kind::void_) && !passable(result)) fail(f->result->span, "results of type " + types::to_string(result));
        fn_.locals.push_back(Local{result, {}, nullptr, s->span, false});
        if (has_self(s)) {   // `this`: local 1, a reference to the object
            LocalId self = add_local(tc_.reference(tc_.user(s->parent), f->is_mut || f->is_destructor || f->is_move), "this", nullptr, s->span);
            fn_.locals[self].is_param = true;
            fn_.locals[self].is_this  = true;
            this_                     = self;
            if (f->is_move) {   // the method owns the object: `this` is a local it moves in first (consumed)
                const types::Type* object = tc_.user(s->parent);
                if (!valued(object)) fail(s->span, "methods that consume 'this' of type " + types::to_string(object));
                consumed_ = self;
            }
        }
        for (const Param& p : f->params) {
            if (p.is_pack) fail(p.span, "parameter packs");
            const types::Type* pt = tc_.lower(*p.type, subst);
            if (!passable(pt)) fail(p.span, "parameters of type " + types::to_string(pt));
            LocalId id = add_local(pt, p.name, p.symbol, p.span);
            fn_.locals[id].is_param = true;
        }
        fn_.param_count = fn_.locals.size() - 1;
        if (yields) fn_.yield_local = add_local(yields, "yield", nullptr, f->result->span);
        if (fn_.is_resumable) fn_.waker_local = add_local(f->waker_type, "waker", nullptr, f->result->span);
        return body(*f->body);
    }

    Function run_lambda(const LambdaExpr& l) {
        const types::Type* t = static_cast<const Expr&>(l).type;
        if (!t || !t->is(Kind::closure) || t->args.size() != l.params.size() + 1) fail(l.span, "this lambda");
        const types::Type* result = t->args.back();
        if (!result->is(Kind::void_) && !result->is(Kind::never) && !passable(result)) fail(l.span, "results of type " + types::to_string(result));
        fn_.locals.push_back(Local{result->is(Kind::never) ? tc_.void_() : result, {}, nullptr, l.span, false});
        bool    changes  = std::any_of(l.captures.begin(), l.captures.end(), [](const Capture& c) { return c.is_mut; });
        LocalId captures = add_local(tc_.reference(t, changes), "captures", nullptr, l.span);
        fn_.locals[captures].is_param = true;
        for (std::size_t i = 0; i < l.params.size(); ++i) {
            const Param& p = l.params[i];
            if (p.is_pack) fail(p.span, "parameter packs");
            if (!passable(t->args[i])) fail(p.span, "parameters of type " + types::to_string(t->args[i]));
            LocalId id = add_local(t->args[i], p.name, p.symbol, p.span);
            fn_.locals[id].is_param = true;
        }
        fn_.param_count = fn_.locals.size() - 1;
        for (std::size_t i = 0; i < l.captures.size(); ++i) {
            const Capture& c = l.captures[i];
            if (!c.symbol || !c.symbol->type) fail(c.span, "this capture");
            Place p = deref(local_place(captures), c.span);
            p.projections.push_back(Projection{Projection::Kind::element, nullptr, c.symbol->type, static_cast<unsigned>(i)});
            p.type = c.symbol->type;
            captures_[c.symbol] = c.symbol->type->is(Kind::reference) ? deref(std::move(p), c.span) : std::move(p);
        }
        return body(*l.body);
    }

    [[noreturn]] static void fail(Span where, std::string reason) { throw Unsupported{std::move(reason), where}; }

private:
    // The body after the parameters: the blocks, then drop elaboration and check removal.
    Function body(BlockExpr& block) {
        cur_            = new_block();
        stmt_span_      = block.span;
        scopes_.push_back(Scope{});   // the parameters' scope: they are dropped last
        for (LocalId l = 1; l <= fn_.param_count; ++l) {
            if (!owned(fn_.locals[l].type)) continue;
            own(l);
            if (fn_.locals[l].symbol) note(Statement::NoteKind::owned, nullptr, l);
        }
        if (consumed_) {   // `self = move (*this)`: the object is the method's from here on, dropped last
            const types::Type* object = fn_.locals[*consumed_].type->inner;
            LocalId self = add_local(object, "self", nullptr, stmt_span_);
            Operand o;
            o.kind  = Operand::Kind::move;
            o.place = deref(local_place(*consumed_), stmt_span_);
            assign(local_place(self), use_of(std::move(o), object));
            if (owned(object)) own(self);
            this_ = self;
        }
        if (fn_.is_generator || fn_.is_resumable) suspend();   // a generator runs nothing until its first `next()`, a resumable until its first poll
        scopes_.push_back(Scope{});   // the body's
        statements(block);
        Expr* tail = block.tail.get();
        if (fn_.returns_value() && tail && !ends_nowhere(*tail)) {
            result_into(*tail);
            note_drops(0, closing(block), "drop");
            close_scope();
            close_scope();
            terminate(Terminator::Kind::return_);
        } else if (fn_.returns_value()) {   // every path returns (the checker made sure of it)
            if (tail) effect(*tail);
            terminate(Terminator::Kind::unreachable);
        } else {
            if (tail) effect(*tail);
            note_drops(0, closing(block), "drop");
            close_scope();
            close_scope();
            terminate(Terminator::Kind::return_);
        }
        tidy();
        elaborate_drops(fn_, tc_.bool_());
        place_result(fn_, tc_.void_());
        if (modes_.prove_checks) prove_checks(fn_, &tc_);
        return std::move(fn_);
    }

    types::TypeContext&               tc_;
    Modes                             modes_;
    Function                          fn_;
    BlockId                           cur_ = 0;
    Span                              stmt_span_;
    std::map<const Symbol*, LocalId>  locals_;
    struct Loop {
        BlockId     exit;
        BlockId     next;
        std::size_t scope;   // the loop's scope: `break` and `continue` drop what is owned from it inwards
    };
    std::vector<Loop>                 loops_;
    // `std::meta::wrapped_body()` (annotations, section 8): inside the function's own body, placed
    // in its wrapper, `return` gives the body's value (`value`, 0 for none) and goes on at `next`,
    // after dropping what the scopes from `scope` inwards own.
    struct Wrapped {
        LocalId     value;
        BlockId     next;
        std::size_t scope;
    };
    std::vector<Wrapped>              wrapped_;
    // The locals that need dropping per open scope, in the order they took their values (spec 12): a
    // scope's end, `return`, `break` and `continue` drop them last first.
    struct Scope {
        std::vector<LocalId> owned;
    };
    std::vector<Scope>                scopes_;
    std::uint32_t                     note_seq_ = 0;   // notes, in the program's order
    std::map<const Symbol*, bool>     drop_memo_;
    std::map<const Symbol*, bool>     plain_memo_;
    std::optional<LocalId>            this_;   // in a method: the local holding `this`
    bool                              at_call_ = false;   // emit is lowering a call's getter or entry checks
    std::optional<LocalId>            consumed_;          // a method that consumes `this`: its `this` parameter
    std::map<const Symbol*, Place>    captures_;          // in a lambda: where each capture is

    // --- calls of small functions (E6b) -----------------------------------------------------------

    // Whether `e` reads only `params`, `this`, its fields and constants (no calls, no user-defined
    // operators): a callee's expression the caller can evaluate with the arguments in their place.
    static bool reads_only_arguments(const Expr& e, const FunctionDecl& f) {
        if (e.constant) return true;
        if (e.conversion != Expr::Conversion::none) return false;
        switch (e.kind) {
        case ExprKind::int_literal:
        case ExprKind::bool_literal:
        case ExprKind::char_literal:
        case ExprKind::this_: return true;
        case ExprKind::path: {
            const Symbol* s = e.as<PathExpr>().symbol;
            return s && std::any_of(f.params.begin(), f.params.end(), [&](const Param& p) { return p.symbol == s; });
        }
        case ExprKind::member: {
            const auto& m = e.as<MemberExpr>();
            return !m.arrow && !m.deref_symbol && !m.object->constant && reads_only_arguments(*m.object, f);
        }
        case ExprKind::unary: {
            const auto& u = e.as<UnaryExpr>();
            bool plain_op = u.op == UnaryOp::negate || u.op == UnaryOp::logical_not || u.op == UnaryOp::bit_not;
            return plain_op && !u.op_symbol && !u.distinct_result && reads_only_arguments(*u.operand, f);
        }
        case ExprKind::binary: {
            const auto& b = e.as<BinaryExpr>();
            return !b.op_symbol && !b.distinct_result && reads_only_arguments(*b.lhs, f) && reads_only_arguments(*b.rhs, f);
        }
        default: return false;
        }
    }

    // A function whose call EIR can see into: a direct call of a body that runs at the call (not a
    // generator, a CPU-level version, an extern or abstract one), with plain values and references
    // as its parameters.
    bool transparent(const Symbol* s, const FunctionDecl* f) {
        if (!s || !f || !f->body || s == fn_.symbol) return false;
        if (f->is_generator || f->is_resumable || f->is_extern || f->is_abstract || f->is_move) return false;
        if (!s->versions.empty() || s->version_of) return false;
        const auto* subst = sema::substitution_of(s);
        for (const Param& p : f->params) {
            if (p.is_pack || !p.symbol) return false;
            const types::Type* t = tc_.lower(*p.type, subst);
            if (!t || owned(t) || !(t->is(Kind::reference) || plain(t))) return false;
        }
        return true;
    }

    // The value a getter's call gives, read where it is: `xs.length()` is `(*xs).count` when
    // `length` only returns `this.count`. Null for any other call.
    std::optional<Rvalue> getter(const Rvalue& call) {
        const Symbol*       s = call.callee;
        const FunctionDecl* f = s ? body_decl(s) : nullptr;
        if (!transparent(s, f) || !has_self(s) || !f->params.empty() || f->is_mut || call.operands.size() != 1) return std::nullopt;
        if (call.type->is(Kind::reference) || !plain(call.type)) return std::nullopt;
        const Expr* value = nullptr;
        if (f->body->statements.empty() && f->body->tail) {
            value = f->body->tail.get();
        } else if (f->body->statements.size() == 1 && !f->body->tail && f->body->statements[0]->kind == StmtKind::expression) {
            const Expr& e = *f->body->statements[0]->as<ExprStmt>().expr;
            if (e.kind == ExprKind::return_) value = e.as<ReturnExpr>().value.get();
        }
        if (!value || value->kind != ExprKind::member || !reads_only_arguments(*value, *f)) return std::nullopt;
        if (!value->type || types::strip_ref(value->type) != call.type) return std::nullopt;
        LocalId self = bind(call.operands[0]);
        std::optional<LocalId> saved = std::exchange(this_, self);
        std::optional<Place>   place = place_of(const_cast<Expr&>(*value));
        this_ = saved;
        if (!place) return std::nullopt;
        return use_of(copy_of(std::move(*place)), call.type);
    }

    // A local holding the argument `o`, for a callee's expression to read.
    LocalId bind(const Operand& o) {
        const types::Type* t = o.type();
        LocalId            b = add_local(t, {}, nullptr, stmt_span_);
        assign(local_place(b), use_of(o, t));
        return b;
    }

    // The run_time entry checks of `f` (spec 23): the `check` statements its body starts with,
    // also inside a taken `if compile_time` (std's `if compile_time (checks_bounds())`).
    static std::vector<const Check*> entry_checks(const FunctionDecl& f) {
        std::vector<const Check*> out;
        for (const StmtPtr& st : f.body->statements) {
            if (st->kind == StmtKind::check) {
                const Check& k = st->as<CheckStmt>().check;
                if (k.is_run_time && k.run_active && k.condition) out.push_back(&k);
                continue;
            }
            if (st->kind != StmtKind::expression || st->as<ExprStmt>().expr->kind != ExprKind::if_) break;
            const auto& gate = st->as<ExprStmt>().expr->as<IfExpr>();
            if (!gate.is_compile_time || gate.taken != 0) break;
            for (const StmtPtr& inner : gate.then_block->statements) {
                if (inner->kind != StmtKind::check) return {};
                const Check& k = inner->as<CheckStmt>().check;
                if (k.is_run_time && k.run_active && k.condition && k.is_entry) out.push_back(&k);
            }
        }
        return out;
    }

    static bool message_reads_only_arguments(const Expr* message, const FunctionDecl& f) {
        if (!message || message->kind != ExprKind::string_literal) return false;
        for (const FormatPart& part : message->as<LiteralExpr>().format_parts) {
            if (part.expr && !reads_only_arguments(*part.expr, f)) return false;
        }
        return true;
    }

    // Entry checks are evaluated at the call (spec 23): when they read only the arguments, they
    // become `check` statements before it, over locals holding the arguments, and the call skips
    // them. Range analysis then sees `i < (*xs).count` where `xs[i]` is.
    void lift_entry_checks(Rvalue& call) {
        const Symbol*       s = call.callee;
        const FunctionDecl* f = s ? body_decl(s) : nullptr;
        if (!transparent(s, f)) return;
        std::vector<const Check*> checks = entry_checks(*f);
        if (checks.empty()) return;
        for (const Check* c : checks) {
            if (!reads_only_arguments(*c->condition, *f) || !message_reads_only_arguments(c->message.get(), *f)) return;
        }
        std::size_t first = has_self(s) ? 1 : 0;
        if (call.operands.size() != first + f->params.size()) return;
        std::map<const Symbol*, LocalId> saved_locals = locals_;
        std::optional<LocalId>           saved_this   = this_;
        Statement                        st;
        st.kind = Statement::Kind::check;
        st.site = call.span;
        st.text = s->parent && s->parent->is_type() ? types::to_string(tc_.user(s->parent)) + "::" + s->name : s->key();
        if (first) {
            st.bound_this     = bind(call.operands[0]);
            this_             = st.bound_this;
            call.operands[0]  = copy_of(local_place(st.bound_this));
        }
        for (std::size_t i = 0; i < f->params.size(); ++i) {
            LocalId b = bind(call.operands[first + i]);
            call.operands[first + i] = copy_of(local_place(b));
            locals_[f->params[i].symbol] = b;
            st.bindings.emplace_back(f->params[i].symbol, b);
        }
        for (const Check* c : checks) {
            Statement one = st;
            one.check     = c;
            one.value     = use_of(condition(*c->condition), tc_.bool_());
            emit(std::move(one));
        }
        locals_         = std::move(saved_locals);
        this_           = saved_this;
        call.unchecked  = true;
    }

    // --- types --------------------------------------------------------------------------------

    // The values EIR copies: numbers, `bool`, `char`, raw and function pointers, `std::str`, enums, and structs
    // and classes of them that need no drop.
    bool plain(const types::Type* t) {
        if (is_scalar(t) || is_str(t) || (t && (t->is(Kind::pointer) || t->is(Kind::nullptr_) || t->is(Kind::fn_ptr)))) return true;
        if (t && t->is(Kind::external) && t->name == "std::format_args") return true;   // { writer, the holes' places }
        if (t && (t->is(Kind::vector) || t->is(Kind::mask))) return true;   // SIMD values (spec 34)
        if (t && t->is(Kind::closure)) return closure_captures_valued(t) && !needs_drop(t);
        if (t && t->is(Kind::array)) return plain(t->inner);   // a raw array: its elements in place
        if (t && t->is(Kind::tuple)) {   // a reference element is an address (spec 34: references into distinct fields)
            return std::all_of(t->args.begin(), t->args.end(), [&](const types::Type* e) {
                return plain(e) || (e->is(Kind::reference) && !is_interface(e->inner));
            });
        }
        if (!t || !t->is(Kind::user) || !t->symbol) return false;
        const Symbol* s = t->symbol;
        if (is_tag_enum(t)) return true;
        if (s->kind == SymbolKind::enum_) {   // with payloads: copied bit for bit when none needs dropping
            return !(s->decl && s->decl->is_template && !s->template_of) && !needs_drop(t);
        }
        if (auto it = plain_memo_.find(s); it != plain_memo_.end()) return it->second;
        plain_memo_[s] = false;   // a struct can't contain itself by value
        // A class with a base or a vtable too: its value is its bytes, the vtable pointer among them.
        // A union (spec 34): its bytes, every member at its start.
        bool ok = (s->kind == SymbolKind::struct_ || s->kind == SymbolKind::class_) && !(s->decl && s->decl->is_template && !s->template_of);
        for (const Symbol* c = s; c && ok; c = c->base_class()) {
            for (const auto& [name, overloads] : c->members) {
                for (const Symbol* m : overloads) {
                    if (m->function() && m->function()->is_destructor) ok = false;
                }
            }
        }
        for (const Symbol* f : all_fields_of(s)) {
            if (!ok) break;
            const types::Type* ft = field_type(f);   // a reference field holds an address
            ok                    = plain(ft) || ft->is(Kind::reference);   // an interface reference: { object, table }
        }
        plain_memo_[s] = ok;
        return ok;
    }

    // A type needs a destructor when it has one, or when a field, payload or base does (the AST
    // backend's rule).
    bool needs_drop(const types::Type* t) {
        if (!t) return false;
        if (t->is(Kind::function) || t->is(Kind::generator)) return true;
        if (t->is(Kind::array)) return needs_drop(t->inner);
        if (t->is(Kind::tuple)) return std::any_of(t->args.begin(), t->args.end(), [&](const types::Type* e) { return needs_drop(e); });
        if (t->is(Kind::closure)) {
            const LambdaExpr* l = tc_.lambda_of(t);
            if (!l) return false;
            for (const Capture& c : l->captures) {
                if (c.symbol && c.symbol->type && !c.symbol->type->is(Kind::reference) && needs_drop(c.symbol->type)) return true;
            }
            return false;
        }
        if (!t->is(Kind::user) || !t->symbol) return false;
        const Symbol* s = t->symbol;
        if (auto it = drop_memo_.find(s); it != drop_memo_.end()) return it->second;
        drop_memo_[s] = false;
        bool result   = false;
        if (s->kind == SymbolKind::enum_) {
            for (const Symbol* a : s->member_order) {
                if (!a->alternative || !a->alternative->payload) continue;
                if (needs_drop(tc_.lower(*a->alternative->payload, sema::substitution_of(a)))) result = true;
            }
        } else {
            for (const auto& [name, overloads] : s->members) {
                for (const Symbol* m : overloads) {
                    if (m->function() && m->function()->is_destructor) result = true;
                }
            }
            for (const Symbol* f : fields_of(s)) {
                if (needs_drop(field_type(f))) result = true;
            }
            if (const Symbol* base = s->base_class(); base && needs_drop(tc_.user(base))) result = true;
        }
        drop_memo_[s] = result;
        return result;
    }

    // The values EIR moves and drops: structs and classes that need a destructor.
    bool owned(const types::Type* t) {
        if (t && (t->is(Kind::generator) || t->is(Kind::function))) return true;   // a frame, or captures on the heap, to drop
        if (t && t->is(Kind::closure)) return closure_captures_valued(t) && needs_drop(t);
        if (t && t->is(Kind::array)) return owned(t->inner);
        if (t && t->is(Kind::tuple)) {
            return needs_drop(t) && std::all_of(t->args.begin(), t->args.end(), [&](const types::Type* e) { return plain(e) || owned(e); });
        }
        if (!t || !t->is(Kind::user) || !t->symbol) return false;
        const Symbol* s = t->symbol;
        if (s->kind != SymbolKind::struct_ && s->kind != SymbolKind::class_ && s->kind != SymbolKind::enum_) return false;
        if (types::is_union(s) || (s->decl && s->decl->is_template && !s->template_of)) return false;
        return needs_drop(t);
    }

    bool valued(const types::Type* t) { return plain(t) || owned(t); }

    // Whether EIR can hold each capture of the lambda of type `t`: a value it holds, or a reference.
    bool closure_captures_valued(const types::Type* t) {
        const LambdaExpr* l = tc_.lambda_of(t);
        if (!l) return false;
        for (const Capture& c : l->captures) {
            const types::Type* ct = c.symbol ? c.symbol->type : nullptr;
            if (!ct) return false;
            if (ct->is(Kind::reference) ? is_interface(ct->inner) : !(plain(ct) || owned(ct))) return false;
        }
        return true;
    }

    // What a parameter or result can be: a value EIR holds, or a reference to anything but an
    // interface (only its address moves).
    bool passable(const types::Type* t) {
        if (t && t->is(Kind::reference)) return true;   // an interface reference: an object address and its table
        return valued(t);
    }

    const types::Type* field_type(const Symbol* f) {
        return tc_.lower(*f->decl->as<VariableDecl>().type, sema::substitution_of(f));
    }

    // The type of the value `e` gives (read through a reference), which EIR must hold.
    const types::Type* value_type(const Expr& e) {
        const types::Type* t = types::strip_ref(e.type);
        if (!t) fail(e.span, "expressions of an unknown type");
        if (!valued(t)) fail(e.span, "values of type " + types::to_string(t));
        return t;
    }

    // --- building -------------------------------------------------------------------------------

    LocalId add_local(const types::Type* t, std::string name, const Symbol* symbol, Span span) {
        fn_.locals.push_back(Local{t, std::move(name), symbol, span, false});
        auto id = static_cast<LocalId>(fn_.locals.size() - 1);
        if (symbol) locals_[symbol] = id;
        return id;
    }

    // A temporary. One that needs dropping belongs to the innermost scope; the end of the statement drops it.
    LocalId temp(const types::Type* t) {
        LocalId l = add_local(t, {}, nullptr, stmt_span_);
        if (owned(t)) own(l);
        return l;
    }

    // `l` needs dropping: it joins the innermost scope.
    void own(LocalId l) {
        fn_.locals[l].owned = true;
        scopes_.back().owned.push_back(l);
    }

    void drop(Place p) {
        Statement s;
        s.kind  = Statement::Kind::drop;
        s.place = std::move(p);
        emit(std::move(s));
    }

    // Drops what the scopes from `first` inwards own, innermost first, last owned first (before
    // `return`, `break`, `continue` and at a scope's end). Drop elaboration removes the drops of what
    // was moved away.
    void drops_from(std::size_t first) {
        for (std::size_t i = scopes_.size(); i-- > first;) {
            for (auto it = scopes_[i].owned.rbegin(); it != scopes_[i].owned.rend(); ++it) drop(local_place(*it));
        }
    }

    void close_scope() {
        drops_from(scopes_.size() - 1);
        scopes_.pop_back();
    }

    // Reading a place: a whole local that needs dropping is moved out of (the AST backend's
    // moved_out); anything else is copied, bit for bit.
    Operand read(Place p) {
        bool whole = !p.global && p.projections.empty() && fn_.locals[p.local].owned;
        if (whole && fn_.locals[p.local].symbol) note(Statement::NoteKind::moved, nullptr, p.local);
        Operand o = copy_of(std::move(p));
        if (whole) o.kind = Operand::Kind::move;
        return o;
    }

    Place local_place(LocalId l) {
        Place p;
        p.local = l;
        p.type  = fn_.locals[l].type;
        return p;
    }

    static Operand copy_of(Place p) {
        Operand o;
        o.kind  = Operand::Kind::copy;
        o.place = std::move(p);
        return o;
    }

    static Operand constant_of(const types::Type* t, const Expr* e, u128 bits = 0) {
        Operand o;
        o.kind     = Operand::Kind::constant;
        o.constant = Constant{t, e, bits};
        return o;
    }

    static Rvalue use_of(Operand o, const types::Type* t) {
        Rvalue r;
        r.kind = Rvalue::Kind::use;
        r.type = t;
        r.operands.push_back(std::move(o));
        return r;
    }

    BlockId new_block(std::string label = {}) {
        fn_.blocks.emplace_back();
        fn_.blocks.back().label = std::move(label);
        return static_cast<BlockId>(fn_.blocks.size() - 1);
    }

    void emit(Statement s) {
        if ((s.kind == Statement::Kind::assign || s.kind == Statement::Kind::eval) && s.value.kind == Rvalue::Kind::call && !at_call_ &&
            s.value.dispatch == Rvalue::Dispatch::direct) {
            at_call_ = true;
            if (std::optional<Rvalue> field = getter(s.value)) s.value = std::move(*field);
            else lift_entry_checks(s.value);
            at_call_ = false;
        }
        if ((s.kind == Statement::Kind::assign || s.kind == Statement::Kind::eval) && s.value.kind == Rvalue::Kind::call && s.value.callee) {
            note(Statement::NoteKind::call, s.value.call_expr, 0, s.value.call_expr ? s.value.name_span : s.value.span, s.value.callee);
        }
        s.span = stmt_span_;
        fn_.blocks[cur_].statements.push_back(std::move(s));
    }

    // --- notes for `edaxc insights` (Modes::insights) -------------------------------------------------

    void note(Statement::NoteKind k, const Expr* e = nullptr, LocalId l = 0, Span span = {}, const Symbol* sym = nullptr,
              const types::Type* t = nullptr) {
        if (!modes_.insights) return;
        Statement s;
        s.kind   = Statement::Kind::note;
        s.note   = k;
        s.seq    = ++note_seq_;
        s.expr   = e;
        s.local  = l;
        s.symbol = sym;
        s.type   = t;
        s.span   = span;
        fn_.blocks[cur_].statements.push_back(std::move(s));
    }

    // Code that runs only sometimes (`if`, `match`) or repeatedly (a loop body), for the notes.
    struct Region {
        Lowerer&            l;
        Statement::NoteKind leave;
        Region(Lowerer& in, Statement::NoteKind enter, Statement::NoteKind out, const Expr* e = nullptr) : l(in), leave(out) { l.note(enter, e); }
        ~Region() { l.note(leave); }
    };
    Region conditional() { return Region(*this, Statement::NoteKind::cond_enter, Statement::NoteKind::cond_leave); }
    Region repeated(const Expr* loop = nullptr) { return Region(*this, Statement::NoteKind::loop_enter, Statement::NoteKind::loop_leave, loop); }

    // The named locals the scopes from `first` inwards drop at `site` (innermost first).
    void note_drops(std::size_t first, Span site, const char* kind) {
        if (!modes_.insights) return;
        std::vector<LocalId> named;
        for (std::size_t i = scopes_.size(); i-- > first;) {
            for (auto it = scopes_[i].owned.rbegin(); it != scopes_[i].owned.rend(); ++it) {
                if (fn_.locals[*it].symbol && !fn_.locals[*it].name.starts_with("__")) named.push_back(*it);   // not the compiler's own
            }
        }
        if (named.empty()) return;
        note(Statement::NoteKind::drops, nullptr, 0, site);
        fn_.blocks[cur_].statements.back().dropped = std::move(named);
        fn_.blocks[cur_].statements.back().text    = kind;
    }

    // The end of the block `b`: where its scope's drops are shown (its closing brace).
    static Span closing(const BlockExpr& b) { return Span{b.span.file, b.span.end > b.span.begin ? b.span.end - 1 : b.span.end, b.span.end}; }
    static Span end_of(const Expr& e) { return e.kind == ExprKind::block ? closing(e.as<BlockExpr>()) : e.span; }

    // The named local `e` is (through `move`), when it owns its value; 0 otherwise.
    LocalId owned_named(const Expr& e) {
        const Expr* x = &e;
        if (x->kind == ExprKind::unary && x->as<UnaryExpr>().op == UnaryOp::move) x = x->as<UnaryExpr>().operand.get();
        if (x->kind != ExprKind::path) return 0;
        auto it = locals_.find(x->as<PathExpr>().symbol);
        return it != locals_.end() && fn_.locals[it->second].owned ? it->second : 0;
    }

    void assign(Place p, Rvalue r) {
        Statement s;
        s.kind  = Statement::Kind::assign;
        s.place = std::move(p);
        s.value = std::move(r);
        emit(std::move(s));
    }

    // Ends the current block; code after it goes into a new block (unreachable, unless something
    // jumps to it later).
    void terminate(Terminator t) {
        if (!t.back_edge) t.span = stmt_span_;
        fn_.blocks[cur_].terminator = std::move(t);
        cur_ = new_block();
    }

    void terminate(Terminator::Kind k) {
        Terminator t;
        t.kind = k;
        terminate(std::move(t));
    }

    void go_to(BlockId target) {
        Terminator t;
        t.kind   = Terminator::Kind::goto_;
        t.target = target;
        terminate(std::move(t));
    }

    // The jump back to a plain loop's condition (a `for` over a range or a container), which
    // `@std::simd::must_vectorize` requires to become vector code.
    void back_edge(BlockId target, Span loop) {
        Terminator t;
        t.kind      = Terminator::Kind::goto_;
        t.target    = target;
        t.back_edge = true;
        t.span      = loop;
        terminate(std::move(t));
    }

    void branch(Operand condition, BlockId yes, BlockId no) {
        Terminator t;
        t.kind      = Terminator::Kind::branch;
        t.condition = std::move(condition);
        t.target    = yes;
        t.otherwise = no;
        terminate(std::move(t));
    }

    // Continues in `b` (the block just ended must have jumped somewhere).
    void start(BlockId b) {
        // The block `terminate` opened is left empty: tidy() removes it.
        cur_ = b;
    }

    // --- expressions ------------------------------------------------------------------------------

    // Whether nothing comes after `e`: it returns, breaks, continues or never returns.
    static bool ends_nowhere(const Expr& e) { return e.type && e.type->is(Kind::never); }

    static bool is_void(const Expr& e) { return !e.type || e.type->is(Kind::void_) || e.type->is(Kind::never); }

    // A path to a `compile_time` global that owns memory (a std::darray, a std::string, a struct
    // holding one), or that is an aggregate (a std::array, a struct, a tuple): its value is static
    // data in the program, used in place and never destroyed. (An aggregate as a value would be
    // built on the stack at every use: a table indexed in a loop was copied in on every lookup.)
    bool static_constant(const Expr& e) const {
        if (e.kind != ExprKind::path) return false;
        const Symbol* s = e.as<PathExpr>().symbol;
        if (!s) return false;
        if (s->kind == SymbolKind::local) {   // a `compile_time` local: the same static data
            if (!s->is_compile_time_local || !s->ct_value) return false;
        } else {
            if (!e.constant) return false;
            if (s->kind != SymbolKind::global || !s->decl || s->decl->kind != ast::DeclKind::variable) return false;
            if (s->decl->as<ast::VariableDecl>().storage != Storage::compile_time) return false;
        }
        const types::Type* t = types::strip_ref(e.type);
        if (!t) return false;
        if (t->is(Kind::array) || t->is(Kind::tuple)) return true;
        if (t->is(Kind::user) && t->symbol && (t->symbol->kind == SymbolKind::struct_ || t->symbol->kind == SymbolKind::class_)) return true;
        return const_cast<Lowerer*>(this)->needs_drop(t);
    }

    // A value known when compiling: the checker's (a scalar), a literal, or a negated integer literal.
    bool is_constant(const Expr& e) {
        if (e.constant && !static_constant(e)) {
            using VK = ct::Value::Kind;
            VK k = e.constant->kind;
            if (k != VK::integer && k != VK::floating && k != VK::boolean && k != VK::character && !valued(types::strip_ref(e.type))) {
                fail(e.span, "compile-time values of this kind");
            }
            return true;   // the backend materializes it, whatever its kind
        }
        switch (e.kind) {
        case ExprKind::int_literal:
        case ExprKind::float_literal:
        case ExprKind::bool_literal:
        case ExprKind::char_literal:
        case ExprKind::nullptr_literal: return true;
        case ExprKind::string_literal: {   // a plain one: a `std::str` constant
            TokenKind k = e.as<LiteralExpr>().token_kind;
            return k == TokenKind::string_literal || k == TokenKind::raw_string_literal;
        }
        case ExprKind::path: {   // `color::red`
            const Symbol* s = e.as<PathExpr>().symbol;
            return s && s->kind == SymbolKind::alternative && !(s->alternative && s->alternative->payload);
        }
        case ExprKind::unary: {
            const auto& u = e.as<UnaryExpr>();
            return u.op == UnaryOp::negate && !u.op_symbol && !u.distinct_result && u.operand->kind == ExprKind::int_literal;
        }
        default: return false;
        }
    }

    // Whether `e` names a place without computing anything: a variable, `this`, a field of one, what
    // one points to.
    bool names_place(const Expr& e) const {
        if (e.conversion != Expr::Conversion::none) return false;
        switch (e.kind) {
        case ExprKind::path: {
            const Symbol* s = e.as<PathExpr>().symbol;
            return s && (s->kind == SymbolKind::local || s->kind == SymbolKind::global) && (!e.constant || static_constant(e));
        }
        case ExprKind::this_: return true;
        case ExprKind::member: return names_place(*e.as<MemberExpr>().object);
        case ExprKind::unary: return e.as<UnaryExpr>().op == UnaryOp::deref && names_place(*e.as<UnaryExpr>().operand);
        default: return false;
        }
    }

    // The AST backend's notion of a place (is_place): what `match` borrows instead of owning. A
    // member is one even of a temporary; so are `operator[]` and calls returning a reference.
    bool is_place(const Expr& e) {
        switch (e.kind) {
        case ExprKind::path: {
            const Symbol* s = e.as<PathExpr>().symbol;
            return s && (s->kind == SymbolKind::local || s->kind == SymbolKind::global) && (!e.constant || static_constant(e));
        }
        case ExprKind::this_:
        case ExprKind::member: return true;
        case ExprKind::index: return e.as<IndexExpr>().op_symbol != nullptr;
        case ExprKind::unary: return e.as<UnaryExpr>().op == UnaryOp::deref;
        case ExprKind::call: return e.type && e.type->is(Kind::reference) && !is_interface(e.type->inner);
        default: return false;
        }
    }

    // Whether every value `e` can give (each branch of an `if` or `match`, a block's tail) names an
    // object that outlives the statement. A branch that makes a new value keeps it in a temporary of
    // that branch, dropped when the branch ends, so lending its address would leave it dangling.
    bool arms_name_places(const Expr& e) {
        if (e.type && e.type->is(Kind::never)) return true;   // `return`, `break`: no value to lend
        switch (e.kind) {
        case ExprKind::block: {
            const auto& b = e.as<BlockExpr>();
            return b.tail && arms_name_places(*b.tail);
        }
        case ExprKind::if_: {
            const auto& i = e.as<IfExpr>();
            if (i.is_compile_time) {
                if (i.taken == 0) return arms_name_places(*i.then_block);
                if (i.taken == 1) return i.else_branch && arms_name_places(*i.else_branch);
                return false;
            }
            return i.else_branch && arms_name_places(*i.then_block) && arms_name_places(*i.else_branch);
        }
        case ExprKind::match:
            for (const MatchArm& a : e.as<MatchExpr>().arms) {
                if (!arms_name_places(*a.body)) return false;
            }
            return true;
        case ExprKind::member: {   // a field of a temporary goes with the temporary
            const auto& m = e.as<MemberExpr>();
            return m.deref_symbol || m.arrow || arms_name_places(*m.object);
        }
        case ExprKind::unary:
            if (e.as<UnaryExpr>().op == UnaryOp::mut_marker) return arms_name_places(*e.as<UnaryExpr>().operand);
            return is_place(e);
        case ExprKind::return_:
        case ExprKind::break_:
        case ExprKind::continue_: return true;
        default: return is_place(e);
        }
    }

    // The place `e` denotes, or nothing when it isn't one (then nothing was emitted). A reference
    // variable and `this` denote the object they refer to; a call that returns a reference denotes
    // the object it returned (the call is made here, its address kept in a temporary).
    std::optional<Place> place_of(Expr& e) {
        if (e.conversion != Expr::Conversion::none) return std::nullopt;
        switch (e.kind) {
        case ExprKind::path: {
            const Symbol* s = e.as<PathExpr>().symbol;
            if (s && ((s->kind == SymbolKind::global && !e.constant) || static_constant(e))) {
                const types::Type* t = e.type;
                if (!t || t->is(Kind::reference)) fail(e.span, "this global variable");
                Place p;
                p.global      = s;
                p.global_type = t;
                p.type        = t;
                return p;
            }
            if (!s || s->kind != SymbolKind::local || e.constant) return std::nullopt;
            return symbol_place(s, e.span);
        }
        case ExprKind::this_:
            if (!this_) fail(e.span, "'this' outside a method");
            return through_reference(local_place(*this_));
        case ExprKind::member: {
            auto& m = e.as<MemberExpr>();
            if (m.object->constant) return std::nullopt;   // `f.name` of a reflected field (spec 26)
            if (m.deref_symbol) return project(smart_deref(*m.object, m.deref_symbol, m.span), m);   // `p->x`
            std::optional<Place> base = place_of(*m.object);
            if (!base) return std::nullopt;
            return project(std::move(*base), m);
        }
        case ExprKind::index: {   // `xs[i]`: `operator[]` gives the element's address (spec 16)
            auto& ix = e.as<IndexExpr>();
            if (!ix.op_symbol) return std::nullopt;
            return returned_place(operator_call(ix.op_symbol, *ix.object, {ix.index.get()}, e.span), e.span);
        }
        case ExprKind::unary: {   // `*p`
            auto& u = e.as<UnaryExpr>();
            if (u.op != UnaryOp::deref) return std::nullopt;
            if (u.op_symbol) return smart_deref(*u.operand, u.op_symbol, u.span);
            std::optional<Place> pointer = place_of(*u.operand);
            if (!pointer) pointer = local_place(value_in_temp(*u.operand));
            return deref(std::move(*pointer), u.span);
        }
        case ExprKind::call: {
            auto& c = e.as<CallExpr>();
            if (c.callee->kind == ExprKind::member && c.args.size() == 1) {   // `f.get(value)`: the field (spec 26)
                const Expr& handle = *c.callee->as<MemberExpr>().object;
                if (handle.constant && handle.constant->kind == ct::Value::Kind::field && handle.constant->symbol) {
                    Expr* object = c.args[0].get();
                    while (object->kind == ExprKind::unary && object->as<UnaryExpr>().op == UnaryOp::mut_marker) object = object->as<UnaryExpr>().operand.get();
                    std::optional<Place> base = place_of(*object);
                    if (!base) base = local_place(value_in_temp(*object));
                    const Symbol* field = handle.constant->symbol;
                    if (!base->type || !base->type->is(Kind::user) || field->parent != base->type->symbol) fail(e.span, "reflection");
                    const types::Type* ft = field_type(field);
                    base->projections.push_back(Projection{Projection::Kind::field, field, ft});
                    base->type = ft;
                    return through_reference(std::move(*base));
                }
            }
            if (!e.type || !e.type->is(Kind::reference)) return std::nullopt;
            if (is_interface(e.type->inner)) fail(e.span, "interface references");
            LocalId address = temp(e.type);
            assign(local_place(address), call(e.as<CallExpr>(), e.type));
            return deref(local_place(address), e.span);
        }
        default: return std::nullopt;
        }
    }

    // A place holding a reference stands for the object it refers to.
    Place through_reference(Place p) {
        if (p.type && p.type->is(Kind::reference)) return deref(std::move(p), fn_.locals[p.local].span);
        return p;
    }

    // The object the local or capture `s` names (through it, when it is a reference).
    Place symbol_place(const Symbol* s, Span span) {
        if (auto c = captures_.find(s); c != captures_.end()) return c->second;
        auto it = locals_.find(s);
        if (it == locals_.end()) fail(span, "this name");
        return through_reference(local_place(it->second));
    }

    Place deref(Place p, Span span) {
        if (!p.type || !(p.type->is(Kind::reference) || p.type->is(Kind::pointer))) fail(span, "'*' on this value");
        if (is_interface(p.type->inner)) fail(span, "interface references");
        const types::Type* inner = p.type->inner;
        p.projections.push_back(Projection{Projection::Kind::deref, nullptr, inner});
        p.type = inner;
        return p;
    }

    Place project(Place base, MemberExpr& m) {
        const Symbol* f = m.symbol;
        if (m.arrow && !m.deref_symbol) base = deref(std::move(base), m.span);   // through operator*, base is the object
        if (base.type && base.type->is(Kind::tuple)) {   // `p.0`
            const std::string& name = m.name.segments.empty() ? std::string() : m.name.segments.back().name;
            unsigned index = 0;
            auto [end, error] = std::from_chars(name.data(), name.data() + name.size(), index);
            if (name.empty() || error != std::errc{} || end != name.data() + name.size() || index >= base.type->args.size()) {
                fail(m.span, "this tuple element");
            }
            const types::Type* et = base.type->args[index];
            base.projections.push_back(Projection{Projection::Kind::element, nullptr, et, index});
            base.type = et;
            return through_reference(std::move(base));
        }
        if (!f || f->kind != SymbolKind::field || f->is_static) fail(m.span, "this member access");
        bool owned = false;   // a field of the type or of one of its bases
        for (const Symbol* s = base.type && base.type->is(Kind::user) ? base.type->symbol : nullptr; s; s = s->base_class()) {
            owned |= f->parent == s;
        }
        if (!owned) fail(m.span, "this member access");
        const types::Type* ft = field_type(f);
        base.projections.push_back(Projection{Projection::Kind::field, f, ft});
        base.type = ft;
        return through_reference(std::move(base));   // a reference field holds the address
    }

    // `e` evaluated into a new temporary.
    LocalId value_in_temp(Expr& e) {
        LocalId t = temp(value_type(e));
        into(local_place(t), e);
        return t;
    }

    // `e` as the interface reference `to`: an object referred to as one of its interfaces (a `ref`
    // operand of that type: the backend adds the table), or an interface reference passed on.
    Operand interface_operand(Expr& e, const types::Type* to) {
        const types::Type* from = types::strip_ref(e.type);
        if (!to->is(Kind::reference) || !is_interface(to->inner)) fail(e.span, "interface references");
        if (is_interface(from)) {
            if (from == to->inner) return interface_value(e);
            Rvalue r;   // to another interface of the object: the other table (spec 07)
            r.kind       = Rvalue::Kind::convert;
            r.conversion = Expr::Conversion::pointer_upcast;
            r.type       = to;
            r.span       = e.span;
            r.operands.push_back(interface_value(e));
            LocalId t = temp(to);
            assign(local_place(t), std::move(r));
            return copy_of(local_place(t));
        }
        if (!from || !(from->is(Kind::generator) || (from->is(Kind::user) && is_class_like(from)))) fail(e.span, "this interface reference");
        std::optional<Place> p = place_of(e);
        if (!p) p = local_place(value_in_temp(e));
        Operand o;
        o.kind     = Operand::Kind::ref;
        o.ref_type = to;
        o.place    = std::move(*p);
        return o;
    }

    static bool is_class_like(const types::Type* t) {
        return t->symbol && (t->symbol->kind == SymbolKind::struct_ || t->symbol->kind == SymbolKind::class_);
    }

    // The interface reference `e` holds: a local (or capture) of an interface reference type.
    Operand interface_value(Expr& e) {
        Expr* x = &e;
        while (x->kind == ExprKind::unary && (x->as<UnaryExpr>().op == UnaryOp::mut_marker || x->as<UnaryExpr>().op == UnaryOp::move)) {
            x = x->as<UnaryExpr>().operand.get();
        }
        if (x->kind == ExprKind::path && x->as<PathExpr>().symbol && x->as<PathExpr>().symbol->kind == SymbolKind::local) {
            const Symbol* s = x->as<PathExpr>().symbol;
            if (auto c = captures_.find(s); c == captures_.end()) {
                auto it = locals_.find(s);
                if (it != locals_.end() && fn_.locals[it->second].type->is(Kind::reference)) return copy_of(local_place(it->second));
            }
        }
        if (x->kind == ExprKind::call && x->type && x->type->is(Kind::reference)) {   // a call returning one
            LocalId t = temp(x->type);
            assign(local_place(t), call(x->as<CallExpr>(), x->type));
            return copy_of(local_place(t));
        }
        if (x->kind == ExprKind::unary && x->as<UnaryExpr>().op == UnaryOp::deref && x->as<UnaryExpr>().op_symbol) {
            return smart_interface(*x->as<UnaryExpr>().operand, x->as<UnaryExpr>().op_symbol, x->span);   // `*p` of a smart pointer
        }
        if (x->kind == ExprKind::unary && x->as<UnaryExpr>().op == UnaryOp::deref) {   // `*p` of a raw pointer to an interface: the same pair
            const types::Type* pt = types::strip_ref(x->as<UnaryExpr>().operand->type);
            if (pt && pt->is(Kind::pointer) && is_interface(pt->inner)) return operand(*x->as<UnaryExpr>().operand);
        }
        if (x->kind == ExprKind::block && x->as<BlockExpr>().tail && x->as<BlockExpr>().statements.empty()) {   // `unsafe { *p }`
            return interface_value(*x->as<BlockExpr>().tail);
        }
        if (x->kind == ExprKind::member) {   // a field holding an interface reference: `h.item`
            auto& m = x->as<MemberExpr>();
            const Symbol* f = m.symbol;
            if (!m.arrow && !m.deref_symbol && f && f->kind == SymbolKind::field && !f->is_static) {
                std::optional<Place> base = place_of(*m.object);
                if (!base) base = local_place(value_in_temp(*m.object));
                const types::Type* ft = field_type(f);
                if (ft->is(Kind::reference) && is_interface(ft->inner)) {
                    base->projections.push_back(Projection{Projection::Kind::field, f, ft});
                    base->type = ft;
                    return copy_of(std::move(*base));
                }
            }
        }
        fail(e.span, "interface references");
    }

    // The interface reference `operator*` of the smart pointer `object` gives (`std::unique_ptr<I>`).
    Operand smart_interface(Expr& object, const Symbol* op, Span span) {
        Rvalue r = operator_call(op, object, {}, span);
        if (!r.type->is(Kind::reference) || !is_interface(r.type->inner)) fail(span, "interface references");
        LocalId t = temp(r.type);
        assign(local_place(t), std::move(r));
        return copy_of(local_place(t));
    }

    // The address of what `e` denotes, for a reference of type `to` (a parameter, variable or
    // result): a place's, or that of a temporary holding the value (as object_address in the AST
    // backend). An object of a derived class is referred to as its base: the base is at its start.
    Operand ref_operand(Expr& e, const types::Type* to) {
        if (e.kind == ExprKind::unary && (e.as<UnaryExpr>().op == UnaryOp::mut_marker || e.as<UnaryExpr>().op == UnaryOp::move)) {
            return ref_operand(*e.as<UnaryExpr>().operand, to);
        }
        if (is_interface(to->inner) || is_interface(types::strip_ref(e.type))) return interface_operand(e, to);
        if (e.kind == ExprKind::block) {   // `unsafe { *p }`: the place its value names
            auto& b = e.as<BlockExpr>();
            if (!b.tail) fail(e.span, "a block without a value");
            scopes_.push_back(Scope{});
            statements(b);
            Operand o = ref_operand(*b.tail, to);
            close_scope();
            return o;
        }
        if ((e.kind == ExprKind::if_ || e.kind == ExprKind::match) && e.type && arms_name_places(e)) {
            // each branch stores the address of the place it names; the reference is through that local
            if (e.conversion != Expr::Conversion::none) fail(e.span, "implicit conversions");
            const types::Type* object = types::strip_ref(e.type);
            if (!derives(object, to->inner)) fail(e.span, "this reference conversion");
            LocalId t    = temp(tc_.reference(object, to->is_mut));
            Place   dest = local_place(t);
            if (e.kind == ExprKind::if_) lower_if(e.as<IfExpr>(), &dest);
            else lower_match(e.as<MatchExpr>(), &dest);
            Operand o;
            o.kind     = Operand::Kind::ref;
            o.ref_type = to;
            o.place    = deref(local_place(t), e.span);
            return o;
        }
        std::optional<Place> p = place_of(e);
        if (!p) p = local_place(value_in_temp(e));
        if (!derives(p->type, to->inner) && distinct_underlying(p->type) && derives(distinct_underlying(p->type), to->inner)) {
            p = underlying_place(std::move(*p), e.span);   // `absolute_path` lent as a `path&` (spec 34): its value
        }
        if (!derives(p->type, to->inner)) fail(e.span, "this reference conversion");
        Operand o;
        o.kind     = Operand::Kind::ref;
        o.ref_type = to;
        o.place    = std::move(*p);
        return o;
    }

    // `e` as the function's result: its value, or the address it denotes for a reference result.
    // `e` into `p`, a value or a reference (as the function's result).
    void value_into(Place p, Expr& e) {
        const types::Type* t = p.type;
        if (!t->is(Kind::reference)) {
            into(std::move(p), e);
            return;
        }
        if (ends_nowhere(e)) {
            effect(e);
            return;
        }
        assign(std::move(p), use_of(ref_operand(e, t), t));
    }

    // `std::meta::wrapped_body()`: the function's own body, here; its value (or 0) in a local the
    // caller takes.
    LocalId lower_wrapped(CallExpr& c) {
        const types::Type* t     = c.type;
        bool               value = t && !t->is(Kind::void_) && !t->is(Kind::never);
        if (value && !passable(t)) fail(c.span, "results of type " + types::to_string(t));
        LocalId out  = value ? add_local(t, "wrapped.value", nullptr, c.span) : 0;
        BlockId next = new_block("wrapped.end");
        wrapped_.push_back(Wrapped{out, next, scopes_.size()});
        scopes_.push_back(Scope{});
        statements(*c.wrapped);
        if (Expr* tail = c.wrapped->tail.get()) {
            if (value && !ends_nowhere(*tail)) value_into(local_place(out), *tail);
            else effect(*tail);
        }
        note_drops(scopes_.size() - 1, closing(*c.wrapped), "drop");
        close_scope();
        wrapped_.pop_back();
        go_to(next);
        start(next);
        if (value && owned(t)) own(out);
        return out;
    }

    void result_into(Expr& e) {
        const types::Type* r = fn_.result();
        if (!r->is(Kind::reference)) {
            into(local_place(0), e);
            return;
        }
        if (ends_nowhere(e)) {
            effect(e);
            return;
        }
        assign(local_place(0), use_of(ref_operand(e, r), r));
    }

    // The value of `e` as an operand: a constant, a place, or a temporary holding the computation.
    Operand operand(Expr& e) {
        Rvalue r = rvalue(e);
        if (r.kind == Rvalue::Kind::use) return std::move(r.operands[0]);
        LocalId t = temp(r.type);
        assign(local_place(t), std::move(r));
        return read(local_place(t));
    }

    // The value of `e` as one computation.
    // What lowering had done, to take back a part that turns out not to be expressible (computed()).
    struct Mark {
        std::size_t            blocks, locals, statements, scopes, owned, loops;
        BlockId                cur;
        Terminator             terminator;
        std::optional<LocalId> this_;
        bool                   at_call;
        Span                   span;
    };

    Mark mark() const {
        return Mark{fn_.blocks.size(), fn_.locals.size(), fn_.blocks[cur_].statements.size(), scopes_.size(),
                    scopes_.empty() ? 0 : scopes_.back().owned.size(), loops_.size(), cur_, fn_.blocks[cur_].terminator, this_, at_call_,
                    stmt_span_};
    }

    void rollback(const Mark& m) {
        fn_.blocks.resize(m.blocks);
        cur_ = m.cur;
        fn_.blocks[cur_].statements.resize(m.statements);
        fn_.blocks[cur_].terminator = m.terminator;
        for (auto it = locals_.begin(); it != locals_.end();) {
            if (it->second >= m.locals) it = locals_.erase(it);
            else ++it;
        }
        fn_.locals.resize(m.locals);
        scopes_.resize(m.scopes);
        if (!scopes_.empty()) scopes_.back().owned.resize(m.owned);
        loops_.resize(m.loops);
        this_      = m.this_;
        at_call_   = m.at_call;
        stmt_span_ = m.span;
    }

    // Whether the AST code can compute `e` in an EIR body, reading the locals where EIR keeps them:
    // it only reads (it moves nothing EIR tracks, and has no control flow of its own), and it is not
    // a wrapped body (spec 26), which the AST code places into its own function.
    static bool computable(Expr& e) {
        if (!reads_only(e)) return false;
        bool ok = true;
        ast::walk_exprs(e, [&](Expr& x) {
            if (x.kind == ExprKind::call && x.as<CallExpr>().callee->kind == ExprKind::path) {
                const auto& segs = x.as<CallExpr>().callee->as<PathExpr>().path.segments;
                if (!segs.empty() && segs.back().name == "wrapped_body") ok = false;
            }
            return ok;
        });
        return ok;
    }

    // `e` as the AST code computes it (EIR's `builtin` of the whole expression), after `failure` said
    // EIR can't express it; the failure stands when the AST code can't do it here either.
    Rvalue computed(Expr& e, const Unsupported& failure) {
        if (!e.type || e.type->is(Kind::reference) || !computable(e)) throw failure;
        const types::Type* t = e.conversion != Expr::Conversion::none && e.converted_to ? e.converted_to : e.type;
        if (e.conversion != Expr::Conversion::none && !e.converted_to) throw failure;
        if (!t->is(Kind::void_) && !t->is(Kind::never) && !valued(t)) throw failure;
        Rvalue r;
        r.kind         = Rvalue::Kind::builtin;
        r.builtin_expr = &e;
        r.type         = t;
        r.span         = e.span;
        r.reads        = named_locals(e);
        return r;
    }

    // The text of std::print & co. whose holes don't only read (`{t.join()}`, `{f(mut x)}`): EIR
    // evaluates the holes in order, as the AST code would, and the AST code formats the values. A
    // hole naming an owned value it only reads stays the AST code's (a copy would take it away);
    // nothing evaluated before it can change it but a hole that changes things, which is rare.
    void evaluate_text(Expr& arg, Rvalue& r) {
        bool fstring = arg.kind == ExprKind::string_literal && arg.as<LiteralExpr>().token_kind == TokenKind::format_string_literal;
        std::vector<Expr*> holes;
        if (fstring) {
            for (FormatPart& part : arg.as<LiteralExpr>().format_parts) {
                if (part.expr) holes.push_back(part.expr.get());
            }
        } else {
            holes.push_back(&arg);
        }
        for (Expr* h : holes) {
            const types::Type* ht = types::strip_ref(h->type);
            if (!ht) fail(h->span, "this hole of an f-string");
            if (reads_only(*h) && names_place(*h) && !plain(ht)) continue;   // read where it is
            if (!valued(ht) && h->conversion != Expr::Conversion::string_to_str) fail(h->span, "this hole of an f-string");
            bool by_value = is_scalar(ht) || is_str(ht) || is_tag_enum(ht) || h->conversion == Expr::Conversion::string_to_str;
            if (by_value) {   // a value (a std::string's text: a view of it); the AST code formats others at their address
                r.operands.push_back(operand(*h));
            } else {   // in a temporary EIR drops after the statement; the AST code gets its address
                Operand o;
                o.kind     = Operand::Kind::ref;
                o.ref_type = tc_.reference(ht, false);
                o.place    = local_place(value_in_temp(*h));
                r.operands.push_back(std::move(o));
            }
            r.evaluated.push_back(h);
        }
    }

    // The locals `e` names (and `this`): what the AST code computing it reads where EIR keeps them.
    std::vector<LocalId> named_locals(Expr& e) {
        std::vector<LocalId> out;
        ast::walk_exprs(e, [&](Expr& x) {
            if (x.kind == ExprKind::path && x.as<PathExpr>().symbol) {
                if (auto it = locals_.find(x.as<PathExpr>().symbol); it != locals_.end()) out.push_back(it->second);
            }
            if (x.kind == ExprKind::this_ && this_) out.push_back(*this_);
            return true;
        });
        return out;
    }

    // An expression's value; what EIR can't express but only reads, the AST code computes.
    Rvalue rvalue(Expr& e) {
        Mark m = mark();
        try {
            return rvalue_of(e);
        } catch (const Unsupported& failure) {
            rollback(m);
            return computed(e, failure);
        }
    }

    Rvalue rvalue_of(Expr& e) {
        if (e.conversion != Expr::Conversion::none) note(Statement::NoteKind::conversion, &e);
        if (e.conversion == Expr::Conversion::string_to_str) return string_view(e);
        if (e.conversion == Expr::Conversion::to_callable) return callable(e);
        if (e.conversion == Expr::Conversion::literal_to_string || e.conversion == Expr::Conversion::pointer_upcast ||
            e.conversion == Expr::Conversion::distinct_value) {
            return converted(e);
        }
        if (e.conversion != Expr::Conversion::none) fail(e.span, "implicit conversions");
        if (ends_nowhere(e) || is_void(e)) fail(e.span, "a value of type " + (e.type ? types::to_string(e.type) : std::string("?")));
        const types::Type* t = value_type(e);
        if (is_constant(e)) return use_of(constant_of(t, &e), t);
        if (std::optional<Place> p = place_of(e)) return use_of(read(std::move(*p)), t);
        switch (e.kind) {
        case ExprKind::member: {   // a field of a temporary: `make().x`, `make_pointer()->x`
            auto& m = e.as<MemberExpr>();
            if (m.object->constant) fail(e.span, "reflection");
            LocalId object = value_in_temp(*m.object);
            if (owned(t) && fn_.locals[object].owned) return field_taken(object, m, t);
            return use_of(copy_of(project(local_place(object), m)), t);
        }
        case ExprKind::unary: return unary(e.as<UnaryExpr>(), t);
        case ExprKind::binary: {
            auto& bx = e.as<BinaryExpr>();
            if (bx.op == TokenKind::amp_amp || bx.op == TokenKind::pipe_pipe) break;
            return binary(bx, t);
        }
        case ExprKind::call: return call(e.as<CallExpr>(), t);
        case ExprKind::cast:
            if (is_simd(t) || is_simd(types::strip_ref(e.as<CastExpr>().operand->type))) return backend_value(e, {e.as<CastExpr>().operand.get()}, t);
            return cast(e.as<CastExpr>(), t);
        case ExprKind::index:   // a lane: `v[i]`
            if (!e.as<IndexExpr>().op_symbol && is_simd(types::strip_ref(e.as<IndexExpr>().object->type))) {
                return backend_value(e, {e.as<IndexExpr>().object.get(), e.as<IndexExpr>().index.get()}, t);
            }
            fail(e.span, unsupported_kind(e));
        case ExprKind::struct_literal: return aggregate(e.as<StructLiteralExpr>(), t);
        case ExprKind::default_: {
            Rvalue r;
            r.kind = Rvalue::Kind::default_;
            r.type = t;
            r.span = e.span;
            return r;
        }
        case ExprKind::await_: return use_of(read(local_place(lower_await(e.as<AwaitExpr>()))), t);
        case ExprKind::lambda: return closure(e.as<LambdaExpr>(), t);
        case ExprKind::string_literal: {   // an f-string kept unformatted (spec 19): its holes only read
            auto& lit = e.as<LiteralExpr>();
            if (lit.token_kind != TokenKind::format_string_literal || !t->is(Kind::external) || t->name != "std::format_args") {
                fail(e.span, unsupported_kind(e));
            }
            Rvalue r;
            r.kind   = Rvalue::Kind::format_args;
            r.type   = t;
            r.span   = e.span;
            r.format = &lit;
            for (FormatPart& part : lit.format_parts) {   // a hole that does more than read (`{if (c) { "a" } else { "b" }}`): EIR's, in a temporary
                if (!part.expr || reads_only(*part.expr)) continue;
                const types::Type* ht = types::strip_ref(part.expr->type);
                if (!ht || !valued(ht)) fail(part.expr->span, "this hole of an f-string");
                Operand o;
                o.kind     = Operand::Kind::ref;
                o.ref_type = tc_.reference(ht, false);
                o.place    = local_place(value_in_temp(*part.expr));
                r.operands.push_back(std::move(o));
                r.evaluated.push_back(part.expr.get());
            }
            return r;
        }
        case ExprKind::list: return list(e.as<ListExpr>(), t);
        case ExprKind::tuple: {
            if (!t->is(Kind::tuple) || t->args.size() != e.as<TupleExpr>().elements.size()) fail(e.span, "this tuple");
            Rvalue r;
            r.kind = Rvalue::Kind::tuple;
            r.type = t;
            r.span = e.span;
            for (std::size_t i = 0; i < t->args.size(); ++i) {
                Expr& x = *e.as<TupleExpr>().elements[i];
                r.operands.push_back(t->args[i]->is(Kind::reference) ? ref_operand(x, t->args[i]) : operand(x));
            }
            return r;
        }
        case ExprKind::if_:
        case ExprKind::block:
        case ExprKind::match:
        case ExprKind::try_: break;
        default: fail(e.span, unsupported_kind(e));
        }
        LocalId slot = temp(t);   // `if`, a block, `match`, `try`, `&&` / `||`: they write the temporary
        into(local_place(slot), e);
        return use_of(read(local_place(slot)), t);
    }

    // `[captures](params) { body }`: its closure, each capture's value (or address) in order. The
    // body is a function of its own (lower_lambda).
    Rvalue closure(LambdaExpr& l, const types::Type* t) {
        Rvalue r;
        r.kind   = Rvalue::Kind::closure;
        r.type   = t;
        r.span   = l.span;
        r.lambda = &l;
        for (Capture& c : l.captures) {
            const types::Type* ct = c.symbol ? c.symbol->type : nullptr;
            if (!ct) fail(c.span, "this capture");
            if (c.kind == CaptureKind::init) {
                r.operands.push_back(ct->is(Kind::reference) ? ref_operand(*c.init, ct) : operand(*c.init));
                continue;
            }
            if (!c.captured) fail(c.span, "this capture");
            Place p = symbol_place(c.captured, c.span);
            if (c.kind == CaptureKind::ref || c.kind == CaptureKind::mut_ref) {
                Operand o;
                o.kind     = Operand::Kind::ref;
                o.ref_type = ct;
                o.place    = std::move(p);
                r.operands.push_back(std::move(o));
            } else {
                r.operands.push_back(c.kind == CaptureKind::move ? read(std::move(p)) : copy_of(std::move(p)));
            }
        }
        return r;
    }

    static bool is_simd(const types::Type* t) { return t && (t->is(Kind::vector) || t->is(Kind::mask)); }

    // An operation the backend generates from the expression with the operands' values EIR
    // computed: one on SIMD values (spec 34, its checks and lane rules), a checked cast, a distinct
    // type around an owned value.
    Rvalue backend_value(Expr& e, std::vector<Expr*> operands, const types::Type* t) {
        if (!t->is(Kind::void_) && !valued(t)) fail(e.span, "results of type " + types::to_string(t));
        Rvalue r;
        r.kind         = Rvalue::Kind::builtin;
        r.builtin_expr = &e;
        r.type         = t;
        r.span         = e.span;
        for (Expr* o : operands) r.operands.push_back(operand(*o));
        return r;
    }

    // `[a, b, c]` as the std::array, raw array or span its context gave it: the backend lays the
    // elements out (static data when they are all constants).
    Rvalue list(ListExpr& l, const types::Type* t) {
        bool to_array = t->is(Kind::array) || types::is_std_instance(t, "array");
        bool to_span  = types::is_std_instance(t, "span") || types::is_std_instance(t, "span_mut");
        if (!to_array && !to_span && !is_simd(t)) fail(l.span, "lists of type " + types::to_string(t));
        Rvalue r;
        r.kind = Rvalue::Kind::list;
        r.type = t;
        r.span = l.span;
        r.list = &l;
        for (ExprPtr& x : l.elements) r.operands.push_back(operand(*x));
        return r;
    }

    // `e`'s value converted implicitly (spec 07, 19, 34): the value first, then the conversion.
    Rvalue converted(Expr& e) {
        const types::Type* to = e.converted_to;
        if (!to || !valued(to)) fail(e.span, "implicit conversions");
        Rvalue r;
        r.kind       = Rvalue::Kind::convert;
        r.type       = to;
        r.span       = e.span;
        r.conversion = e.conversion;
        e.conversion = Expr::Conversion::none;
        try {
            r.operands.push_back(operand(e));
        } catch (...) {
            e.conversion = r.conversion;
            throw;
        }
        e.conversion = r.conversion;
        return r;
    }

    // A lambda (or a variable holding one) where a `std::function`, `std::inline_function` or
    // `std::fn_ptr` is wanted (spec 18).
    Rvalue callable(Expr& e) {
        const types::Type* to = e.converted_to;
        const types::Type* ct = types::strip_ref(e.type);
        if (!to || !ct || !ct->is(Kind::closure) || !valued(to) || !valued(ct)) fail(e.span, "implicit conversions");
        Rvalue r;
        r.kind = Rvalue::Kind::callable;
        r.type = to;
        r.span = e.span;
        e.conversion = Expr::Conversion::none;   // the lambda itself, then the callable made of it
        try {
            r.operands.push_back(operand(e));
        } catch (...) {
            e.conversion = Expr::Conversion::to_callable;
            throw;
        }
        e.conversion = Expr::Conversion::to_callable;
        return r;
    }

    // A call of a value: a lambda's closure, a `std::fn_ptr`, a `std::function` (spec 18).
    Rvalue value_call(CallExpr& c, const types::Type* ct, const types::Type* t) {
        if (!t->is(Kind::void_) && !t->is(Kind::never) && !passable(t)) fail(c.span, "results of type " + types::to_string(t));
        if (ct->args.size() != c.args.size() + 1) fail(c.span, "this call");
        Rvalue r;
        r.kind = Rvalue::Kind::call;
        r.type = t;
        r.span = c.span;
        if (ct->is(Kind::closure)) {
            r.lambda = tc_.lambda_of(ct);
            if (!r.lambda || !valued(ct)) fail(c.span, "calls of this lambda");
            bool changes = std::any_of(r.lambda->captures.begin(), r.lambda->captures.end(), [](const Capture& k) { return k.is_mut; });
            r.operands.push_back(ref_operand(*c.callee, tc_.reference(ct, changes)));
        } else if (ct->is(Kind::fn_ptr)) {
            r.operands.push_back(operand(*c.callee));
        } else {
            r.operands.push_back(ref_operand(*c.callee, tc_.reference(ct, false)));
        }
        for (std::size_t i = 0; i < c.args.size(); ++i) {
            const types::Type* pt = ct->args[i];
            if (!passable(pt)) fail(c.args[i]->span, "arguments of type " + types::to_string(pt));
            if (pt->is(Kind::reference)) r.operands.push_back(ref_operand(*c.args[i], pt));
            else r.operands.push_back(operand(*c.args[i]));
        }
        return r;
    }

    // A `std::string` read as a `std::str` (spec 19): `std::string::as_str` on its address; a
    // temporary string lives as the AST backend's (object_address) do.
    Rvalue string_view(Expr& e) {
        const types::Type* st   = types::strip_ref(e.type);
        const Symbol*      view = nullptr;
        if (st && st->is(Kind::user) && st->symbol) {
            if (auto it = st->symbol->members.find("as_str"); it != st->symbol->members.end()) view = it->second.front();
        }
        const FunctionDecl* f = view ? body_decl(view) : nullptr;
        if (!f || !f->result) fail(e.span, "this std::string");
        Rvalue r;
        r.kind   = Rvalue::Kind::call;
        r.callee = view;
        r.type   = tc_.lower(*f->result, sema::substitution_of(view));
        r.span   = e.span;
        e.conversion = Expr::Conversion::none;   // the string itself, then the view of it
        try {
            r.operands.push_back(ref_operand(e, tc_.reference(st, false)));
        } catch (...) {
            e.conversion = Expr::Conversion::string_to_str;
            throw;
        }
        e.conversion = Expr::Conversion::string_to_str;
        return r;
    }

    // The compiler's own functions and methods EIR passes the values of the arguments to: the
    // backend generates them from the call with these values (their code reads each argument once,
    // with gen_expr). Null for any other.
    std::optional<Rvalue> builtin(CallExpr& c, const types::Type* t) {
        static const std::set<std::string> raw = {"read", "write", "allocate", "reallocate", "free", "drop", "str_from",
                                                  "static_str_from", "atomic_load", "atomic_store", "atomic_exchange",
                                                  "atomic_fetch_add", "atomic_fetch_sub", "atomic_fetch_and", "atomic_fetch_or",
                                                  "atomic_fetch_xor", "atomic_compare_exchange", "atomic_fence", "cycle_counter",
                                                  "spin_hint", "assume", "prefetch_read", "prefetch_write", "copy", "futex_wait",
                                                  "futex_wake", "futex_wait_for"};
        // `std::` functions the compiler makes from the values of their arguments.
        static const std::set<std::string> values = {"bit_cast", "trailing_zeros", "leading_zeros", "count_ones", "rotate_left",
                                                     "rotate_right", "checked_add", "checked_sub", "checked_mul", "saturating_add",
                                                     "saturating_sub", "saturating_mul"};
        static const std::set<std::string> text = {"print", "println", "eprint", "eprintln", "format", "panic"};
        Expr* receiver = nullptr;
        if (c.callee->kind == ExprKind::path) {
            const auto& segs = c.callee->as<PathExpr>().path.segments;
            bool is_raw  = segs.size() == 3 && segs[0].name == "std" && segs[1].name == "raw" && raw.contains(segs[2].name);
            bool is_text = segs.size() == 2 && segs[0].name == "std" && text.contains(segs[1].name);
            bool is_value = segs.size() == 2 && segs[0].name == "std" && values.contains(segs[1].name);
            // SIMD: `std::simd::x86::...` intrinsics, `f32x8::splat(x)` and the like
            bool is_simd_call = (segs.size() >= 2 && segs[0].name == "std" && segs[1].name == "simd") || is_simd(t);
            if (c.callee->as<PathExpr>().symbol || !(is_raw || is_text || is_value || is_simd_call)) return std::nullopt;
            if (is_text) {   // the backend writes the text: what only reads it reads itself, the rest EIR evaluates first
                if (c.wrapped || c.args.size() != 1) fail(c.span, "this call of std::" + segs[1].name);
                if (segs[1].name == "panic") t = tc_.never();   // the statement after it is never reached
                else if (segs[1].name != "format") t = tc_.void_();
                else if (!valued(t)) fail(c.span, "results of type " + types::to_string(t));
                Rvalue r;
                r.kind         = Rvalue::Kind::builtin;
                r.builtin_call = &c;
                r.type         = t;
                r.span         = c.span;
                if (!reads_only(*c.args[0])) evaluate_text(*c.args[0], r);
                r.reads = named_locals(c);
                return r;
            }
        } else if (c.callee->kind == ExprKind::member) {
            auto& me = c.callee->as<MemberExpr>();
            if (me.symbol || me.object->constant || me.arrow || me.name.segments.empty()) return std::nullopt;
            const types::Type* ot   = types::strip_ref(me.object->type);
            const std::string& name = me.name.segments.back().name;
            static const std::set<std::string> span_simd = {"load", "store", "gather", "scatter", "load_block", "store_block"};
            bool known = (ot && ot->is(Kind::pointer) && name == "offset") || is_simd(ot) ||
                         ((types::is_std_instance(ot, "span") || types::is_std_instance(ot, "span_mut")) && span_simd.contains(name)) ||
                         (is_str(ot) && (name == "length" || name == "as_ptr" || name == "is_empty") && c.args.empty()) ||
                         (ot && (ot->is_integer() || ot->is_float()) && types::is_number_method(ot, name));
            if (!known) return std::nullopt;
            receiver = me.object.get();
        } else {
            return std::nullopt;
        }
        if (c.wrapped) return std::nullopt;
        if (!t->is(Kind::void_) && !valued(t)) fail(c.span, "results of type " + types::to_string(t));   // `std::raw::read` of an owned T too
        Rvalue r;
        r.kind         = Rvalue::Kind::builtin;
        r.builtin_call = &c;
        r.type         = t;
        r.span         = c.span;
        if (receiver) r.operands.push_back(operand(*receiver));
        for (ExprPtr& a : c.args) r.operands.push_back(operand(*a));
        return r;
    }

    // Whether `e` only reads what it names: no `move`, `mut`, lambda or control flow in it. Code
    // generation can then evaluate it from the AST without EIR knowing.
    // The callee's name in `c` (its last segment), where insights about the call point.
    static Span name_span_of(const CallExpr& c) {
        const Expr& callee = *c.callee;
        if (callee.kind == ExprKind::member && !callee.as<MemberExpr>().name.segments.empty()) {
            return callee.as<MemberExpr>().name.segments.back().span;
        }
        if (callee.kind == ExprKind::path && !callee.as<PathExpr>().path.segments.empty()) {
            return callee.as<PathExpr>().path.segments.back().span;
        }
        return callee.span;
    }

    static bool reads_only(Expr& e) {
        bool ok = true;
        ast::walk_exprs(e, [&](Expr& x) {
            switch (x.kind) {
            case ExprKind::unary: {
                const auto&        u = x.as<UnaryExpr>();
                const types::Type* t = u.operand->type ? types::strip_ref(u.operand->type) : nullptr;
                bool format_args = t && t->is(Kind::external) && t->name == "std::format_args";   // moved, but nothing to drop
                if ((u.op == UnaryOp::move && !format_args) || u.op == UnaryOp::mut_marker) ok = false;
                break;
            }
            case ExprKind::call: {   // a method that consumes its object moves it
                const Expr& callee = *x.as<CallExpr>().callee;
                const Symbol* m = callee.kind == ExprKind::member ? callee.as<MemberExpr>().symbol : nullptr;
                const FunctionDecl* f = m && m->kind == SymbolKind::method ? body_decl(m) : nullptr;
                if (f && f->is_move) ok = false;
                break;
            }
            case ExprKind::lambda:
            case ExprKind::block:
            case ExprKind::if_:
            case ExprKind::match:
            case ExprKind::try_:
            case ExprKind::return_:
            case ExprKind::break_:
            case ExprKind::continue_:
            case ExprKind::yield_:
            case ExprKind::await_:
            case ExprKind::while_:
            case ExprKind::for_: ok = false; break;
            default: break;
            }
            return ok;
        });
        return ok;
    }

    static std::string unsupported_kind(const Expr& e) {
        switch (e.kind) {
        case ExprKind::string_literal: return "strings";
        case ExprKind::nullptr_literal: return "'nullptr'";
        case ExprKind::this_: return "'this'";
        case ExprKind::path: return "this name";
        case ExprKind::index: return "indexing";
        case ExprKind::try_: return "'try'";
        case ExprKind::cast: return "casts";
        case ExprKind::bit: return "'bit'";
        case ExprKind::lambda: return "lambdas";
        case ExprKind::match: return "'match'";
        case ExprKind::tuple: return "tuples";
        case ExprKind::list: return "lists";
        case ExprKind::range: return "ranges";
        default: return "this expression";
        }
    }

    // Evaluates `e` into `dest`.
    void into(const Place& dest, Expr& e) {
        if (ends_nowhere(e)) {   // `return x` as a value: nothing is stored
            effect(e);
            return;
        }
        bool nested = e.kind == ExprKind::if_ || e.kind == ExprKind::match || e.kind == ExprKind::block || e.kind == ExprKind::try_;
        if (dest.type && dest.type->is(Kind::reference) && !nested) {   // a branch of a reference-valued `if` / `match`: an address
            assign(dest, use_of(ref_operand(e, dest.type), dest.type));
            return;
        }
        switch (e.kind) {
        case ExprKind::if_: {
            auto& i = e.as<IfExpr>();
            if (e.conversion != Expr::Conversion::none) fail(e.span, "implicit conversions");
            value_type(e);
            lower_if(i, &dest);
            return;
        }
        case ExprKind::match:
            if (e.conversion != Expr::Conversion::none) fail(e.span, "implicit conversions");
            value_type(e);
            lower_match(e.as<MatchExpr>(), &dest);
            return;
        case ExprKind::try_:
            if (e.conversion != Expr::Conversion::none) fail(e.span, "implicit conversions");
            value_type(e);
            lower_try(e.as<TryExpr>(), &dest);
            return;
        case ExprKind::block: {
            if (e.conversion != Expr::Conversion::none) fail(e.span, "implicit conversions");
            value_type(e);
            auto& b = e.as<BlockExpr>();
            if (!b.tail) fail(e.span, "a block without a value");
            scopes_.push_back(Scope{});
            statements(b);
            into(dest, *b.tail);
            note_drops(scopes_.size() - 1, closing(b), "drop");
            close_scope();
            return;
        }
        case ExprKind::binary: {
            auto& bx = e.as<BinaryExpr>();
            if (bx.op != TokenKind::amp_amp && bx.op != TokenKind::pipe_pipe) break;
            if (e.conversion != Expr::Conversion::none) fail(e.span, "implicit conversions");
            // t = lhs; if it decides the result, done; else t = rhs; dest = t. The result goes through a
            // temporary when the right side could read `dest` itself (`changed = edit() || changed`):
            // storing the left side into it first would lose what it held. An unnamed temporary as
            // `dest` can't be read by any expression, so it takes the result directly.
            bool    and_op = bx.op == TokenKind::amp_amp;
            bool    direct = !dest.global && dest.projections.empty() && !fn_.locals[dest.local].symbol &&
                             fn_.locals[dest.local].name.empty();
            Place   result = direct ? dest : local_place(temp(dest.type ? dest.type : e.type));
            assign(result, condition_value(*bx.lhs));
            BlockId rhs = new_block();
            BlockId end = new_block();
            if (and_op) branch(copy_of(result), rhs, end);
            else branch(copy_of(result), end, rhs);
            start(rhs);
            {
                Region only = conditional();
                assign(result, condition_value(*bx.rhs));
            }
            go_to(end);
            start(end);
            if (!direct) assign(dest, use_of(copy_of(result), result.type));
            return;
        }
        default: break;
        }
        assign(dest, rvalue(e));
    }

    // `e` for its effects only.
    void effect(Expr& e) {
        switch (e.kind) {
        case ExprKind::if_: lower_if(e.as<IfExpr>(), nullptr); return;
        case ExprKind::block: {
            auto& b = e.as<BlockExpr>();
            scopes_.push_back(Scope{});
            statements(b);
            if (b.tail) effect(*b.tail);
            note_drops(scopes_.size() - 1, closing(b), "drop");
            close_scope();
            return;
        }
        case ExprKind::while_: lower_while(e.as<WhileExpr>()); return;
        case ExprKind::match: lower_match(e.as<MatchExpr>(), nullptr); return;
        case ExprKind::try_: lower_try(e.as<TryExpr>(), nullptr); return;
        case ExprKind::for_: lower_for(e.as<ForExpr>()); return;
        case ExprKind::return_: lower_return(e.as<ReturnExpr>()); return;
        case ExprKind::await_: lower_await(e.as<AwaitExpr>()); return;   // a result that needs dropping is a temporary of the statement
        case ExprKind::yield_: {
            if (!fn_.is_generator) fail(e.span, "'yield' outside a generator");
            into(local_place(fn_.yield_local), *e.as<YieldExpr>().value);
            suspend();
            return;
        }
        case ExprKind::break_:
        case ExprKind::continue_: {
            if (loops_.empty()) fail(e.span, "'break' outside a loop");
            note_drops(loops_.back().scope, e.span, "exit-drop");
            drops_from(loops_.back().scope);
            go_to(e.kind == ExprKind::break_ ? loops_.back().exit : loops_.back().next);
            return;
        }
        case ExprKind::call: {   // the callee first: why a call isn't covered is the more useful reason
            if (e.conversion != Expr::Conversion::none) fail(e.span, "implicit conversions");
            if (e.as<CallExpr>().wrapped) {
                if (LocalId out = lower_wrapped(e.as<CallExpr>()); out && owned(fn_.locals[out].type)) drop(local_place(out));
                return;
            }
            if (!e.type) fail(e.span, "expressions of an unknown type");
            Mark   m = mark();
            Rvalue r;
            try {
                r = call(e.as<CallExpr>(), e.type);
            } catch (const Unsupported& failure) {   // what only reads, the AST code computes
                rollback(m);
                r = computed(e, failure);
            }
            if (owned(e.type)) {   // a value nobody takes: destroyed at once
                LocalId t = temp(e.type);
                assign(local_place(t), std::move(r));
                drop(local_place(t));
                return;
            }
            Statement s;
            s.kind  = Statement::Kind::eval;
            s.value = std::move(r);
            emit(std::move(s));
            if (ends_nowhere(e)) terminate(Terminator::Kind::unreachable);
            return;
        }
        default: break;
        }
        if (is_void(e)) fail(e.span, unsupported_kind(e));
        if (is_constant(e) || names_place(e)) {
            value_type(e);
            return;
        }
        Rvalue r = rvalue(e);
        if (r.kind == Rvalue::Kind::use) return;
        if (owned(r.type)) {   // a value nobody takes: destroyed at once
            LocalId t = temp(r.type);
            assign(local_place(t), std::move(r));
            drop(local_place(t));
            return;
        }
        Statement s;
        s.kind  = Statement::Kind::eval;
        s.value = std::move(r);
        emit(std::move(s));
    }

    // A condition as a bool: an integer is compared with zero (spec 02).
    Rvalue condition_value(Expr& e) {
        const types::Type* t = types::strip_ref(e.type);
        if (t && (t->is_integer() || t->is(Kind::pointer))) {   // not zero, not null
            note(Statement::NoteKind::condition, &e);
            Rvalue r;
            r.kind         = Rvalue::Kind::binary;
            r.op           = TokenKind::bang_eq;
            r.type         = tc_.bool_();
            r.operand_type = t;
            r.rhs_type     = t;
            r.span         = e.span;
            r.operands.push_back(operand(e));
            r.operands.push_back(constant_of(t, nullptr, 0));
            return r;
        }
        if (!t || !t->is(Kind::bool_)) fail(e.span, "conditions of type " + (t ? types::to_string(t) : std::string("?")));
        return rvalue(e);
    }

    Operand condition(Expr& e) {
        Rvalue r = condition_value(e);
        if (r.kind == Rvalue::Kind::use) return std::move(r.operands[0]);
        LocalId t = temp(tc_.bool_());
        assign(local_place(t), std::move(r));
        return copy_of(local_place(t));
    }

    Rvalue unary(UnaryExpr& u, const types::Type* t) {
        if (u.op_symbol) fail(u.span, "user-defined operators");
        if (u.distinct_result) return backend_value(u, {u.operand.get()}, t);   // on the underlying value (spec 34)
        if (u.op == UnaryOp::move || u.op == UnaryOp::mut_marker) {
            if (LocalId l = u.op == UnaryOp::move ? owned_named(u) : 0) note(Statement::NoteKind::move, nullptr, l, u.span);
            return rvalue(*u.operand);
        }
        if (u.op == UnaryOp::address_of || u.op == UnaryOp::address_of_mut) {   // `&x`: a raw pointer (spec 13)
            if (!t->is(Kind::pointer)) fail(u.span, "'&' giving this type");
            return use_of(ref_operand(*u.operand, t), t);
        }
        if (is_simd(types::strip_ref(u.operand->type))) return backend_value(u, {u.operand.get()}, t);
        Rvalue r;
        r.kind     = Rvalue::Kind::unary;
        r.unary_op = u.op;
        r.type     = t;
        r.span     = u.span;
        switch (u.op) {
        case UnaryOp::negate:
            if (!t->is_integer() && !t->is_float()) fail(u.span, "'-' on this type");
            r.operand_type = t;
            r.operands.push_back(operand(*u.operand));
            return negation(std::move(r));
        case UnaryOp::logical_not:
            r.operand_type = tc_.bool_();
            r.operands.push_back(condition(*u.operand));
            return r;
        case UnaryOp::bit_not:
            if (!t->is_integer() && !t->is(Kind::bool_)) fail(u.span, "'~' on this type");
            r.operand_type = t;
            r.operands.push_back(operand(*u.operand));
            return r;
        default: fail(u.span, "this unary operator");
        }
    }

    Rvalue binary(BinaryExpr& bx, const types::Type* t) {
        if (bx.distinct_result) return backend_value(bx, {bx.lhs.get(), bx.rhs.get()}, t);   // on the underlying values (spec 34)
        if (bx.op_symbol) {   // `operator==`, `operator<=>`, `operator+`, ... (spec 16)
            Rvalue r = operator_call(bx.op_symbol, *bx.lhs, {bx.rhs.get()}, bx.span);
            switch (bx.op) {
            case TokenKind::bang_eq: {
                Rvalue n;
                n.kind         = Rvalue::Kind::unary;
                n.unary_op     = UnaryOp::logical_not;
                n.type         = tc_.bool_();
                n.operand_type = tc_.bool_();
                n.span         = bx.span;
                n.operands.push_back(in_temp(std::move(r)));
                return n;
            }
            case TokenKind::less:
            case TokenKind::less_eq:
            case TokenKind::greater:
            case TokenKind::greater_eq: {   // `operator<=>`'s result against 0
                const types::Type* ot = r.type;
                if (!ot->is_integer() || !ot->is_signed) fail(bx.span, "comparing through this 'operator<=>'");
                return compare(bx.op, in_temp(std::move(r)), constant_of(ot, nullptr, 0), ot, bx.span);
            }
            default: return r;
            }
        }
        const types::Type* lt      = types::strip_ref(bx.lhs->type);
        bool               address = lt && (lt->is(Kind::pointer) || lt->is(Kind::nullptr_) || is_tag_enum(lt));
        bool               text    = is_str(lt);   // compared byte by byte (spec 19)
        if (text) {
            switch (bx.op) {
            case TokenKind::eq_eq:
            case TokenKind::bang_eq:
            case TokenKind::less:
            case TokenKind::less_eq:
            case TokenKind::greater:
            case TokenKind::greater_eq: break;
            default: fail(bx.span, "this operator on strings");
            }
        }
        if (address && bx.op != TokenKind::eq_eq && bx.op != TokenKind::bang_eq) fail(bx.span, "this operator on these values");
        if (is_simd(lt) || is_simd(types::strip_ref(bx.rhs->type))) return backend_value(bx, {bx.lhs.get(), bx.rhs.get()}, t);
        if (!is_scalar(lt) && !address && !text) {
            fail(bx.span, "operators on values of type " + (lt ? types::to_string(lt) : std::string("?")));
        }
        switch (bx.op) {
        case TokenKind::spaceship: fail(bx.span, "'<=>'");
        case TokenKind::less:
        case TokenKind::less_eq:
        case TokenKind::greater:
        case TokenKind::greater_eq:
            if (lt->is(Kind::bool_)) fail(bx.span, "comparing these values");
            break;
        default: break;
        }
        Rvalue r;
        r.kind         = Rvalue::Kind::binary;
        r.op           = bx.op;
        r.type         = t;
        r.operand_type = lt;
        r.rhs_type     = bx.rhs->type;
        r.span         = bx.span;
        r.operands.push_back(operand(*bx.lhs));
        r.operands.push_back(operand(*bx.rhs));
        return arithmetic(std::move(r));
    }

    // --- checks (spec 16), written out --------------------------------------------------------------

    static u128 low_bits(int bits) { return bits >= 128 ? ~u128{0} : (u128{1} << bits) - 1; }

    Operand in_temp(Rvalue r) {
        LocalId t = temp(r.type);
        assign(local_place(t), std::move(r));
        return copy_of(local_place(t));
    }

    void assert_(Statement::AssertKind kind, std::vector<Operand> operands, const std::string& symbol, const Rvalue& op) {
        Statement s;
        s.kind             = Statement::Kind::assert_;
        s.assert_kind      = kind;
        s.text             = symbol;
        s.value.kind       = Rvalue::Kind::use;
        s.value.operands   = std::move(operands);
        s.value.operand_type = op.operand_type;
        s.value.rhs_type   = op.rhs_type;
        s.value.span       = op.span;
        emit(std::move(s));
    }

    // An integer operation that can fail becomes its checks, then the operation that no longer can:
    // + - * through `CheckedAdd` and its overflow flag, / and % after the divisor's (and for
    // signed /, MIN / -1's) checks, shifts after the count's. The asserts carry what the panic
    // message names, so it reads as before. A mode that wraps or masks leaves the operation as it is.
    Rvalue arithmetic(Rvalue r) {
        const types::Type* t = r.operand_type;
        if (!t || !t->is_integer()) return r;
        Operand a = r.operands[0];
        Operand b = r.operands[1];
        switch (r.op) {
        case TokenKind::plus:
        case TokenKind::minus:
        case TokenKind::star: {
            if (modes_.overflow_wraps) return r;
            const char* symbol = r.op == TokenKind::plus ? "+" : r.op == TokenKind::minus ? "-" : "*";
            Rvalue pair = r;
            pair.kind   = Rvalue::Kind::checked;
            pair.type   = tc_.tuple({t, tc_.bool_()});
            LocalId p   = temp(pair.type);
            assign(local_place(p), std::move(pair));
            Place sum = local_place(p), flag = local_place(p);
            sum.projections.push_back(Projection{Projection::Kind::element, nullptr, t, 0});
            sum.type = t;
            flag.projections.push_back(Projection{Projection::Kind::element, nullptr, tc_.bool_(), 1});
            flag.type = tc_.bool_();
            Rvalue fine;
            fine.kind         = Rvalue::Kind::unary;
            fine.unary_op     = UnaryOp::logical_not;
            fine.type         = tc_.bool_();
            fine.operand_type = tc_.bool_();
            fine.span         = r.span;
            fine.operands.push_back(copy_of(flag));
            assert_(Statement::AssertKind::overflow, {in_temp(std::move(fine)), a, b}, symbol, r);
            return use_of(copy_of(sum), t);
        }
        case TokenKind::slash:
        case TokenKind::percent: {
            const char* symbol = r.op == TokenKind::slash ? "/" : "%";
            Operand nonzero = in_temp(compare(TokenKind::bang_eq, b, constant_of(t, nullptr, 0), t, r.span));
            assert_(Statement::AssertKind::division_by_zero, {nonzero}, symbol, r);
            if (r.op == TokenKind::slash && t->is_signed) {   // MIN / -1 doesn't fit
                Operand minimum  = constant_of(t, nullptr, u128{1} << (t->bits - 1));
                Operand minus    = constant_of(t, nullptr, low_bits(static_cast<int>(t->bits)));
                Operand is_min   = in_temp(compare(TokenKind::eq_eq, a, minimum, t, r.span));
                Operand is_minus = in_temp(compare(TokenKind::eq_eq, b, minus, t, r.span));
                Rvalue  both;
                both.kind         = Rvalue::Kind::binary;
                both.op           = TokenKind::amp;
                both.type         = tc_.bool_();
                both.operand_type = tc_.bool_();
                both.rhs_type     = tc_.bool_();
                both.span         = r.span;
                both.operands     = {is_min, is_minus};
                Rvalue fine;
                fine.kind         = Rvalue::Kind::unary;
                fine.unary_op     = UnaryOp::logical_not;
                fine.type         = tc_.bool_();
                fine.operand_type = tc_.bool_();
                fine.span         = r.span;
                fine.operands.push_back(in_temp(std::move(both)));
                assert_(Statement::AssertKind::overflow, {in_temp(std::move(fine)), a, b}, symbol, r);
            }
            r.unchecked = true;
            return r;
        }
        case TokenKind::shl:
        case TokenKind::shr:
            if (modes_.shifts_mask) return r;
            assert_(Statement::AssertKind::shift_range, {b}, r.op == TokenKind::shl ? "<<" : ">>", r);
            r.unchecked = true;
            return r;
        default: return r;
        }
    }

    // `-x` on an integer: MIN has no negation.
    Rvalue negation(Rvalue r) {
        const types::Type* t = r.operand_type;
        if (!t || !t->is_integer()) return r;
        Operand minimum = constant_of(t, nullptr, u128{1} << (t->bits - 1));
        Operand fine    = in_temp(compare(TokenKind::bang_eq, r.operands[0], minimum, t, r.span));
        assert_(Statement::AssertKind::overflow, {fine, r.operands[0]}, "-", r);
        r.unchecked = true;
        return r;
    }

    // A direct call: a free function, a static method, or a method that isn't virtual, with the
    // receiver's address first. Reference parameters take addresses, the others values.
    Rvalue call(CallExpr& c, const types::Type* t) {
        if (std::optional<Rvalue> b = builtin(c, t)) return std::move(*b);
        if (c.wrapped) {
            LocalId out = lower_wrapped(c);
            if (!out) fail(c.span, "a wrapped body without a value here");
            return use_of(read(local_place(out)), fn_.locals[out].type);
        }
        if (const types::Type* ct = types::strip_ref(c.callee->type);
            ct && (ct->is(Kind::closure) || ct->is(Kind::fn_ptr) || ct->is(Kind::function))) {
            const Symbol* named = c.callee->kind == ExprKind::path ? c.callee->as<PathExpr>().symbol
                                : c.callee->kind == ExprKind::member ? c.callee->as<MemberExpr>().symbol : nullptr;
            if (!named || (named->kind != SymbolKind::function && named->kind != SymbolKind::method)) return value_call(c, ct, t);
        }
        const Symbol*        s = nullptr;
        std::optional<Operand> receiver;
        Rvalue::Dispatch     dispatch = Rvalue::Dispatch::direct;
        if (c.callee->kind == ExprKind::path && c.callee->as<PathExpr>().symbol &&
            c.callee->as<PathExpr>().symbol->kind == SymbolKind::alternative) {
            return alternative_call(c, c.callee->as<PathExpr>().symbol, t);
        }
        if (c.callee->kind == ExprKind::member) {   // value_or, expect, is_some, ... of std::option / std::result
            auto&              me = c.callee->as<MemberExpr>();
            const types::Type* ot = types::strip_ref(me.object->type);
            bool std_enum = !me.symbol && !me.object->constant && !me.name.segments.empty() &&
                            types::is_std_builtin_method(ot, me.name.segments.back().name);
            if (std_enum) return enum_method(c, me, ot, me.name.segments.back().name, t);
            if (ot && ot->is_resumable()) {   // `r.poll(mut w)`
                if (me.arrow || !passable(t) || c.args.size() != 1 || !c.args[0]->type) fail(c.span, "this resumable call");
                const types::Type* wt = types::strip_ref(c.args[0]->type);
                Rvalue r = resume(ref_operand(*me.object, tc_.reference(ot, true)), t, c.span);
                r.operands.push_back(ref_operand(*c.args[0], tc_.reference(wt, true)));
                return r;
            }
            if (ot && ot->is(Kind::generator)) {   // `g.next()`
                if (me.arrow || !passable(t)) fail(c.span, "this generator call");
                return resume(ref_operand(*me.object, tc_.reference(ot, true)), t, c.span);
            }
        }
        if (c.callee->kind == ExprKind::path) {
            s = c.callee->as<PathExpr>().symbol;
            if (!s) {
                std::string name;
                for (const PathSegment& seg : c.callee->as<PathExpr>().path.segments) name += (name.empty() ? "" : "::") + seg.name;
                fail(c.span, "calls of the compiler's own functions (" + name + ")");
            }
            if (s->kind != SymbolKind::function && s->kind != SymbolKind::method) fail(c.span, "calls of function values");
            if (has_self(s)) {   // a method of `this` called by its name
                if (!this_) fail(c.span, "calling a method without a receiver");
                receiver = this_operand(body_decl(s));
            }
        } else if (c.callee->kind == ExprKind::member) {
            auto& me = c.callee->as<MemberExpr>();
            s        = me.symbol;
            if (me.object->constant && me.object->constant->kind == ct::Value::Kind::alternative) return meta_alternative(c, me, t);
            if (me.object->constant && !me.object->type) fail(c.span, "reflection");
            if (s && s->kind == SymbolKind::function && is_str(types::strip_ref(me.object->type)) && !me.arrow) {
                // a std::str method: a library function, the text first (spec 19)
                const FunctionDecl* f = body_decl(s);
                if (!f || uninstantiated(s, f) || c.args.size() + 1 != f->params.size()) fail(c.span, "this std::str method");
                if (!t->is(Kind::void_) && !passable(t)) fail(c.span, "results of type " + types::to_string(t));
                Rvalue r;
                r.kind   = Rvalue::Kind::call;
                r.callee = s;
                r.type   = t;
                r.span   = c.span;
                std::vector<Expr*> args{me.object.get()};
                for (ExprPtr& a : c.args) args.push_back(a.get());
                arguments(r, s, f, args);
                return r;
            }
            if (!s && !me.arrow && c.args.empty() && !me.name.segments.empty() && me.name.segments.back().name == "clone") {
                const types::Type* ot = types::strip_ref(me.object->type);   // provided by the compiler (spec 05)
                if (!valued(ot)) fail(c.span, "clones of " + types::to_string(ot));
                if (plain(ot)) return use_of(operand(*me.object), ot);
                Rvalue r;
                r.kind = Rvalue::Kind::clone;
                r.type = ot;
                r.span = c.span;
                r.operands.push_back(ref_operand(*me.object, tc_.reference(ot, false)));
                return r;
            }
            if (!s || s->kind != SymbolKind::method) {
                std::string name = me.name.segments.empty() ? "?" : me.name.segments.back().name;
                const types::Type* ot = types::strip_ref(me.object->type);
                std::string        what = (ot ? types::to_string(ot) : "?") + "." + name;
                fail(c.span, "calls of the compiler's own methods and function values (" + what + ")");
            }
            const types::Type* object = types::strip_ref(me.object->type);
            if (me.arrow && object && object->is(Kind::pointer)) object = object->inner;
            std::optional<Place> pointee;   // `p->method()` through `operator*`
            const FunctionDecl* deref_f = me.deref_symbol ? body_decl(me.deref_symbol) : nullptr;
            const types::Type*  deref_t = deref_f && deref_f->result ? tc_.lower(*deref_f->result, sema::substitution_of(me.deref_symbol)) : nullptr;
            if (deref_t && deref_t->is(Kind::reference) && is_interface(deref_t->inner)) {   // `p->m()` on a smart pointer to an interface
                if (!has_self(s)) fail(c.span, "interface calls");
                receiver = smart_interface(*me.object, me.deref_symbol, me.span);
                dispatch = Rvalue::Dispatch::interface;
                object   = deref_t->inner;
            } else if (me.deref_symbol) {
                pointee = smart_deref(*me.object, me.deref_symbol, me.span);
                object  = pointee->type;
            }
            if (!object || !object->is(Kind::user)) fail(c.span, "methods of this type");
            const FunctionDecl* f = body_decl(s);
            if (dispatch == Rvalue::Dispatch::interface) {
                // `p->m()`: the receiver is set
            } else if (is_interface(object)) {   // through the table of an interface reference (spec 07)
                if (pointee || !has_self(s) || (f && f->is_move)) fail(c.span, "interface calls");
                receiver = me.arrow ? operand(*me.object) : interface_value(*me.object);
                dispatch = Rvalue::Dispatch::interface;
            } else if (has_self(s) && me.name.segments.size() == 1 && has_vtable(object->symbol)) {
                if (f && f->is_move) fail(c.span, "virtual calls of methods that consume 'this'");
                dispatch = Rvalue::Dispatch::virtual_;   // the object's own implementation
            }
            if (dispatch == Rvalue::Dispatch::interface) {
                // the receiver is set
            } else if (f && f->is_move) {   // the object goes to the method: moved into a local the method takes
                if (me.arrow || pointee) fail(c.span, "calls of methods that consume 'this' through a pointer");
                receiver = given(*me.object, object, c.span);
            } else if (has_self(s)) {
                const types::Type* self = tc_.reference(tc_.user(s->parent), f && f->is_mut);
                if (pointee) {
                    if (!derives(pointee->type, self->inner)) fail(c.span, "this call");
                    Operand o;
                    o.kind     = Operand::Kind::ref;
                    o.ref_type = self;
                    o.place    = *pointee;
                    receiver   = std::move(o);
                } else {
                    receiver = me.arrow ? operand(*me.object) : ref_operand(*me.object, self);
                }
            }
        } else {
            fail(c.span, "calls of function values");
        }
        const FunctionDecl* f = body_decl(s);
        if (!f) fail(c.span, "this function");
        if (uninstantiated(s, f)) fail(c.span, "calling templates");
        if (f->is_abstract && dispatch == Rvalue::Dispatch::direct) fail(c.span, "calling an abstract method");
        if (c.args.size() != f->params.size()) fail(c.span, "this call");
        if (!t->is(Kind::void_) && !t->is(Kind::never) && !passable(t)) fail(c.span, "results of type " + types::to_string(t));
        Rvalue r;
        r.kind   = Rvalue::Kind::call;
        r.callee = s;
        r.type   = t;
        r.span   = c.span;
        if (receiver) r.operands.push_back(std::move(*receiver));
        std::vector<Expr*> args;
        for (ExprPtr& a : c.args) args.push_back(a.get());
        arguments(r, s, f, args);
        r.dispatch  = dispatch;
        r.hint      = dispatch == Rvalue::Dispatch::direct ? nullptr : c.hint_symbol;
        r.name_span = name_span_of(c);
        r.call_expr = &c;
        return r;
    }

    // `this` as the receiver of a call of a method declared by `f`: the reference, or, in a method
    // that consumes `this`, its local (moved when `f` consumes it too).
    Operand this_operand(const FunctionDecl* f) {
        const types::Type* t = fn_.locals[*this_].type;
        if (t->is(Kind::reference)) return copy_of(local_place(*this_));
        if (f && f->is_move) return given_local(read(local_place(*this_)), t);
        Operand o;
        o.kind     = Operand::Kind::ref;
        o.ref_type = tc_.reference(t, f && f->is_mut);
        o.place    = local_place(*this_);
        return o;
    }

    // The object `e` given to a method that consumes it: its value moved into a local nobody drops
    // (the method does), passed by address.
    Operand given(Expr& e, const types::Type* t, Span span) {
        if (!valued(t)) fail(span, "consuming values of type " + types::to_string(t));
        Operand v = operand(e);
        if (owned(t) && v.kind != Operand::Kind::move) fail(span, "consuming a part of a value");
        return given_local(std::move(v), t);
    }

    Operand given_local(Operand v, const types::Type* t) {
        LocalId l = add_local(t, {}, nullptr, stmt_span_);
        assign(local_place(l), use_of(std::move(v), t));
        Operand o;
        o.kind     = Operand::Kind::ref;
        o.ref_type = tc_.reference(t, true);
        o.place    = local_place(l);
        return o;
    }

    // The arguments of a call of `s`: an address for a reference parameter, the value otherwise.
    void arguments(Rvalue& r, const Symbol* s, const FunctionDecl* f, const std::vector<Expr*>& args) {
        for (std::size_t i = 0; i < args.size(); ++i) {
            const types::Type* pt = tc_.lower(*f->params[i].type, sema::substitution_of(s));
            if (!passable(pt)) fail(args[i]->span, "arguments of type " + types::to_string(pt));
            if (pt->is(Kind::reference)) {
                r.operands.push_back(ref_operand(*args[i], pt));
            } else {
                note(Statement::NoteKind::copy, args[i], 0, {}, nullptr, pt);
                r.operands.push_back(operand(*args[i]));
            }
        }
    }

    // A call of the operator `s` (spec 16): a method takes `self` as its receiver, a free function
    // as its first argument.
    Rvalue operator_call(const Symbol* s, Expr& self, std::vector<Expr*> args, Span span) {
        const FunctionDecl* f = body_decl(s);
        if (!f || !f->result) fail(span, "this operator");
        if (f->is_defaulted) {   // `bool operator==(T& other) = default;`: field by field
            if (f->name != "==" || args.size() != 1) fail(span, "this defaulted operator");
            const types::Type* lt = types::strip_ref(self.type);
            const types::Type* rt = types::strip_ref(args[0]->type);
            if (!lt || lt != rt) fail(span, "this defaulted operator");
            Rvalue r;
            r.kind = Rvalue::Kind::equal;
            r.type = tc_.bool_();
            r.span = span;
            r.operands.push_back(ref_operand(self, tc_.reference(lt, false)));
            r.operands.push_back(ref_operand(*args[0], tc_.reference(lt, false)));
            return r;
        }
        if (uninstantiated(s, f) || f->is_abstract || f->is_extern) fail(span, "this operator");
        const types::Type* t = tc_.lower(*f->result, sema::substitution_of(s));
        if (!t->is(Kind::void_) && !passable(t)) fail(span, "results of type " + types::to_string(t));
        Rvalue r;
        r.kind   = Rvalue::Kind::call;
        r.callee = s;
        r.type   = t;
        r.span   = span;
        if (has_self(s)) {
            if (has_vtable(s->parent)) fail(span, "virtual operators");
            r.operands.push_back(ref_operand(self, tc_.reference(tc_.user(s->parent), f->is_mut)));
        } else {
            args.insert(args.begin(), &self);
        }
        if (args.size() != f->params.size()) fail(span, "this operator");
        arguments(r, s, f, args);
        return r;
    }

    // The object a call that returns a reference gives (its address kept in a temporary).
    Place returned_place(Rvalue call, Span span) {
        if (!call.type->is(Kind::reference) || is_interface(call.type->inner)) fail(span, "this operator's result");
        LocalId address = temp(call.type);
        assign(local_place(address), std::move(call));
        return deref(local_place(address), span);
    }

    // `*p` / `p->` through `operator*` (a smart pointer, spec 13, 16).
    Place smart_deref(Expr& object, const Symbol* op, Span span) { return returned_place(operator_call(op, object, {}, span), span); }

    // Between numbers, `bool` and `char`; `cast::checked` and `cast::dynamic` give a std::option.
    Rvalue cast(CastExpr& c, const types::Type* t) {
        const types::Type* from = types::strip_ref(c.operand->type);
        // `cast::checked` (an option of the value, when it fits) and a distinct type that wraps an
        // owned value (`cast<std::filesystem::absolute_path>(p)`): the backend's cast of the value
        if (c.variant == "dynamic") {   // `std::option<T&>` of the object if it is a T (spec 07): its address (or interface reference)
            if (!valued(t)) fail(c.span, "results of type " + types::to_string(t));
            Rvalue r;
            r.kind         = Rvalue::Kind::builtin;
            r.builtin_expr = &c;
            r.by_address   = true;
            r.type         = t;
            r.span         = c.span;
            r.operands.push_back(is_interface(from) ? interface_value(*c.operand) : ref_operand(*c.operand, tc_.reference(from, false)));
            return r;
        }
        if ((c.variant == "checked" && is_scalar(from)) ||
            (c.variant.empty() && valued(from) && valued(t) && (distinct_underlying(t) == from || distinct_underlying(from) == t))) {
            return backend_value(c, {c.operand.get()}, t);
        }
        auto castable = [&](const types::Type* x) {
            if (is_scalar(x) || is_tag_enum(x) || (x && (x->is(Kind::pointer) || x->is(Kind::fn_ptr)))) return true;
            const types::Type* under = c.variant.empty() ? distinct_underlying(x) : nullptr;   // a distinct type's value (spec 34)
            return under && is_scalar(under);
        };
        if (!castable(t) || !castable(from)) {
            fail(c.span, std::format("casts{} from {} to {}", c.variant.empty() ? "" : "::" + c.variant, from ? types::to_string(from) : "?",
                                     types::to_string(t)));
        }
        if (c.variant == "checked" || c.variant == "dynamic") fail(c.span, "'cast::" + c.variant + "'");
        Rvalue r;
        r.kind         = Rvalue::Kind::cast;
        r.type         = t;
        r.operand_type = from;
        r.cast         = c.variant;
        r.span         = c.span;
        r.operands.push_back(operand(*c.operand));
        return r;
    }

    // The type a distinct type wraps (its one field), or null.
    const types::Type* distinct_underlying(const types::Type* t) {
        if (!t || !t->is(Kind::user) || !t->symbol || t->symbol->kind != SymbolKind::struct_ || !t->symbol->decl) return nullptr;
        if (!t->symbol->decl->as<TypeDecl>().is_distinct) return nullptr;
        std::vector<const Symbol*> fields = fields_of(t->symbol);
        return fields.size() == 1 ? field_type(fields[0]) : nullptr;
    }

    Rvalue aggregate(StructLiteralExpr& sl, const types::Type* t) {
        if (!t->is(Kind::user)) fail(sl.span, "this struct literal");
        std::vector<const Symbol*> fields = all_fields_of(t->symbol);
        Rvalue r;
        r.kind = Rvalue::Kind::aggregate;
        r.type = t;
        r.span = sl.span;
        for (FieldInit& fi : sl.fields) {   // in the order written; the rest take their defaults
            auto it = std::find_if(fields.begin(), fields.end(), [&](const Symbol* f) { return f->name == fi.name; });
            if (it == fields.end()) fail(fi.span, "this field");
            r.fields.push_back(*it);
            const types::Type* ft = field_type(*it);   // a reference field binds to the place (spec 12)
            if (ft->is(Kind::reference)) {
                r.operands.push_back(ref_operand(*fi.value, ft));
            } else {
                r.operands.push_back(operand(*fi.value));
            }
        }
        return r;
    }

    // --- enums (spec 08, 10, 11) ------------------------------------------------------------------

    const types::Type* payload_of(const Symbol* alt) { return tc_.lower(*alt->alternative->payload, sema::substitution_of(alt)); }

    bool carries(const Symbol* alt) { return alt && alt->alternative && alt->alternative->payload && !payload_of(alt)->is(Kind::void_); }

    static const Symbol* alternative_named(const Symbol* e, const std::string& name) {
        auto it = e->members.find(name);
        return it == e->members.end() ? nullptr : it->second.front();
    }

    // `ok` of a result, `some` of an option.
    static const Symbol* good_alternative(const Symbol* e) { return alternative_named(e, e->members.count("ok") ? "ok" : "some"); }

    // `p as alt`: the payload, a place of its own (a reference payload stays the reference).
    Place payload_place(Place p, const Symbol* alt) {
        const types::Type* pt = payload_of(alt);
        p.projections.push_back(Projection{Projection::Kind::payload, alt, pt});
        p.type = pt;
        return p;
    }

    // `a.is(value)`, `a.get(value)`, `a.make(payload)` of a reflected alternative `a` (spec 26).
    Rvalue meta_alternative(CallExpr& c, MemberExpr& me, const types::Type* t) {
        const ct::Value&   handle = *me.object->constant;
        const std::string& name   = me.name.segments.empty() ? std::string() : me.name.segments.back().name;
        const Symbol*      e      = handle.type_value && handle.type_value->is(Kind::user) ? handle.type_value->symbol : nullptr;
        const Symbol*      alt    = e && handle.symbol ? alternative_named(e, handle.symbol->name) : nullptr;
        if (!alt) fail(c.span, "reflection");
        if (name == "make") return alternative_call(c, alt, t);
        if (c.args.size() != 1) fail(c.span, "reflection");
        Expr* object = c.args[0].get();
        while (object->kind == ExprKind::unary && object->as<UnaryExpr>().op == UnaryOp::mut_marker) object = object->as<UnaryExpr>().operand.get();
        std::optional<Place> value = place_of(*object);
        if (!value) value = local_place(value_in_temp(*object));
        if (name == "is") return tag_is(*value, alt);
        if (name != "get" || !t->is(Kind::user) || !t->symbol) fail(c.span, "reflection");
        // `std::some(&payload)` when it holds the alternative, else `std::none`.
        const Symbol* some = alternative_named(t->symbol, "some");
        const Symbol* none = alternative_named(t->symbol, "none");
        if (!some || !none || !carries(alt)) fail(c.span, "reflection");
        LocalId result = temp(t);
        LocalId holds  = temp(tc_.bool_());
        assign(local_place(holds), tag_is(*value, alt));
        BlockId yes = new_block("meta.is"), no = new_block("meta.not"), done = new_block("meta.done");
        branch(copy_of(local_place(holds)), yes, no);
        start(yes);
        Rvalue r;
        r.kind        = Rvalue::Kind::alternative;
        r.alternative = some;
        r.type        = t;
        r.span        = c.span;
        Operand o;
        o.kind     = Operand::Kind::ref;
        o.ref_type = payload_of(some);
        o.place    = payload_place(*value, alt);
        if (!o.ref_type->is(Kind::reference)) fail(c.span, "reflection");
        r.operands.push_back(std::move(o));
        assign(local_place(result), std::move(r));
        go_to(done);
        start(no);
        Rvalue n;
        n.kind        = Rvalue::Kind::alternative;
        n.alternative = none;
        n.type        = t;
        n.span        = c.span;
        assign(local_place(result), std::move(n));
        go_to(done);
        start(done);
        return use_of(copy_of(local_place(result)), t);
    }

    Rvalue tag_is(const Place& p, const Symbol* alt) {
        Rvalue r;
        r.kind        = Rvalue::Kind::tag_is;
        r.type        = tc_.bool_();
        r.alternative = alt;
        r.span        = stmt_span_;
        Operand o;
        o.kind     = Operand::Kind::ref;
        o.ref_type = tc_.reference(p.type, false);
        o.place    = p;
        r.operands.push_back(std::move(o));
        return r;
    }

    // Continues in a new block when `c` holds, else goes to `fail`.
    void require(Rvalue c, BlockId fail) {
        LocalId t = temp(tc_.bool_());
        assign(local_place(t), std::move(c));
        BlockId cont = new_block();
        branch(copy_of(local_place(t)), cont, fail);
        start(cont);
    }

    // The field `m` of the temporary `object`, moved out of it: its other fields are dropped and the temporary is
    // not (`make().values`, `make().values[3]`: the field is the only owner of what it holds from here on).
    Rvalue field_taken(LocalId object, MemberExpr& m, const types::Type* t) {
        const types::Type* ot = fn_.locals[object].type;
        if (m.arrow || m.deref_symbol || !ot->is(Kind::user) || !ot->symbol) fail(m.span, "taking a field out of this value");
        for (const Symbol* c = ot->symbol; c; c = c->base_class()) {
            for (const auto& [name, overloads] : c->members) {
                for (const Symbol* f : overloads) {
                    if (f->function() && f->function()->is_destructor) {
                        fail(m.span, "taking a field out of a temporary whose type has a destructor (bind the value to a name first)");
                    }
                }
            }
        }
        LocalId out = temp(t);
        Operand taken = copy_of(project(local_place(object), m));
        taken.kind    = Operand::Kind::move;
        assign(local_place(out), use_of(std::move(taken), t));
        for (const Symbol* f : all_fields_of(ot->symbol)) {
            if (f == m.symbol) continue;
            const types::Type* ft = field_type(f);
            if (ft->is(Kind::reference) || !needs_drop(ft)) continue;
            Place rest = local_place(object);
            rest.projections.push_back(Projection{Projection::Kind::field, f, ft});
            rest.type = ft;
            drop(std::move(rest));
        }
        forget(object);
        return use_of(read(local_place(out)), t);
    }

    // `l` gave its parts away (a binding took the payload): nothing of it is dropped.
    void forget(LocalId l) {
        if (!fn_.locals[l].owned) return;
        Statement s;
        s.kind  = Statement::Kind::eval;
        s.value = use_of(read(local_place(l)), fn_.locals[l].type);
        emit(std::move(s));
    }

    // `std::some(x)`, `shape::circle(r)`: the payload is moved in (a reference payload is an address).
    Rvalue alternative_call(CallExpr& c, const Symbol* alt, const types::Type* t) {
        Rvalue r;
        r.kind        = Rvalue::Kind::alternative;
        r.alternative = alt;
        r.type        = t;
        r.span        = c.span;
        if (c.args.size() == 1 && !carries(alt)) {   // a `void` payload: only its effects (spec 08)
            effect(*c.args[0]);
        } else if (c.args.size() == 1) {
            const types::Type* pt = payload_of(alt);
            if (pt->is(Kind::reference)) r.operands.push_back(ref_operand(*c.args[0], pt));
            else r.operands.push_back(operand(*c.args[0]));
        }
        return r;
    }

    // The option and result methods of spec 11 that EIR writes out: the queries read the tag in
    // place; value_or and expect consume the receiver, and what of it is not returned is dropped.
    Rvalue enum_method(CallExpr& c, MemberExpr& me, const types::Type* ot, const std::string& name, const types::Type* t) {
        const Symbol* e  = ot->symbol;
        const Symbol* ok = good_alternative(e);
        if (types::is_std_query_method(name)) {
            Rvalue good = tag_is(ref_operand(*me.object, tc_.reference(ot, false)).place, ok);
            if (name == "is_some" || name == "is_ok") return good;
            Rvalue r;
            r.kind         = Rvalue::Kind::unary;
            r.unary_op     = UnaryOp::logical_not;
            r.type         = tc_.bool_();
            r.operand_type = tc_.bool_();
            r.span         = c.span;
            LocalId g      = temp(tc_.bool_());
            assign(local_place(g), std::move(good));
            r.operands.push_back(copy_of(local_place(g)));
            return r;
        }
        if (name == "map_error" || name == "or_error") return error_method(c, me, ot, name, t);
        if (name != "value_or" && name != "expect") fail(c.span, "'" + name + "'");
        const types::Type* value = payload_of(ok);
        if (value->is(Kind::void_) && name != "expect") fail(c.span, "'" + name + "' on this type");
        bool by_reference = value->is(Kind::reference);   // `std::option<T&>`: the value (and the default) is an address
        LocalId self = temp(ot);
        into(local_place(self), *me.object);
        std::optional<LocalId> fallback;
        if (name == "value_or") {   // evaluated first, whichever way it goes
            if (by_reference) {
                fallback = temp(t);
                assign(local_place(*fallback), use_of(ref_operand(*c.args[0], t), t));
            } else {
                fallback = temp(value_type(*c.args[0]));
                into(local_place(*fallback), *c.args[0]);
            }
        }
        std::optional<LocalId> out;
        if (!value->is(Kind::void_)) out = temp(t);
        BlockId good = new_block();
        BlockId bad  = new_block();
        BlockId end  = new_block();
        LocalId test = temp(tc_.bool_());
        assign(local_place(test), tag_is(local_place(self), ok));
        branch(copy_of(local_place(test)), good, bad);
        start(good);
        if (fallback && owned(fn_.locals[*fallback].type)) drop(local_place(*fallback));
        if (out) assign(local_place(*out), use_of(copy_of(payload_place(local_place(self), ok)), t));
        forget(self);
        go_to(end);
        start(bad);
        if (fallback) {
            const Symbol* error = alternative_named(e, "error");
            if (error && carries(error) && needs_drop(payload_of(error))) drop(payload_place(local_place(self), error));
            forget(self);
            assign(local_place(*out), use_of(read(local_place(*fallback)), t));
            go_to(end);
        } else {
            Statement s;
            s.kind       = Statement::Kind::panic;
            s.message    = c.args.at(0).get();
            s.value.span = me.name.span;
            emit(std::move(s));
            terminate(Terminator::Kind::unreachable);
        }
        start(end);
        if (!out) return use_of(constant_of(tc_.bool_(), nullptr, 1), tc_.bool_());   // `expect` of a void result: nothing to give
        return use_of(read(local_place(*out)), t);
    }

    // `o.or_error(e)`: `ok` of an option's value, else `error(e)` (the argument is evaluated first
    // and dropped when unused); `r.map_error(f)`: `ok` stays, an error goes through the lambda `f`
    // (spec 11).
    Rvalue error_method(CallExpr& c, MemberExpr& me, const types::Type* ot, const std::string& name, const types::Type* t) {
        const Symbol* e   = ot->symbol;
        const Symbol* ok  = good_alternative(e);
        if (!t->is(Kind::user) || !t->symbol || c.args.size() != 1) fail(c.span, "'" + name + "'");
        const Symbol* to_ok    = alternative_named(t->symbol, "ok");
        const Symbol* to_error = alternative_named(t->symbol, "error");
        if (!to_ok || !to_error) fail(c.span, "'" + name + "'");
        LocalId self = temp(ot);
        into(local_place(self), *me.object);
        LocalId arg = temp(value_type(*c.args[0]));   // the error, or the lambda
        into(local_place(arg), *c.args[0]);
        LocalId out  = temp(t);
        BlockId good = new_block();
        BlockId bad  = new_block();
        BlockId end  = new_block();
        LocalId test = temp(tc_.bool_());
        assign(local_place(test), tag_is(local_place(self), ok));
        branch(copy_of(local_place(test)), good, bad);
        auto make = [&](const Symbol* alt, std::optional<Operand> payload) {
            Rvalue r;
            r.kind        = Rvalue::Kind::alternative;
            r.alternative = alt;
            r.type        = t;
            r.span        = c.span;
            if (payload) r.operands.push_back(std::move(*payload));
            assign(local_place(out), std::move(r));
        };
        start(good);
        if (owned(fn_.locals[arg].type)) drop(local_place(arg));
        make(to_ok, carries(ok) ? std::optional<Operand>(copy_of(payload_place(local_place(self), ok))) : std::nullopt);
        forget(self);
        go_to(end);
        start(bad);
        if (name == "or_error") {
            make(to_error, read(local_place(arg)));
        } else {
            const types::Type* ft = fn_.locals[arg].type;
            const Symbol*      er = alternative_named(e, "error");
            if (!ft->is(Kind::closure) || !er || ft->args.size() != 2) fail(c.span, "'map_error'");
            Rvalue call;
            call.kind   = Rvalue::Kind::call;
            call.lambda = tc_.lambda_of(ft);
            call.type   = ft->args[1];
            call.span   = c.span;
            if (!call.lambda) fail(c.span, "'map_error'");
            Operand f;
            f.kind     = Operand::Kind::ref;
            f.ref_type = tc_.reference(ft, true);
            f.place    = local_place(arg);
            call.operands.push_back(std::move(f));
            Place payload = payload_place(local_place(self), er);
            if (ft->args[0]->is(Kind::reference)) {
                Operand o;
                o.kind     = Operand::Kind::ref;
                o.ref_type = ft->args[0];
                o.place    = payload;
                call.operands.push_back(std::move(o));
            } else {
                call.operands.push_back(copy_of(payload));
            }
            LocalId mapped = temp(call.type);
            assign(local_place(mapped), std::move(call));
            if (ft->args[0]->is(Kind::reference) && needs_drop(payload_of(er))) drop(std::move(payload));
            if (owned(ft)) drop(local_place(arg));
            make(to_error, read(local_place(mapped)));
        }
        forget(self);
        go_to(end);
        start(end);
        return use_of(read(local_place(out)), t);
    }

    // `r?`: the `ok` / `some` payload, or the function returns the error / `none` (spec 11).
    void lower_try(TryExpr& tr, const Place* dest) {
        const types::Type* st  = types::strip_ref(tr.operand->type);
        const types::Type* res = types::strip_ref(fn_.result());
        if (!st || !st->is(Kind::user) || !res || !res->is(Kind::user)) fail(tr.span, "'try' here");
        const Symbol* e   = st->symbol;
        const Symbol* ok  = good_alternative(e);
        const Symbol* ret = res->symbol;
        LocalId       self = temp(st);
        into(local_place(self), *tr.operand);
        BlockId good = new_block();
        BlockId bad  = new_block();
        LocalId test = temp(tc_.bool_());
        assign(local_place(test), tag_is(local_place(self), ok));
        branch(copy_of(local_place(test)), good, bad);
        start(bad);
        Rvalue back;
        back.kind = Rvalue::Kind::alternative;
        back.type = fn_.result();
        back.span = tr.span;
        if (ret->members.count("error")) {
            back.alternative    = alternative_named(ret, "error");
            const Symbol* error = alternative_named(e, "error");
            if (!error) fail(tr.span, "'try' on an option in a function returning a result");
            if (carries(error)) back.operands.push_back(copy_of(payload_place(local_place(self), error)));
        } else {
            back.alternative = alternative_named(ret, "none");
        }
        if (!back.alternative) fail(tr.span, "'try' here");
        if (!wrapped_.empty()) {   // out of the wrapped body only
            const Wrapped& w = wrapped_.back();
            if (!w.value) fail(tr.span, "'try' here");
            assign(local_place(w.value), std::move(back));
            forget(self);
            note_drops(w.scope, tr.span, "exit-drop");
            drops_from(w.scope);
            go_to(w.next);
        } else {
            assign(local_place(0), std::move(back));
            forget(self);
            note_drops(0, tr.span, "exit-drop");
            drops_from(0);
            terminate(Terminator::Kind::return_);
        }
        start(good);
        if (dest && carries(ok)) assign(*dest, use_of(copy_of(payload_place(local_place(self), ok)), dest->type));
        else if (carries(ok) && owned(payload_of(ok))) drop(payload_place(local_place(self), ok));   // `r?;` drops the value
        forget(self);
    }

    struct Binding {
        const Symbol*      symbol;
        Place              place;
        const types::Type* type;
        Span               span;
    };

    // The tests of pattern `p` on the value at `at` (of type `t`): a failing one goes to `otherwise`.
    // Bindings are made after every test passed.
    void test(Pattern& p, const Place& at, const types::Type* t, BlockId otherwise, std::vector<Binding>& binds) {
        switch (p.kind) {
        case PatternKind::wildcard: return;
        case PatternKind::binding:
            if (const Symbol* s = p.as<BindingPattern>().symbol) binds.push_back(Binding{s, at, t, p.span});
            return;
        case PatternKind::literal: {
            Expr& lit = *p.as<LiteralPattern>().literal;
            if (!is_constant(lit) || !plain(t)) fail(p.span, "this pattern");
            require(compare(TokenKind::eq_eq, copy_of(at), constant_of(types::strip_ref(lit.type), &lit), t, p.span), otherwise);
            return;
        }
        case PatternKind::range: {
            auto& r = p.as<RangePattern>();
            if ((r.lo && !is_constant(*r.lo)) || (r.hi && !is_constant(*r.hi)) || !is_scalar(t)) fail(p.span, "this pattern");
            if (r.lo) require(compare(TokenKind::greater_eq, copy_of(at), constant_of(t, r.lo.get()), t, p.span), otherwise);
            if (r.hi) {
                TokenKind op = r.inclusive ? TokenKind::less_eq : TokenKind::less;
                require(compare(op, copy_of(at), constant_of(t, r.hi.get()), t, p.span), otherwise);
            }
            return;
        }
        case PatternKind::enum_alternative: {
            auto&         ep  = p.as<EnumPattern>();
            const Symbol* alt = ep.symbol;
            if (!alt || !alt->parent || alt->kind != SymbolKind::alternative) fail(p.span, "this pattern");
            require(tag_is(at, alt), otherwise);
            if (ep.payload && carries(alt)) test(*ep.payload, payload_place(at, alt), payload_of(alt), otherwise, binds);
            return;
        }
        case PatternKind::struct_: {
            auto& sp = p.as<StructPattern>();
            if (!t || !t->is(Kind::user) || t->symbol->kind != SymbolKind::struct_) fail(p.span, "this pattern");
            for (FieldPattern& fp : sp.fields) {
                const Symbol* f = nullptr;
                auto it = t->symbol->members.find(fp.name);
                if (it != t->symbol->members.end() && it->second.front()->kind == SymbolKind::field) f = it->second.front();
                if (!f || !fp.pattern) continue;
                const types::Type* ft = field_type(f);
                Place              fp_at = at;
                fp_at.projections.push_back(Projection{Projection::Kind::field, f, ft});
                fp_at.type = ft;
                test(*fp.pattern, fp_at, ft, otherwise, binds);
            }
            return;
        }
        case PatternKind::tuple: {   // `(0, _)`: each element against its pattern
            auto& tp = p.as<TuplePattern>();
            if (!t || !t->is(Kind::tuple) || t->args.size() != tp.elements.size()) fail(p.span, "this pattern");
            for (std::size_t i = 0; i < tp.elements.size(); ++i) {
                const types::Type* et = t->args[i];
                Place              el = at;
                el.projections.push_back(Projection{Projection::Kind::element, nullptr, et, static_cast<unsigned>(i)});
                el.type = et;
                test(*tp.elements[i], el, et, otherwise, binds);
            }
            return;
        }
        default: fail(p.span, "this pattern");
        }
    }

    // `match`: the arms in order, each its tests, bindings, guard and body (spec 07). A place is
    // matched where it is (bindings copy or refer to its parts); a temporary or `move x` belongs to
    // the match: a binding takes its payload, or the match's end drops it. No arm: a panic.
    void lower_match(MatchExpr& m, const Place* dest) {
        Region only      = conditional();
        Expr*  scrutinee = m.scrutinee.get();
        bool  borrow_mut = false;   // `match (mut x)`: the bindings are the parts of x (spec 10)
        if (scrutinee->kind == ExprKind::unary && scrutinee->as<UnaryExpr>().op == UnaryOp::mut_marker) {
            scrutinee  = scrutinee->as<UnaryExpr>().operand.get();
            borrow_mut = true;
        }
        const types::Type* st = types::strip_ref(scrutinee->type);
        if (!st) fail(m.span, "matching on this value");
        bool reference = scrutinee->type->is(Kind::reference);
        bool place     = is_place(*scrutinee);
        bool owning    = needs_drop(st) && !place && !reference;
        scopes_.push_back(Scope{});
        std::optional<LocalId> self;
        Place                  at;
        if (std::optional<Place> p = place || reference ? place_of(*scrutinee) : std::nullopt) {
            at = *p;
        } else if (reference) {
            fail(scrutinee->span, "matching on this reference");
        } else {
            self = value_in_temp(*scrutinee);
            at   = local_place(*self);
        }
        BlockId end = new_block("match.end");
        Span    at_match = stmt_span_;   // each arm's tests are at the match; a body that is not a block has its own line
        for (MatchArm& arm : m.arms) {
            stmt_span_                = at_match;
            BlockId              next = new_block("arm.next");
            BlockId              body = new_block("arm.body");
            std::vector<Binding> binds;
            test(*arm.pattern, at, st, next, binds);
            scopes_.push_back(Scope{});
            bool took = false;
            for (const Binding& b : binds) {
                bool    copy = !needs_drop(b.type) && !borrow_mut;
                if (copy && !passable(b.type)) fail(b.span, "bindings of type " + types::to_string(b.type));
                bool    alias = borrow_mut || (!copy && !owning);
                if (!alias && !copy && (arm.guard || arm.pattern->kind == PatternKind::struct_)) {
                    fail(b.span, "taking a part with a destructor in this pattern");
                }
                const types::Type* lt = alias ? tc_.reference(b.type, borrow_mut) : b.type;
                LocalId            l  = add_local(lt, b.symbol->name, b.symbol, b.span);
                Statement live;
                live.kind  = Statement::Kind::storage_live;
                live.local = l;
                emit(std::move(live));
                if (alias) {
                    Operand o;
                    o.kind     = Operand::Kind::ref;
                    o.ref_type = lt;
                    o.place    = b.place;
                    assign(local_place(l), use_of(std::move(o), lt));
                } else {
                    assign(local_place(l), use_of(copy_of(b.place), lt));
                    if (!copy) {
                        own(l);
                        note(Statement::NoteKind::owned, nullptr, l);
                        took = true;
                    }
                }
            }
            if (took && self) forget(*self);
            if (arm.guard) {
                branch(condition(*arm.guard), body, next);
            } else {
                go_to(body);
            }
            start(body);
            if (arm.body->kind != ExprKind::block) stmt_span_ = arm.body->span;
            if (dest && !is_void(*arm.body)) into(*dest, *arm.body);
            else effect(*arm.body);
            note_drops(scopes_.size() - 1, end_of(*arm.body), "drop");
            close_scope();
            go_to(end);
            start(next);
        }
        stmt_span_ = at_match;
        Statement none;
        none.kind       = Statement::Kind::panic;
        none.text       = "no match arm matched";
        none.value.span = m.span;
        emit(std::move(none));
        terminate(Terminator::Kind::unreachable);
        start(end);
        close_scope();
    }

    // --- control flow -------------------------------------------------------------------------------

    void lower_if(IfExpr& i, const Place* dest) {
        auto arm = [&](Expr& e) {
            if (dest && !is_void(e)) into(*dest, e);
            else effect(e);
        };
        if (i.is_compile_time) {   // only the branch the checker chose exists (spec 15)
            if (i.taken == 0) arm(*i.then_block);
            else if (i.taken == 1) arm(*i.else_branch);
            else if (i.taken != 2) fail(i.span, "'if compile_time' with a condition that is not known");
            return;
        }
        Region  only    = conditional();
        Operand c       = condition(*i.condition);
        BlockId then_bb = new_block("then");
        BlockId else_bb = i.else_branch ? new_block("else") : 0;
        BlockId end_bb  = new_block("endif");
        branch(std::move(c), then_bb, i.else_branch ? else_bb : end_bb);
        start(then_bb);
        arm(*i.then_block);
        go_to(end_bb);
        if (i.else_branch) {
            start(else_bb);
            arm(*i.else_branch);
            go_to(end_bb);
        }
        start(end_bb);
    }

    void lower_while(WhileExpr& w) {
        BlockId cond_bb = new_block("while.cond");
        BlockId body_bb = new_block("while.body");
        BlockId exit_bb = new_block("while.end");
        go_to(cond_bb);
        start(cond_bb);
        scopes_.push_back(Scope{});   // the condition's temporaries: dropped before each test's branch
        Operand c = condition(*w.condition);
        if (!scopes_.back().owned.empty()) {
            LocalId test = add_local(tc_.bool_(), {}, nullptr, w.condition->span);
            assign(local_place(test), use_of(std::move(c), tc_.bool_()));
            c = copy_of(local_place(test));
        }
        close_scope();
        branch(std::move(c), body_bb, exit_bb);
        start(body_bb);
        loops_.push_back(Loop{exit_bb, cond_bb, scopes_.size()});
        scopes_.push_back(Scope{});
        {
            Region loop = repeated();
            effect(*w.body);
        }
        close_scope();
        loops_.pop_back();
        go_to(cond_bb);
        start(exit_bb);
    }

    // `for (T i : lo..hi)`: the bounds once, then a hidden counter. With `..=` a flag says whether
    // to go on, so `0..=u8::max` ends.
    Rvalue resume(Operand generator, const types::Type* option, Span span) {
        Rvalue r;
        r.kind = Rvalue::Kind::resume;
        r.type = option;
        r.span = span;
        r.operands.push_back(std::move(generator));
        return r;
    }

    // A call of the method `s` with the receiver and arguments given.
    Rvalue method_call(const Symbol* s, Operand receiver, std::vector<Operand> args, Span span) {
        const FunctionDecl* f = body_decl(s);
        if (!f || uninstantiated(s, f) || f->is_abstract || f->is_extern || f->is_move || has_vtable(s->parent)) {
            fail(span, "this method call");
        }
        const types::Type* t = f->result ? tc_.lower(*f->result, sema::substitution_of(s)) : tc_.void_();
        if (!t->is(Kind::void_) && !passable(t)) fail(span, "results of type " + types::to_string(t));
        Rvalue r;
        r.kind   = Rvalue::Kind::call;
        r.callee = s;
        r.type   = t;
        r.span   = span;
        r.operands.push_back(std::move(receiver));
        for (Operand& a : args) r.operands.push_back(std::move(a));
        return r;
    }

    // A `ref` operand to what the reference local `l` refers to, as a reference of type `to`.
    Operand through(LocalId l, const types::Type* to, Span span) {
        Operand o;
        o.kind     = Operand::Kind::ref;
        o.ref_type = to;
        o.place    = deref(local_place(l), span);
        return o;
    }

    // The loop variable of `f` in the body's scope; `value` gives it its value.
    void loop_variable(ForExpr& f, const types::Type* t, Rvalue value) {
        if (!f.symbol) return;
        LocalId var = add_local(t, f.symbol->name, f.symbol, f.name_span);
        Statement live;
        live.kind  = Statement::Kind::storage_live;
        live.local = var;
        emit(std::move(live));
        assign(local_place(var), std::move(value));
        if (!owned(t)) return;
        own(var);
        note(Statement::NoteKind::owned, nullptr, var);
    }

    // `for (T x : s)` over a generator or a stream (`next()` gives a std::option): until `none`, the
    // payload of each `some` moves into the variable.
    void lower_for_stream(ForExpr& f, const types::Type* it, std::optional<LocalId> drained = std::nullopt) {
        bool               generator = it->is(Kind::generator);
        const FunctionDecl* nf       = generator ? nullptr : body_decl(f.next_symbol);
        if (!generator && !nf) fail(f.span, "this stream");
        const types::Type* self   = generator ? tc_.reference(it, true) : tc_.reference(tc_.user(f.next_symbol->parent), nf->is_mut);
        const types::Type* option = generator ? f.option_type : tc_.lower(*nf->result, sema::substitution_of(f.next_symbol));
        if (!option || !option->is(Kind::user) || !valued(option)) fail(f.span, "'for' over this stream");
        const Symbol* some = good_alternative(option->symbol);
        if (!some) fail(f.span, "'for' over this stream");
        const types::Type* t = f.symbol && f.symbol->type ? f.symbol->type : payload_of(some);
        if (t->is(Kind::reference) || !valued(t)) fail(f.span, "'for' over values of this type");
        bool    table  = !generator && !drained && is_interface(types::strip_ref(f.iterable->type));   // a `std::sequence<T>&`
        if (table) self = tc_.reference(types::strip_ref(f.iterable->type), true);
        LocalId source = add_local(self, "for.stream", nullptr, f.span);
        if (table) {
            assign(local_place(source), use_of(interface_value(*f.iterable), self));
        } else if (drained) {
            Operand o;
            o.kind     = Operand::Kind::ref;
            o.ref_type = self;
            o.place    = local_place(*drained);
            assign(local_place(source), use_of(std::move(o), self));
        } else {
            assign(local_place(source), use_of(ref_operand(*f.iterable, self), self));
        }
        LocalId opt     = add_local(option, "for.option", nullptr, f.span);   // its payload moves into the variable
        BlockId cond_bb = new_block("for.cond");
        BlockId body_bb = new_block("for.body");
        BlockId next_bb = new_block("for.next");
        BlockId exit_bb = new_block("for.end");
        go_to(cond_bb);
        start(cond_bb);
        Operand from = table ? copy_of(local_place(source)) : through(source, self, f.span);
        if (table) {
            Rvalue r;
            r.kind     = Rvalue::Kind::call;
            r.callee   = f.next_symbol;
            r.type     = option;
            r.span     = f.iterable->span;
            r.dispatch = Rvalue::Dispatch::interface;
            r.operands.push_back(std::move(from));
            assign(local_place(opt), std::move(r));
        } else {
            assign(local_place(opt), generator ? resume(std::move(from), option, f.iterable->span)
                                               : method_call(f.next_symbol, std::move(from), {}, f.iterable->span));
        }
        LocalId more = temp(tc_.bool_());
        assign(local_place(more), tag_is(local_place(opt), some));
        branch(copy_of(local_place(more)), body_bb, exit_bb);
        start(body_bb);
        loops_.push_back(Loop{exit_bb, next_bb, scopes_.size()});
        scopes_.push_back(Scope{});
        Operand payload = copy_of(payload_place(local_place(opt), some));
        if (owned(t)) payload.kind = Operand::Kind::move;
        loop_variable(f, t, use_of(std::move(payload), t));
        {
            Region loop = repeated(&f);
            effect(*f.body);
        }
        note_drops(scopes_.size() - 1, end_of(*f.body), "drop");
        close_scope();
        loops_.pop_back();
        go_to(next_bb);
        start(next_bb);
        go_to(cond_bb);
        start(exit_bb);
    }

    // `for (T& x : c)` / `for (T x : c)` over a container (`length()` and `operator[]`): each index once.
    void lower_for_container(ForExpr& f) {
        const FunctionDecl* lf = body_decl(f.len_symbol);
        const FunctionDecl* af = body_decl(f.index_symbol);
        if (!lf || !af || !lf->result || !af->result || af->params.size() != 1) fail(f.span, "'for' over this container");
        const types::Type* var = f.symbol && f.symbol->type ? f.symbol->type : nullptr;
        const types::Type* ref = tc_.lower(*af->result, sema::substitution_of(f.index_symbol));
        const types::Type* n_t = tc_.lower(*lf->result, sema::substitution_of(f.len_symbol));
        const types::Type* i_t = tc_.lower(*af->params[0].type, sema::substitution_of(f.index_symbol));
        if (!ref->is(Kind::reference) || is_interface(ref->inner) || !n_t->is_integer() || n_t != i_t) {
            fail(f.span, "'for' over this container");
        }
        if (var && !var->is(Kind::reference) && !plain(var)) fail(f.span, "'for' copying elements of this type");
        const types::Type* self = tc_.reference(types::strip_ref(f.iterable->type), af->is_mut);
        LocalId source = add_local(self, "for.container", nullptr, f.span);
        assign(local_place(source), use_of(ref_operand(*f.iterable, self), self));
        LocalId count = add_local(n_t, "for.end", nullptr, f.span);
        Operand counted = through(source, tc_.reference(tc_.user(f.len_symbol->parent), false), f.span);
        assign(local_place(count), method_call(f.len_symbol, std::move(counted), {}, f.iterable->span));
        LocalId counter = add_local(n_t, "for.i", nullptr, f.span);
        assign(local_place(counter), use_of(constant_of(n_t, nullptr, 0), n_t));
        BlockId cond_bb = new_block("for.cond");
        BlockId body_bb = new_block("for.body");
        BlockId next_bb = new_block("for.next");
        BlockId exit_bb = new_block("for.end");
        go_to(cond_bb);
        start(cond_bb);
        LocalId more = temp(tc_.bool_());
        assign(local_place(more), compare(TokenKind::less, copy_of(local_place(counter)), copy_of(local_place(count)), n_t, f.span));
        branch(copy_of(local_place(more)), body_bb, exit_bb);
        start(body_bb);
        loops_.push_back(Loop{exit_bb, next_bb, scopes_.size()});
        scopes_.push_back(Scope{});
        std::vector<Operand> index;
        index.push_back(copy_of(local_place(counter)));
        Rvalue element = method_call(f.index_symbol, through(source, tc_.reference(tc_.user(f.index_symbol->parent), af->is_mut), f.span),
                                     std::move(index), f.iterable->span);
        if (var && var->is(Kind::reference)) {
            loop_variable(f, var, std::move(element));
        } else if (var) {
            Place p = returned_place(std::move(element), f.span);
            loop_variable(f, var, use_of(copy_of(std::move(p)), var));
        }
        {
            Region loop = repeated(&f);
            effect(*f.body);
        }
        note_drops(scopes_.size() - 1, end_of(*f.body), "drop");
        close_scope();
        loops_.pop_back();
        go_to(next_bb);
        start(next_bb);
        Rvalue step;   // can't overflow: the index stays below the length
        step.kind         = Rvalue::Kind::binary;
        step.op           = TokenKind::plus_percent;
        step.type         = n_t;
        step.operand_type = n_t;
        step.rhs_type     = n_t;
        step.span         = f.span;
        step.operands.push_back(copy_of(local_place(counter)));
        step.operands.push_back(constant_of(n_t, nullptr, 1));
        assign(local_place(counter), std::move(step));
        back_edge(cond_bb, f.span);
        start(exit_bb);
    }

    void lower_for(ForExpr& f) {
        if (f.unrolled) {   // `for compile_time`: the checked copies one after the other (spec 26)
            if (f.generates_arguments) fail(f.span, "argument generators");
            BlockId exit_bb = new_block("unrolled.end");
            for (BlockPtr& copy : f.copies) {
                BlockId next = new_block("unrolled.next");
                loops_.push_back(Loop{exit_bb, next, scopes_.size()});
                scopes_.push_back(Scope{});
                effect(*copy);
                close_scope();
                loops_.pop_back();
                go_to(next);
                start(next);
            }
            go_to(exit_bb);
            start(exit_bb);
            return;
        }
        if (f.is_compile_time) fail(f.span, "'for compile_time' over elements that are not known");
        if (f.drain_symbol) {   // the loop owns the container: a consuming method makes the stream of its elements
            const FunctionDecl* df = body_decl(f.drain_symbol);
            if (!df || !df->result || !f.next_symbol || uninstantiated(f.drain_symbol, df)) fail(f.span, "'for' that takes a container's elements");
            const types::Type* st = tc_.lower(*df->result, sema::substitution_of(f.drain_symbol));
            if (!valued(st)) fail(f.span, "'for' that takes a container's elements");
            Rvalue r;
            r.kind   = Rvalue::Kind::call;
            r.callee = f.drain_symbol;
            r.type   = st;
            r.span   = f.iterable->span;
            r.operands.push_back(given(*f.iterable, types::strip_ref(f.iterable->type), f.iterable->span));
            LocalId stream = add_local(st, "for.drain", nullptr, f.span);
            assign(local_place(stream), std::move(r));
            if (owned(st)) own(stream);
            lower_for_stream(f, st, stream);
            return;
        }
        const types::Type* it = types::strip_ref(f.iterable->type);
        if (it && it->is(Kind::generator)) {
            lower_for_stream(f, it);
            return;
        }
        if (f.next_symbol) {
            lower_for_stream(f, it);
            return;
        }
        if (f.len_symbol) {
            lower_for_container(f);
            return;
        }
        if (f.iterable->kind != ExprKind::range) fail(f.iterable->span, "'for' over anything but a range");
        auto&              r = f.iterable->as<RangeExpr>();
        const types::Type* t = f.symbol && f.symbol->type ? f.symbol->type : nullptr;
        if (!t || !t->is_integer()) fail(f.span, "'for' over values of this type");
        Operand lo = operand(*r.lo);
        Operand hi = operand(*r.hi);
        if (hi.kind != Operand::Kind::constant) {   // a variable bound is read once
            LocalId end = add_local(t, "for.end", nullptr, f.span);
            assign(local_place(end), use_of(std::move(hi), t));
            hi = copy_of(local_place(end));
        }
        LocalId counter = add_local(t, "for.i", nullptr, f.span);
        assign(local_place(counter), use_of(lo, t));
        std::optional<LocalId> go;
        if (r.inclusive) {
            go = add_local(tc_.bool_(), "for.go", nullptr, f.span);
            assign(local_place(*go), compare(TokenKind::less_eq, lo, hi, t, f.span));
        }
        BlockId cond_bb = new_block("for.cond");
        BlockId body_bb = new_block("for.body");
        BlockId next_bb = new_block("for.next");
        BlockId exit_bb = new_block("for.end");
        go_to(cond_bb);
        start(cond_bb);
        if (go) {
            branch(copy_of(local_place(*go)), body_bb, exit_bb);
        } else {
            LocalId more = temp(tc_.bool_());
            assign(local_place(more), compare(TokenKind::less, copy_of(local_place(counter)), hi, t, f.span));
            branch(copy_of(local_place(more)), body_bb, exit_bb);
        }
        start(body_bb);
        if (f.symbol) {   // the loop variable is a copy: changing it doesn't change the counter
            LocalId var = add_local(t, f.symbol->name, f.symbol, f.name_span);
            Statement live;
            live.kind  = Statement::Kind::storage_live;
            live.local = var;
            emit(std::move(live));
            assign(local_place(var), use_of(copy_of(local_place(counter)), t));
        }
        loops_.push_back(Loop{exit_bb, next_bb, scopes_.size()});
        scopes_.push_back(Scope{});
        {
            Region loop = repeated(&f);
            effect(*f.body);
        }
        note_drops(scopes_.size() - 1, end_of(*f.body), "drop");
        close_scope();
        loops_.pop_back();
        go_to(next_bb);
        start(next_bb);
        if (go) assign(local_place(*go), compare(TokenKind::bang_eq, copy_of(local_place(counter)), hi, t, f.span));
        Rvalue step;   // can't overflow: the loop ends first (with `..=` the stepped value isn't read)
        step.kind         = Rvalue::Kind::binary;
        step.op           = TokenKind::plus_percent;
        step.type         = t;
        step.operand_type = t;
        step.rhs_type     = t;
        step.span         = f.span;
        step.operands.push_back(copy_of(local_place(counter)));
        step.operands.push_back(constant_of(t, nullptr, 1));
        assign(local_place(counter), std::move(step));
        back_edge(cond_bb, f.span);
        start(exit_bb);
    }

    Rvalue compare(TokenKind op, Operand a, Operand b, const types::Type* t, Span span) {
        Rvalue r;
        r.kind         = Rvalue::Kind::binary;
        r.op           = op;
        r.type         = tc_.bool_();
        r.operand_type = t;
        r.rhs_type     = t;
        r.span         = span;
        r.operands.push_back(std::move(a));
        r.operands.push_back(std::move(b));
        return r;
    }

    // `await value`: polls the value (where it is, or a temporary of the statement's) with the
    // function's waker until it gives `some`; at each `none` the function stops (suspend) and polls
    // again when it is resumed. Its result: a temporary holding the payload.
    LocalId lower_await(AwaitExpr& a) {
        if (!fn_.is_resumable) fail(a.span, "'await' outside a resumable function");
        const types::Type* vt     = types::strip_ref(a.value->type);
        const types::Type* option = a.option_type;
        if (!vt || !option || !option->is(Kind::user) || !valued(option)) fail(a.span, "this 'await'");
        if (!vt->is_resumable() && !a.poll_symbol) fail(a.span, "this 'await'");
        const Symbol* some = good_alternative(option->symbol);
        if (!some) fail(a.span, "this 'await'");
        const types::Type* t    = value_type(a);
        const types::Type* self = tc_.reference(vt, true);
        bool               table = is_interface(vt);   // `await a` on a `std::awaitable<U>&`: poll() through its table
        LocalId source = add_local(self, "await.value", nullptr, a.span);
        assign(local_place(source), use_of(table ? interface_value(*a.value) : ref_operand(*a.value, self), self));
        LocalId opt     = add_local(option, "await.poll", nullptr, a.span);   // its payload moves into the result
        BlockId poll_bb = new_block("await.poll");
        BlockId wait_bb = new_block("await.wait");
        BlockId done_bb = new_block("await.ready");
        go_to(poll_bb);
        start(poll_bb);
        Operand from  = table ? copy_of(local_place(source)) : through(source, self, a.span);
        Operand waker = copy_of(local_place(fn_.waker_local));
        if (table) {
            Rvalue r;
            r.kind     = Rvalue::Kind::call;
            r.callee   = a.poll_symbol;
            r.type     = option;
            r.span     = a.value->span;
            r.dispatch = Rvalue::Dispatch::interface;
            r.operands.push_back(std::move(from));
            r.operands.push_back(std::move(waker));
            assign(local_place(opt), std::move(r));
        } else if (vt->is_resumable()) {
            Rvalue r = resume(std::move(from), option, a.value->span);
            r.operands.push_back(std::move(waker));
            assign(local_place(opt), std::move(r));
        } else {
            std::vector<Operand> args;
            args.push_back(std::move(waker));
            assign(local_place(opt), method_call(a.poll_symbol, std::move(from), std::move(args), a.value->span));
        }
        LocalId ready = temp(tc_.bool_());
        assign(local_place(ready), tag_is(local_place(opt), some));
        branch(copy_of(local_place(ready)), done_bb, wait_bb);
        start(wait_bb);
        suspend();
        go_to(poll_bb);
        start(done_bb);
        LocalId result  = temp(t);
        Operand payload = copy_of(payload_place(local_place(opt), some));
        if (owned(t)) payload.kind = Operand::Kind::move;
        assign(local_place(result), use_of(std::move(payload), t));
        return result;
    }

    // A generator stops here (after `yield` has put the value into its local): resumed, it goes on
    // in a new block; destroyed instead, it drops what is alive and returns.
    void suspend() {
        BlockId resume  = new_block(fn_.is_resumable ? "await.resume" : "yield.resume");
        BlockId dropped = new_block(fn_.is_resumable ? "await.drop" : "yield.drop");
        Terminator t;
        t.kind                      = Terminator::Kind::yield_;
        t.target                    = resume;
        t.otherwise                 = dropped;
        t.span                      = stmt_span_;
        fn_.blocks[cur_].terminator = std::move(t);
        cur_                        = dropped;
        drops_from(0);
        Terminator r;
        r.kind                      = Terminator::Kind::return_;
        r.dropped                   = true;
        r.span                      = stmt_span_;
        fn_.blocks[cur_].terminator = std::move(r);
        cur_                        = resume;
    }

    void lower_return(ReturnExpr& r) {
        if (!wrapped_.empty()) {   // out of the wrapped body only
            const Wrapped& w = wrapped_.back();
            if (r.value && w.value) value_into(local_place(w.value), *r.value);
            else if (r.value) effect(*r.value);
            note_drops(w.scope, r.span, "exit-drop");
            drops_from(w.scope);
            go_to(w.next);
            return;
        }
        if (r.value) {
            LocalId moved = fn_.returns_value() && !fn_.result()->is(Kind::reference) && r.value->kind == ExprKind::path ? owned_named(*r.value) : 0;
            if (moved) note(Statement::NoteKind::implicit_move, nullptr, moved, r.value->span);
            if (fn_.returns_value()) result_into(*r.value);
            else effect(*r.value);
        }
        note_drops(0, r.span, "exit-drop");
        drops_from(0);
        terminate(Terminator::Kind::return_);
    }

    // --- statements -------------------------------------------------------------------------------

    void statements(BlockExpr& b) {
        Span saved = stmt_span_;
        for (StmtPtr& s : b.statements) {
            stmt_span_       = s->span;
            std::size_t mark = scopes_.back().owned.size();
            statement(*s);
            end_of_statement(*s, mark);
        }
        stmt_span_ = b.tail ? b.tail->span : saved;
    }

    // Temporaries are dropped at the end of their statement (spec 11), last made first. Those of
    // a variable's initializer, unless the variable is a number, bool or char, may be borrowed
    // from: they last until the end of the block (the AST backend's rule).
    void end_of_statement(Stmt& s, std::size_t mark) {
        if (s.kind == StmtKind::variable) {
            const Symbol*      sym = s.as<VariableStmt>().symbol;
            const types::Type* t   = sym ? sym->type : nullptr;
            if (!t || !(t->is_integer() || t->is_float() || t->is(Kind::bool_) || t->is(Kind::char_))) return;
        }
        std::vector<LocalId>& owned = scopes_.back().owned;
        if (mark >= owned.size()) return;
        std::vector<LocalId> ending, kept;
        for (std::size_t i = mark; i < owned.size(); ++i) (fn_.locals[owned[i]].symbol ? kept : ending).push_back(owned[i]);
        for (auto it = ending.rbegin(); it != ending.rend(); ++it) drop(local_place(*it));
        owned.resize(mark);
        owned.insert(owned.end(), kept.begin(), kept.end());
    }

    void statement(Stmt& s) {
        if (!s.allowed.empty()) fail(s.span, "'@std::allow'");
        switch (s.kind) {
        case StmtKind::variable: return variable(s.as<VariableStmt>());
        case StmtKind::assign: return assignment(s.as<AssignStmt>());
        case StmtKind::discard: return effect(*s.as<DiscardStmt>().value);
        case StmtKind::expression: return effect(*s.as<ExprStmt>().expr);
        case StmtKind::check: return check(s.as<CheckStmt>().check);
        case StmtKind::destructure: return destructure(s.as<DestructureStmt>());
        }
    }

    // As the AST backend: only a check whose run-time part is in this build mode generates code.
    void check(const Check& c) {
        if (!c.run_active || !c.condition) return;
        Statement s;
        s.kind  = Statement::Kind::check;
        s.check = &c;
        s.value = use_of(condition(*c.condition), tc_.bool_());
        emit(std::move(s));
    }

    // `auto (a, b) = pair;`: the tuple into a local nobody drops, its elements into the new variables
    // (a `_` element is dropped there). Over a container's elements (`for (auto (a, b) : list)`) the
    // names refer into the element.
    void destructure(DestructureStmt& d) {
        const types::Type* t = types::strip_ref(d.init->type);
        if (!t || !t->is(Kind::tuple) || t->args.size() != d.bindings.size()) fail(d.span, "destructuring this value");
        if (d.by_reference) {
            std::optional<Place> base = place_of(*d.init);
            if (!base) fail(d.span, "destructuring this value");
            for (std::size_t i = 0; i < d.bindings.size(); ++i) {
                DestructureBinding& b = d.bindings[i];
                if (b.wildcard || !b.symbol) continue;
                Place part = *base;
                part.projections.push_back(Projection{Projection::Kind::element, nullptr, t->args[i], static_cast<unsigned>(i)});
                part.type = t->args[i];
                const types::Type* bt = b.symbol->type;
                if (!bt->is(Kind::reference)) {   // `u32 n`: a copy of the element's part
                    if (!plain(bt) || bt != part.type) fail(b.span, "this destructuring");
                    LocalId id = add_local(bt, b.name, b.symbol, b.span);
                    live(id);
                    assign(local_place(id), use_of(copy_of(std::move(part)), bt));
                    continue;
                }
                LocalId id = add_local(bt, b.name, b.symbol, b.span);
                live(id);
                Operand o;
                o.kind     = Operand::Kind::ref;
                o.ref_type = bt;
                o.place    = std::move(part);
                assign(local_place(id), use_of(std::move(o), bt));
            }
            return;
        }
        if (!valued(t)) fail(d.span, "destructuring values of type " + types::to_string(t));
        LocalId whole = add_local(t, {}, nullptr, d.span);   // its parts go to the variables
        into(local_place(whole), *d.init);
        for (std::size_t i = 0; i < d.bindings.size(); ++i) {
            DestructureBinding& b  = d.bindings[i];
            const types::Type*  et = t->args[i];
            Place part = local_place(whole);
            part.projections.push_back(Projection{Projection::Kind::element, nullptr, et, static_cast<unsigned>(i)});
            part.type = et;
            if (b.wildcard || !b.symbol) {
                if (owned(et)) drop(std::move(part));
                continue;
            }
            if (b.symbol->type != et) fail(b.span, "this destructuring");
            LocalId id = add_local(et, b.name, b.symbol, b.span);
            live(id);
            assign(local_place(id), use_of(copy_of(std::move(part)), et));
            if (!owned(et)) continue;
            own(id);
            note(Statement::NoteKind::owned, nullptr, id);
        }
    }

    void live(LocalId id) {
        Statement s;
        s.kind  = Statement::Kind::storage_live;
        s.local = id;
        emit(std::move(s));
    }

    void variable(VariableStmt& v) {
        if (v.storage == Storage::compile_time) return;   // its uses are constants (spec 15)
        if (v.storage != Storage::local) fail(v.name_span, "static local variables");
        if (!v.symbol || !v.symbol->type) fail(v.name_span, "variables of an unknown type");
        const types::Type* t = v.symbol->type;
        if (!passable(t)) fail(v.name_span, "variables of type " + types::to_string(t));
        // The new variable is a new symbol: `u32 x = x + 1` still reads the outer `x`.
        LocalId id = add_local(t, v.name, v.symbol, v.name_span);
        Statement live;
        live.kind  = Statement::Kind::storage_live;
        live.local = id;
        emit(std::move(live));
        if (v.init && !t->is(Kind::reference)) note(Statement::NoteKind::copy, v.init.get(), 0, {}, nullptr, t);
        if (v.init && t->is(Kind::reference)) assign(local_place(id), use_of(ref_operand(*v.init, t), t));
        else if (v.init) into(local_place(id), *v.init);
        if (owned(t)) {   // after its initializer's temporaries: it is dropped before them
            own(id);
            note(Statement::NoteKind::owned, v.init.get(), id, {}, v.symbol);
        }
    }

    void assignment(AssignStmt& a) {
        if (a.op_symbol) {   // `x += y` through `operator+=` (spec 16)
            const FunctionDecl* f = body_decl(a.op_symbol);
            if (a.op == TokenKind::eq || !f) fail(a.span, "this user-defined assignment");
            if (f->name == token_kind_spelling(compound_operator(a.op))) {   // through `operator+`: `x = x + y`
                std::optional<Place> target = place_of(*a.target);
                if (!target || !valued(target->type)) fail(a.target->span, "assignments to this place");
                LocalId value = temp(target->type);
                assign(local_place(value), operator_call(a.op_symbol, *a.target, {a.value.get()}, a.span));
                if (owned(target->type)) drop(*target);
                assign(*target, use_of(read(local_place(value)), target->type));
                return;
            }
            if (!has_self(a.op_symbol)) fail(a.span, "this user-defined assignment");
            Statement s;
            s.kind  = Statement::Kind::eval;
            s.value = operator_call(a.op_symbol, *a.target, {a.value.get()}, a.span);
            emit(std::move(s));
            return;
        }
        std::optional<Place> target = place_of(*a.target);
        if (!target) fail(a.target->span, "assignments to this place");
        std::optional<Operand> distinct_value;
        if (a.distinct_underlying) {   // `d += x` on a distinct type (spec 34): its value, the one field
            target = underlying_place(std::move(*target), a.span);
            const types::Type* vt = types::strip_ref(a.value->type);
            if (distinct_underlying(vt)) {
                std::optional<Place> v = place_of(*a.value);
                if (!v) v = local_place(value_in_temp(*a.value));
                distinct_value = copy_of(underlying_place(std::move(*v), a.span));
            }
        }
        if (a.op == TokenKind::eq && owned(target->type)) {   // the new value first, then the old one goes
            LocalId value = temp(target->type);
            into(local_place(value), *a.value);
            drop(*target);
            assign(*target, use_of(read(local_place(value)), target->type));
            return;
        }
        if (a.op == TokenKind::eq) {
            into(*target, *a.value);
            return;
        }
        TokenKind op = compound_operator(a.op);
        if (op == TokenKind::error) fail(a.span, "this assignment operator");
        const types::Type* t = target->type;
        if (!is_scalar(t)) fail(a.span, "this assignment operator");
        // The target is read before the right side runs. When the right side is only a constant or a
        // place, reading it in the operation itself is the same.
        Operand current = copy_of(*target);
        if (!is_constant(*a.value) && !names_place(*a.value)) {
            LocalId before = temp(t);
            assign(local_place(before), use_of(current, t));
            current = copy_of(local_place(before));
        }
        Rvalue r;
        r.kind         = Rvalue::Kind::binary;
        r.op           = op;
        r.type         = t;
        r.operand_type = t;
        r.rhs_type     = a.value->type;
        r.span         = a.span;
        r.operands.push_back(std::move(current));
        r.operands.push_back(distinct_value ? std::move(*distinct_value) : operand(*a.value));
        if (distinct_value) r.rhs_type = r.operands.back().type();
        assign(*target, arithmetic(std::move(r)));
    }

    // The value inside a distinct type's place `p`: its one field.
    Place underlying_place(Place p, Span span) {
        const types::Type* under = distinct_underlying(p.type);
        if (!under) fail(span, "distinct types");
        const Symbol* field = fields_of(p.type->symbol).front();
        p.projections.push_back(Projection{Projection::Kind::field, field, under});
        p.type = under;
        return p;
    }

    static TokenKind compound_operator(TokenKind op) {
        switch (op) {
        case TokenKind::plus_eq: return TokenKind::plus;
        case TokenKind::minus_eq: return TokenKind::minus;
        case TokenKind::star_eq: return TokenKind::star;
        case TokenKind::slash_eq: return TokenKind::slash;
        case TokenKind::percent_eq: return TokenKind::percent;
        case TokenKind::amp_eq: return TokenKind::amp;
        case TokenKind::pipe_eq: return TokenKind::pipe;
        case TokenKind::caret_eq: return TokenKind::caret;
        case TokenKind::shl_eq: return TokenKind::shl;
        case TokenKind::shr_eq: return TokenKind::shr;
        case TokenKind::plus_percent_eq: return TokenKind::plus_percent;
        case TokenKind::minus_percent_eq: return TokenKind::minus_percent;
        case TokenKind::star_percent_eq: return TokenKind::star_percent;
        default: return TokenKind::error;
        }
    }

    // --- tidying ------------------------------------------------------------------------------------

    // Removes the blocks nothing reaches (after `return`, `break`, `continue`) and numbers the rest
    // in the order they were made, which is the AST backend's order: LLVM lays out the code the same
    // way. Blocks without a terminator end in `unreachable`.
    void tidy() {
        for (Block& b : fn_.blocks) {
            if (b.terminator.kind == Terminator::Kind::none) {
                b.terminator.kind = Terminator::Kind::unreachable;
                b.terminator.span = stmt_span_;
            }
        }
        std::vector<bool>    reached(fn_.blocks.size(), false);
        std::vector<BlockId> work{0};
        while (!work.empty()) {
            BlockId b = work.back();
            work.pop_back();
            if (reached[b]) continue;
            reached[b]          = true;
            std::vector<BlockId> next = successors(fn_.blocks[b].terminator);
            work.insert(work.end(), next.rbegin(), next.rend());
        }
        std::vector<BlockId> order;
        std::vector<long>    number(fn_.blocks.size(), -1);
        for (BlockId b = 0; b < fn_.blocks.size(); ++b) {
            if (!reached[b]) continue;
            number[b] = static_cast<long>(order.size());
            order.push_back(b);
        }
        std::vector<Block> kept;
        kept.reserve(order.size());
        for (BlockId b : order) {
            Block block = std::move(fn_.blocks[b]);
            Terminator& t = block.terminator;
            bool two = t.kind == Terminator::Kind::branch || t.kind == Terminator::Kind::yield_;
            if (two || t.kind == Terminator::Kind::goto_) t.target = static_cast<BlockId>(number[t.target]);
            if (two) t.otherwise = static_cast<BlockId>(number[t.otherwise]);
            kept.push_back(std::move(block));
        }
        fn_.blocks = std::move(kept);
    }
};

}   // namespace

Lowered lower(const sema::Symbol* fn, types::TypeContext& tc, Modes modes) {
    Lowered out;
    try {
        out.function = Lowerer(tc, modes).run(fn);
    } catch (const Unsupported& u) {
        out.reason = u.reason;
        out.where  = u.where;
    }
    return out;
}

Lowered lower_lambda(const ast::LambdaExpr& lambda, types::TypeContext& tc, Modes modes) {
    Lowered out;
    try {
        out.function = Lowerer(tc, modes).run_lambda(lambda);
    } catch (const Unsupported& u) {
        out.reason = u.reason;
        out.where  = u.where;
    }
    return out;
}

}   // namespace edax::eir
