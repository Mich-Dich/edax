// EIR: lowering a checked function body (docs/compiler/eir.md, "Lowering"). The rules are the AST
// backend's (llvm_backend.cpp), written down as statements: evaluation left to right, a compound
// assignment reads its target before the right side, an integer condition is compared with zero,
// a `for` over a range evaluates its bounds once and steps a hidden counter.

#include "edax/eir.hpp"

#include "edax/compile_time.hpp"

#include <algorithm>
#include <map>
#include <set>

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
        if (f->is_extern) fail(s->span, "extern functions");
        if (f->is_move) fail(s->span, "methods that consume 'this'");
        const auto* subst = sema::substitution_of(s);
        fn_.symbol        = s;
        const types::Type* result = tc_.void_();
        if (f->result) result = f->result->kind == TypeKind::deduce ? f->deduced_result : tc_.lower(*f->result, subst);
        if (!result) fail(s->span, "this 'deduce' function");
        if (!result->is(Kind::void_) && !passable(result)) fail(f->result->span, "results of type " + types::to_string(result));
        fn_.locals.push_back(Local{result, {}, nullptr, s->span, false});
        if (has_self(s)) {   // `this`: local 1, a reference to the object
            LocalId self = add_local(tc_.reference(tc_.user(s->parent), f->is_mut || f->is_destructor), "this", nullptr, s->span);
            fn_.locals[self].is_param = true;
            fn_.locals[self].is_this  = true;
            this_                     = self;
        }
        for (const Param& p : f->params) {
            if (p.is_pack) fail(p.span, "parameter packs");
            const types::Type* pt = tc_.lower(*p.type, subst);
            if (!passable(pt)) fail(p.span, "parameters of type " + types::to_string(pt));
            LocalId id = add_local(pt, p.name, p.symbol, p.span);
            fn_.locals[id].is_param = true;
        }
        fn_.param_count = fn_.locals.size() - 1;
        cur_            = new_block();
        stmt_span_      = f->body->span;
        scopes_.push_back(Scope{});   // the parameters' scope: they are dropped last
        for (LocalId l = 1; l <= fn_.param_count; ++l) {
            if (owned(fn_.locals[l].type)) own(l);
        }
        scopes_.push_back(Scope{});   // the body's
        statements(*f->body);
        Expr* tail = f->body->tail.get();
        if (fn_.returns_value() && tail && !ends_nowhere(*tail)) {
            result_into(*tail);
            close_scope();
            close_scope();
            terminate(Terminator::Kind::return_);
        } else if (fn_.returns_value()) {   // every path returns (the checker made sure of it)
            if (tail) effect(*tail);
            terminate(Terminator::Kind::unreachable);
        } else {
            if (tail) effect(*tail);
            close_scope();
            close_scope();
            terminate(Terminator::Kind::return_);
        }
        tidy();
        elaborate_drops(fn_, tc_.bool_());
        if (modes_.prove_checks) prove_checks(fn_);
        return std::move(fn_);
    }

    [[noreturn]] static void fail(Span where, std::string reason) { throw Unsupported{std::move(reason), where}; }

private:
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
    // The locals that need dropping per open scope, in the order they took their values (spec 12): a
    // scope's end, `return`, `break` and `continue` drop them last first.
    struct Scope {
        std::vector<LocalId> owned;
    };
    std::vector<Scope>                scopes_;
    std::map<const Symbol*, bool>     drop_memo_;
    std::map<const Symbol*, bool>     plain_memo_;
    std::optional<LocalId>            this_;   // in a method: the local holding `this`

    // --- types --------------------------------------------------------------------------------

    // The values EIR copies: numbers, `bool`, `char`, raw and function pointers, `std::str`, enums, and structs
    // and classes of them that need no drop.
    bool plain(const types::Type* t) {
        if (is_scalar(t) || is_str(t) || (t && (t->is(Kind::pointer) || t->is(Kind::nullptr_) || t->is(Kind::fn_ptr)))) return true;
        if (!t || !t->is(Kind::user) || !t->symbol) return false;
        const Symbol* s = t->symbol;
        if (is_tag_enum(t)) return true;
        if (s->kind == SymbolKind::enum_) {   // with payloads: copied bit for bit when none needs dropping
            return !(s->decl && s->decl->is_template && !s->template_of) && !needs_drop(t);
        }
        if (auto it = plain_memo_.find(s); it != plain_memo_.end()) return it->second;
        plain_memo_[s] = false;   // a struct can't contain itself by value
        bool ok = (s->kind == SymbolKind::struct_ || s->kind == SymbolKind::class_) && !types::is_union(s) && !s->base_class() &&
                  !s->has_vtable_pointer() &&
                  !(s->decl && s->decl->is_template && !s->template_of);
        for (const auto& [name, overloads] : s->members) {
            for (const Symbol* m : overloads) {
                if (m->function() && m->function()->is_destructor) ok = false;
            }
        }
        for (const Symbol* f : fields_of(s)) {
            if (!ok) break;
            const types::Type* ft = field_type(f);   // a reference field holds an address
            ok                    = plain(ft) || (ft->is(Kind::reference) && !is_interface(ft->inner));
        }
        plain_memo_[s] = ok;
        return ok;
    }

    // A type needs a destructor when it has one, or when a field, payload or base does (the AST
    // backend's rule).
    bool needs_drop(const types::Type* t) {
        if (!t) return false;
        if (t->is(Kind::function)) return true;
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
        if (!t || !t->is(Kind::user) || !t->symbol) return false;
        const Symbol* s = t->symbol;
        if (s->kind != SymbolKind::struct_ && s->kind != SymbolKind::class_ && s->kind != SymbolKind::enum_) return false;
        if (types::is_union(s) || (s->decl && s->decl->is_template && !s->template_of)) return false;
        return needs_drop(t);
    }

    bool valued(const types::Type* t) { return plain(t) || owned(t); }

    // What a parameter or result can be: a value EIR holds, or a reference to anything but an
    // interface (only its address moves).
    bool passable(const types::Type* t) {
        if (t && t->is(Kind::reference)) return !is_interface(t->inner);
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
        s.span = stmt_span_;
        fn_.blocks[cur_].statements.push_back(std::move(s));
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
        t.span = stmt_span_;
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

    // A value known when compiling: the checker's (a scalar), a literal, or a negated integer literal.
    bool is_constant(const Expr& e) {
        if (e.constant) {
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
            return s && (s->kind == SymbolKind::local || s->kind == SymbolKind::global) && !e.constant;
        }
        case ExprKind::this_: return true;
        case ExprKind::member: return names_place(*e.as<MemberExpr>().object);
        case ExprKind::unary: return e.as<UnaryExpr>().op == UnaryOp::deref && names_place(*e.as<UnaryExpr>().operand);
        default: return false;
        }
    }

    // The AST backend's notion of a place (is_place): what `match` borrows instead of owning. A
    // member is one even of a temporary; so are `operator[]` and calls returning a reference.
    static bool is_place(const Expr& e) {
        switch (e.kind) {
        case ExprKind::path: {
            const Symbol* s = e.as<PathExpr>().symbol;
            return s && (s->kind == SymbolKind::local || s->kind == SymbolKind::global) && !e.constant;
        }
        case ExprKind::this_:
        case ExprKind::member: return true;
        case ExprKind::index: return e.as<IndexExpr>().op_symbol != nullptr;
        case ExprKind::unary: return e.as<UnaryExpr>().op == UnaryOp::deref;
        case ExprKind::call: return e.type && e.type->is(Kind::reference) && !is_interface(e.type->inner);
        default: return false;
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
            if (s && s->kind == SymbolKind::global && !e.constant) {
                const types::Type* t = e.type;
                if (!t || t->is(Kind::reference)) fail(e.span, "this global variable");
                Place p;
                p.global      = s;
                p.global_type = t;
                p.type        = t;
                return p;
            }
            if (!s || s->kind != SymbolKind::local || e.constant) return std::nullopt;
            auto it = locals_.find(s);
            if (it == locals_.end()) fail(e.span, "this name");
            return through_reference(local_place(it->second));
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
        if (base.type && base.type->is(Kind::tuple)) fail(m.span, "tuples");
        if (!f || f->kind != SymbolKind::field || f->is_static) fail(m.span, "this member access");
        bool owned = false;   // a field of the type or of one of its bases
        for (const Symbol* s = base.type && base.type->is(Kind::user) ? base.type->symbol : nullptr; s; s = s->base_class()) {
            owned |= f->parent == s;
        }
        if (!owned || types::is_union(f->parent)) fail(m.span, "this member access");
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

    // The address of what `e` denotes, for a reference of type `to` (a parameter, variable or
    // result): a place's, or that of a temporary holding the value (as object_address in the AST
    // backend). An object of a derived class is referred to as its base: the base is at its start.
    Operand ref_operand(Expr& e, const types::Type* to) {
        if (e.kind == ExprKind::unary && (e.as<UnaryExpr>().op == UnaryOp::mut_marker || e.as<UnaryExpr>().op == UnaryOp::move)) {
            return ref_operand(*e.as<UnaryExpr>().operand, to);
        }
        if (is_interface(types::strip_ref(e.type))) fail(e.span, "interface references");
        if (e.kind == ExprKind::block) {   // `unsafe { *p }`: the place its value names
            auto& b = e.as<BlockExpr>();
            if (!b.tail) fail(e.span, "a block without a value");
            scopes_.push_back(Scope{});
            statements(b);
            Operand o = ref_operand(*b.tail, to);
            close_scope();
            return o;
        }
        if (e.kind == ExprKind::if_ || e.kind == ExprKind::match) fail(e.span, "references to the value of 'if' and 'match'");
        std::optional<Place> p = place_of(e);
        if (!p) p = local_place(value_in_temp(e));
        if (!derives(p->type, to->inner)) fail(e.span, "this reference conversion");
        Operand o;
        o.kind     = Operand::Kind::ref;
        o.ref_type = to;
        o.place    = std::move(*p);
        return o;
    }

    // `e` as the function's result: its value, or the address it denotes for a reference result.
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
    Rvalue rvalue(Expr& e) {
        if (e.conversion == Expr::Conversion::string_to_str) return string_view(e);
        if (e.conversion != Expr::Conversion::none) fail(e.span, "implicit conversions");
        if (ends_nowhere(e) || is_void(e)) fail(e.span, "a value of type " + (e.type ? types::to_string(e.type) : std::string("?")));
        const types::Type* t = value_type(e);
        if (is_constant(e)) return use_of(constant_of(t, &e), t);
        if (std::optional<Place> p = place_of(e)) return use_of(read(std::move(*p)), t);
        switch (e.kind) {
        case ExprKind::member: {   // a field of a temporary: `make().x`, `make_pointer()->x`
            auto& m = e.as<MemberExpr>();
            if (m.object->constant) fail(e.span, "reflection");
            return use_of(copy_of(project(local_place(value_in_temp(*m.object)), m)), t);
        }
        case ExprKind::unary: return unary(e.as<UnaryExpr>(), t);
        case ExprKind::binary: {
            auto& bx = e.as<BinaryExpr>();
            if (bx.op == TokenKind::amp_amp || bx.op == TokenKind::pipe_pipe) break;
            return binary(bx, t);
        }
        case ExprKind::call: return call(e.as<CallExpr>(), t);
        case ExprKind::cast: return cast(e.as<CastExpr>(), t);
        case ExprKind::struct_literal: return aggregate(e.as<StructLiteralExpr>(), t);
        case ExprKind::default_: {
            Rvalue r;
            r.kind = Rvalue::Kind::default_;
            r.type = t;
            r.span = e.span;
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
                                                  "spin_hint", "assume", "prefetch_read", "prefetch_write"};
        Expr* receiver = nullptr;
        if (c.callee->kind == ExprKind::path) {
            const auto& segs = c.callee->as<PathExpr>().path.segments;
            bool is_raw = segs.size() == 3 && segs[0].name == "std" && segs[1].name == "raw" && raw.contains(segs[2].name);
            if (c.callee->as<PathExpr>().symbol || !is_raw) return std::nullopt;
        } else if (c.callee->kind == ExprKind::member) {
            auto& me = c.callee->as<MemberExpr>();
            if (me.symbol || me.object->constant || me.arrow || me.name.segments.empty()) return std::nullopt;
            const types::Type* ot   = types::strip_ref(me.object->type);
            const std::string& name = me.name.segments.back().name;
            bool known = (ot && ot->is(Kind::pointer) && name == "offset") ||
                         (is_str(ot) && (name == "length" || name == "as_ptr" || name == "is_empty") && c.args.empty()) ||
                         (ot && (ot->is_integer() || ot->is_float()) && types::is_number_method(ot, name));
            if (!known) return std::nullopt;
            receiver = me.object.get();
        } else {
            return std::nullopt;
        }
        if (c.wrapped) return std::nullopt;
        if (!t->is(Kind::void_) && !plain(t)) fail(c.span, "results of type " + types::to_string(t));
        Rvalue r;
        r.kind         = Rvalue::Kind::builtin;
        r.builtin_call = &c;
        r.type         = t;
        r.span         = c.span;
        if (receiver) r.operands.push_back(operand(*receiver));
        for (ExprPtr& a : c.args) r.operands.push_back(operand(*a));
        return r;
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
            close_scope();
            return;
        }
        case ExprKind::binary: {
            auto& bx = e.as<BinaryExpr>();
            if (bx.op != TokenKind::amp_amp && bx.op != TokenKind::pipe_pipe) break;
            if (e.conversion != Expr::Conversion::none) fail(e.span, "implicit conversions");
            // dest = lhs; if it decides the result, done; else dest = rhs.
            bool    and_op = bx.op == TokenKind::amp_amp;
            assign(dest, condition_value(*bx.lhs));
            BlockId rhs = new_block();
            BlockId end = new_block();
            if (and_op) branch(copy_of(dest), rhs, end);
            else branch(copy_of(dest), end, rhs);
            start(rhs);
            assign(dest, condition_value(*bx.rhs));
            go_to(end);
            start(end);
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
            close_scope();
            return;
        }
        case ExprKind::while_: lower_while(e.as<WhileExpr>()); return;
        case ExprKind::match: lower_match(e.as<MatchExpr>(), nullptr); return;
        case ExprKind::try_: lower_try(e.as<TryExpr>(), nullptr); return;
        case ExprKind::for_: lower_for(e.as<ForExpr>()); return;
        case ExprKind::return_: lower_return(e.as<ReturnExpr>()); return;
        case ExprKind::break_:
        case ExprKind::continue_: {
            if (loops_.empty()) fail(e.span, "'break' outside a loop");
            drops_from(loops_.back().scope);
            go_to(e.kind == ExprKind::break_ ? loops_.back().exit : loops_.back().next);
            return;
        }
        case ExprKind::call: {   // the callee first: why a call isn't covered is the more useful reason
            if (e.conversion != Expr::Conversion::none) fail(e.span, "implicit conversions");
            if (!e.type) fail(e.span, "expressions of an unknown type");
            if (owned(e.type)) {   // a value nobody takes: destroyed at once
                LocalId t = temp(e.type);
                assign(local_place(t), call(e.as<CallExpr>(), e.type));
                drop(local_place(t));
                return;
            }
            Statement s;
            s.kind  = Statement::Kind::eval;
            s.value = call(e.as<CallExpr>(), e.type);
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
        if (u.distinct_result) fail(u.span, "distinct types");
        if (u.op == UnaryOp::move || u.op == UnaryOp::mut_marker) return rvalue(*u.operand);
        if (u.op == UnaryOp::address_of || u.op == UnaryOp::address_of_mut) {   // `&x`: a raw pointer (spec 13)
            if (!t->is(Kind::pointer)) fail(u.span, "'&' giving this type");
            return use_of(ref_operand(*u.operand, t), t);
        }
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
        if (bx.distinct_result) fail(bx.span, "distinct types");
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
        if (c.wrapped || c.dispatch_hint) fail(c.span, "this call");
        const Symbol*        s = nullptr;
        std::optional<Operand> receiver;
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
                receiver = copy_of(local_place(*this_));
            }
        } else if (c.callee->kind == ExprKind::member) {
            auto& me = c.callee->as<MemberExpr>();
            s        = me.symbol;
            if (me.object->constant) fail(c.span, "reflection");
            if (!s || s->kind != SymbolKind::method) {
                std::string name = me.name.segments.empty() ? "?" : me.name.segments.back().name;
                const types::Type* ot = types::strip_ref(me.object->type);
                std::string        what = (ot ? types::to_string(ot) : "?") + "." + name;
                fail(c.span, "calls of the compiler's own methods and function values (" + what + ")");
            }
            const types::Type* object = types::strip_ref(me.object->type);
            if (me.arrow && object && object->is(Kind::pointer)) object = object->inner;
            std::optional<Place> pointee;   // `p->method()` through `operator*`
            if (me.deref_symbol) {
                pointee = smart_deref(*me.object, me.deref_symbol, me.span);
                object  = pointee->type;
            }
            if (!object || !object->is(Kind::user)) fail(c.span, "methods of this type");
            if (is_interface(object)) fail(c.span, "interface calls");
            if (has_self(s) && me.name.segments.size() == 1 && has_vtable(object->symbol)) fail(c.span, "virtual calls");
            const FunctionDecl* f = body_decl(s);
            if (f && f->is_move) fail(c.span, "calls of methods that consume 'this'");
            if (has_self(s)) {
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
        if (f->is_abstract) fail(c.span, "calling an abstract method");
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
        return r;
    }

    // The arguments of a call of `s`: an address for a reference parameter, the value otherwise.
    void arguments(Rvalue& r, const Symbol* s, const FunctionDecl* f, const std::vector<Expr*>& args) {
        for (std::size_t i = 0; i < args.size(); ++i) {
            const types::Type* pt = tc_.lower(*f->params[i].type, sema::substitution_of(s));
            if (!passable(pt)) fail(args[i]->span, "arguments of type " + types::to_string(pt));
            if (pt->is(Kind::reference)) r.operands.push_back(ref_operand(*args[i], pt));
            else r.operands.push_back(operand(*args[i]));
        }
    }

    // A call of the operator `s` (spec 16): a method takes `self` as its receiver, a free function
    // as its first argument.
    Rvalue operator_call(const Symbol* s, Expr& self, std::vector<Expr*> args, Span span) {
        const FunctionDecl* f = body_decl(s);
        if (!f || !f->result) fail(span, "this operator");
        if (f->is_defaulted) fail(span, "defaulted operators");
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
        auto castable = [](const types::Type* x) { return is_scalar(x) || (x && x->is(Kind::pointer)); };
        if (!castable(t) || !castable(from)) fail(c.span, "casts of these types");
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

    Rvalue aggregate(StructLiteralExpr& sl, const types::Type* t) {
        if (!t->is(Kind::user)) fail(sl.span, "this struct literal");
        std::vector<const Symbol*> fields = fields_of(t->symbol);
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
                if (is_interface(ft->inner)) fail(fi.span, "interface references");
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
        if (name != "value_or" && name != "expect") fail(c.span, "'" + name + "'");
        const types::Type* value = payload_of(ok);
        if (value->is(Kind::reference) || value->is(Kind::void_)) fail(c.span, "'" + name + "' on this type");
        LocalId self = temp(ot);
        into(local_place(self), *me.object);
        std::optional<LocalId> fallback;
        if (name == "value_or") {   // evaluated first, whichever way it goes
            fallback = temp(value_type(*c.args[0]));
            into(local_place(*fallback), *c.args[0]);
        }
        LocalId out  = temp(t);
        BlockId good = new_block();
        BlockId bad  = new_block();
        BlockId end  = new_block();
        LocalId test = temp(tc_.bool_());
        assign(local_place(test), tag_is(local_place(self), ok));
        branch(copy_of(local_place(test)), good, bad);
        start(good);
        if (fallback && owned(fn_.locals[*fallback].type)) drop(local_place(*fallback));
        assign(local_place(out), use_of(copy_of(payload_place(local_place(self), ok)), t));
        forget(self);
        go_to(end);
        start(bad);
        if (fallback) {
            const Symbol* error = alternative_named(e, "error");
            if (error && carries(error) && needs_drop(payload_of(error))) drop(payload_place(local_place(self), error));
            forget(self);
            assign(local_place(out), use_of(read(local_place(*fallback)), t));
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
        assign(local_place(0), std::move(back));
        forget(self);
        drops_from(0);
        terminate(Terminator::Kind::return_);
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
        default: fail(p.span, "this pattern");
        }
    }

    // `match`: the arms in order, each its tests, bindings, guard and body (spec 07). A place is
    // matched where it is (bindings copy or refer to its parts); a temporary or `move x` belongs to
    // the match: a binding takes its payload, or the match's end drops it. No arm: a panic.
    void lower_match(MatchExpr& m, const Place* dest) {
        Expr* scrutinee  = m.scrutinee.get();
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
        std::size_t owned_before = scopes_.back().owned.size();
        branch(condition(*w.condition), body_bb, exit_bb);
        if (scopes_.back().owned.size() != owned_before) fail(w.condition->span, "values that need dropping in a loop condition");
        start(body_bb);
        loops_.push_back(Loop{exit_bb, cond_bb, scopes_.size()});
        scopes_.push_back(Scope{});
        effect(*w.body);
        close_scope();
        loops_.pop_back();
        go_to(cond_bb);
        start(exit_bb);
    }

    // `for (T i : lo..hi)`: the bounds once, then a hidden counter. With `..=` a flag says whether
    // to go on, so `0..=u8::max` ends.
    void lower_for(ForExpr& f) {
        if (f.unrolled || f.is_compile_time) fail(f.span, "'for compile_time'");
        if (f.len_symbol || f.next_symbol || f.drain_symbol) fail(f.span, "'for' over containers and streams");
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
        effect(*f.body);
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
        go_to(cond_bb);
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

    void lower_return(ReturnExpr& r) {
        if (r.value) {
            if (fn_.returns_value()) result_into(*r.value);
            else effect(*r.value);
        }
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
        case StmtKind::destructure: fail(s.span, "destructuring");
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
        if (v.init && t->is(Kind::reference)) assign(local_place(id), use_of(ref_operand(*v.init, t), t));
        else if (v.init) into(local_place(id), *v.init);
        if (owned(t)) own(id);   // after its initializer's temporaries: it is dropped before them
    }

    void assignment(AssignStmt& a) {
        if (a.distinct_underlying) fail(a.span, "distinct types");
        if (a.op_symbol) {   // `x += y` through `operator+=` (spec 16)
            const FunctionDecl* f = body_decl(a.op_symbol);
            if (a.op == TokenKind::eq || !f || f->name == token_kind_spelling(compound_operator(a.op)) || !has_self(a.op_symbol)) {
                fail(a.span, "this user-defined assignment");
            }
            Statement s;
            s.kind  = Statement::Kind::eval;
            s.value = operator_call(a.op_symbol, *a.target, {a.value.get()}, a.span);
            emit(std::move(s));
            return;
        }
        std::optional<Place> target = place_of(*a.target);
        if (!target) fail(a.target->span, "assignments to this place");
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
        r.operands.push_back(operand(*a.value));
        assign(*target, arithmetic(std::move(r)));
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
            const Terminator& t = fn_.blocks[b].terminator;
            if (t.kind == Terminator::Kind::branch) work.push_back(t.otherwise);
            if (t.kind == Terminator::Kind::goto_ || t.kind == Terminator::Kind::branch) work.push_back(t.target);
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
            if (t.kind == Terminator::Kind::goto_ || t.kind == Terminator::Kind::branch) t.target = static_cast<BlockId>(number[t.target]);
            if (t.kind == Terminator::Kind::branch) t.otherwise = static_cast<BlockId>(number[t.otherwise]);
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

}   // namespace edax::eir
