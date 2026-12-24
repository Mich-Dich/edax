#include "edax/ownership.hpp"
#include "edax/ast_walk.hpp"
#include "edax/compile_time.hpp"

#include "edax/ast_printer.hpp"
#include "edax/types.hpp"

#include <algorithm>
#include <utility>
#include <format>
#include <functional>
#include <set>
#include <unordered_map>

namespace edax {

using namespace ast;
using sema::LocalKind;
using sema::Module;
using sema::Symbol;
using sema::SymbolKind;
using types::Kind;
using types::Type;

namespace {

enum class Copy { yes, no, unknown };

std::string quoted(const Type* t) { return "'" + types::to_string(t) + "'"; }

// Moved locals at one program point. Unreachable states (after return/break) merge as identity.
struct State {
    bool                           reachable = true;
    std::map<const Symbol*, Span>  moved;   // local -> where it was moved
    // Locals of a @std::must_consume type that may still hold their value (on some path).
    std::map<const Symbol*, Span>  must_alive;

    static State unreachable() {
        State s;
        s.reachable = false;
        return s;
    }
    bool operator==(const State& o) const {
        if (reachable != o.reachable) return false;
        if (moved.size() != o.moved.size() || must_alive.size() != o.must_alive.size()) return false;
        for (const auto& [sym, span] : moved) {
            if (!o.moved.count(sym)) return false;
        }
        return true;
    }
};

State merge(const State& a, const State& b) {
    if (!a.reachable) return b;
    if (!b.reachable) return a;
    State out = a;
    for (const auto& [sym, span] : b.moved) out.moved.emplace(sym, span);
    for (const auto& [sym, span] : b.must_alive) out.must_alive.emplace(sym, span);
    return out;
}

struct LoopContext {
    int           depth     = 0;   // the block depth outside the loop
    State         breaks    = State::unreachable();
    State         continues = State::unreachable();
    const Symbol* borrowed  = nullptr;   // container the loop iterates by reference
    bool          borrow_mut = false;
    std::vector<std::string> path;       // the fields from `borrowed` to the container (`w.b`: b), spec 34
    Span          span;
    std::string   var;
};

// A local reference `T& r = x...;` keeps `x` borrowed until r's last use.
struct Borrow {
    const Symbol* ref;
    const Symbol* root;
    Span          decl;
    std::uint32_t live_end;
    // A singleton's fields are separate places (singletons): the fields borrowed, and whether the
    // reference is `mut` (then reading them conflicts too).
    std::vector<std::string> path      = {};
    bool                     exclusive = true;
};

// A view held in a local (`holder`) that borrows `root` (spec 12, 27): a lambda with reference
// captures, a `std::str` of a string, a thread that borrows, a darray of such handles. While the
// holder is alive, `root` is frozen (shared) or not usable at all (exclusive).
struct ViewBorrow {
    const Symbol* holder;
    const Symbol* root;
    bool          exclusive;
    Span          at;         // where the borrow starts
    bool          to_scope_end;   // the holder has a destructor: it borrows until its scope ends
    int           depth;      // the block depth of the holder's scope
    std::vector<std::string> path;   // the fields from `root` to what is borrowed (`t.position`: position), spec 34
};

class Ownership {
public:
    Ownership(sema::Program& program, DiagnosticEngine& diags)
        : program_(program), diags_(diags), tc_(*program.types) {
        this_root_.name = "this";
    }

    void run() {
        compute_singleton_effects();
        check_plugin_singletons();
        if (shares_state_) note_touched_rows();
        for (auto& [name, m] : program_.modules) {
            module_          = m.get();
            checks_own_code_ = !program_.shared_modules.contains(m.get());
            check_types_and_signatures(*m);
            if (m->header) walk_file(m->header->ast);
            if (m->source) walk_file(m->source->ast);
        }
        checks_own_code_ = true;   // instances are made in the binary that uses them
        for (std::size_t i = 0; i < program_.instances.size(); ++i) {
            walk_instance(*program_.instances[i], *program_.instance_copies[i]);
        }
    }

    // The members of a template instance (spec 14), walked with its parameters substituted.
    void walk_instance(Symbol& inst, ast::Decl& copy) {
        if (copy.kind == DeclKind::enum_) return;
        module_    = inst.module;
        cur_subst_ = &inst.template_subst;
        if (copy.kind == DeclKind::function) {
            walk_function(copy.as<FunctionDecl>());
        } else {
            for (DeclPtr& m : copy.as<TypeDecl>().members) {
                // A method nobody uses may not compile for these arguments (`clone()` of an
                // element type that can't be cloned): like the type checker, only used methods count.
                bool lazy = m->kind == DeclKind::function && !m->as<FunctionDecl>().is_destructor &&
                            !m->as<FunctionDecl>().is_virtual && !m->as<FunctionDecl>().is_override &&
                            !program_.used_instance_methods.count(m.get());
                if (program_.pending_methods.count(m.get())) continue;   // never used: never checked
                if (lazy) ++silent_;
                walk_decl(*m);
                if (lazy) --silent_;
            }
        }
        cur_subst_ = nullptr;
    }

    // Lowers a type written in the code being checked (`owner` null) or in the declaration of
    // `owner`, which may belong to a template instance (spec 14).
    const Type* lower(const TypeExpr& t, const Symbol* owner = nullptr) {
        return tc_.lower(t, owner ? substitution_of(owner) : cur_subst_);
    }

private:
    // --- diagnostics ----------------------------------------------------------------------

    Diagnostic& error(DiagCode code, Span span, std::string message, std::string label = {}) {
        if (silent_ > 0) {
            scratch_ = Diagnostic{code, Severity::error, {}, span, {}, {}};
            return scratch_;
        }
        return diags_.report(code, span, std::move(message), std::move(label));
    }
    static void note(Diagnostic& d, std::string message, std::optional<Span> span = std::nullopt) {
        d.notes.push_back(Note{std::move(message), span});
    }

    // --- classification -------------------------------------------------------------------

    Copy copy_kind(const Type* t) {
        if (!t) return Copy::unknown;
        switch (t->kind) {
        case Kind::error:
        case Kind::type_param:
        case Kind::untyped_int:
        case Kind::untyped_float:
        case Kind::untyped_default: return Copy::unknown;
        case Kind::user: return user_copy(t->symbol);
        case Kind::external: return external_copy(t);
        case Kind::function: return Copy::no;   // owns its callable on the heap (spec 18)
        case Kind::generator: return Copy::no;  // a stream: two copies would hand out the same values
        case Kind::array: return copy_kind(t->inner);
        case Kind::tuple: {   // a tuple is a copy type if all its elements are
            Copy c = Copy::yes;
            for (const Type* e : t->args) c = combine(c, copy_kind(e));
            return c;
        }
        case Kind::closure: {   // a lambda copies like its captured values (references are views)
            Copy c = Copy::yes;
            if (const LambdaExpr* l = tc_.lambda_of(t)) {
                for (const Capture& cap : l->captures) {
                    if (cap.kind == CaptureKind::ref || cap.kind == CaptureKind::mut_ref || !cap.symbol) continue;
                    c = combine(c, copy_kind(cap.symbol->type));
                }
            }
            return c;
        }
        default: return Copy::yes;   // built-ins, references, raw pointers, ranges, string literals
        }
    }

    Copy combine(Copy a, Copy b) {
        if (a == Copy::no || b == Copy::no) return Copy::no;
        if (a == Copy::unknown || b == Copy::unknown) return Copy::unknown;
        return Copy::yes;
    }

    Copy external_copy(const Type* t) {
        // std::format_args is move-only: formatting consumes it, so its holes run at most once (spec 31).
        static const std::set<std::string_view> copy = {"std::str",       "std::span",
                                                        "std::exit_code", "std::ordering", "std::sort_order",
                                                        "std::weak_ptr_never"};
        static const std::set<std::string_view> owning = {
            "std::string",   "std::darray", "std::unique_ptr", "std::shared_ptr", "std::weak_ptr",
            "std::file",     "std::hash_map", "std::tree_map", "std::function",  "std::mutex",
            "std::atomic",   "std::filesystem::path", "std::format_args"};
        std::string_view base = t->external_base();
        if (base.starts_with("std::exit_code") || base.starts_with("std::ordering")) return Copy::yes;
        if (copy.count(base)) return Copy::yes;
        if (owning.count(base)) return Copy::no;
        if (base == "std::result" || base == "std::option" || base == "std::array") {
            const std::vector<const Type*>* args = tc_.external_args(t);
            if (!args) return Copy::unknown;
            Copy c = Copy::yes;
            for (const Type* a : *args) c = combine(c, copy_kind(a));
            return c;
        }
        return Copy::unknown;
    }

    Copy user_copy(const Symbol* s) {
        if (auto it = copy_memo_.find(s); it != copy_memo_.end()) return it->second;
        copy_memo_[s] = Copy::unknown;   // recursion guard
        Copy c = Copy::yes;
        if (s->kind == SymbolKind::interface || (s->decl && sema::find_annotation(s->decl->annotations, "std::must_consume"))) {
            c = Copy::no;   // a value that must be consumed once can't be copied
        } else if (s->kind == SymbolKind::enum_) {
            for (const Symbol* a : s->member_order) {
                if (a->alternative && a->alternative->payload) c = combine(c, copy_kind(lower(*a->alternative->payload, a)));
            }
        } else {
            std::function<void(const Symbol*)> walk = [&](const Symbol* t) {
                for (const Symbol* b : t->bases) walk(b);
                if (t->has_opaque_base) c = combine(c, Copy::unknown);
                for (const Symbol* m : t->member_order) {
                    if (m->kind == SymbolKind::method && m->function() && m->function()->is_destructor) c = Copy::no;
                    if (m->kind == SymbolKind::field && !m->is_static) {
                        c = combine(c, copy_kind(lower(*m->decl->as<VariableDecl>().type, m)));
                    }
                }
            };
            walk(s);
        }
        copy_memo_[s] = c;
        return c;
    }

    bool is_view(const Type* t) {
        if (!t) return false;
        if (t->is_c_function() || t->is_plugin_function()) return true;   // a view of its std::c_library / std::plugin_library
        switch (t->kind) {
        case Kind::reference: return true;
        case Kind::array: return is_view(t->inner);
        case Kind::tuple:   // a view if any element is
            return std::any_of(t->args.begin(), t->args.end(), [&](const Type* e) { return is_view(e); });
        case Kind::generator: {   // a generator with reference or view parameters, or a method's, is a view
            const FunctionDecl* f = t->symbol ? t->symbol->function() : nullptr;
            if (!f) return false;
            if (t->symbol->parent && t->symbol->parent->is_type() && !f->is_static) return true;   // it holds `this`
            for (const Param& p : f->params) {
                if (p.symbol && is_view(p.symbol->type)) return true;
            }
            return false;
        }
        case Kind::closure: {   // a lambda with reference captures is a view (spec 18)
            const LambdaExpr* l = tc_.lambda_of(t);
            if (!l) return false;
            for (const Capture& c : l->captures) {
                if (c.kind == CaptureKind::ref || c.kind == CaptureKind::mut_ref) return true;
                if (c.symbol && is_view(c.symbol->type)) return true;
            }
            return false;
        }
        case Kind::external: {
            std::string_view base = t->external_base();
            if (base == "std::str" || base == "std::span" || base == "std::format_args") return true;
            if (const std::vector<const Type*>* args = tc_.external_args(t)) {
                for (const Type* a : *args) {
                    if (is_view(a)) return true;
                }
            }
            return false;
        }
        case Kind::user: {
            const Symbol* s = t->symbol;
            if (s->decl && (s->kind == SymbolKind::struct_ || s->kind == SymbolKind::class_)) {
                if (s->decl->as<TypeDecl>().is_view) return true;
                // A container of views is a view: `std::darray<std::str>` (spec 12).
                return std::any_of(s->template_args.begin(), s->template_args.end(), [&](const Type* a) { return is_view(a); });
            }
            if (s->kind == SymbolKind::enum_) {
                if (view_memo_.count(s)) return view_memo_[s];
                view_memo_[s] = false;
                bool v = false;
                for (const Symbol* a : s->member_order) {
                    if (a->alternative && a->alternative->payload && is_view(lower(*a->alternative->payload, a))) v = true;
                }
                return view_memo_[s] = v;
            }
            return false;
        }
        default: return false;
        }
    }

    // Why a type cannot be cloned (empty if it can, or if unknown).
    std::string clone_blocker(const Type* t, int depth = 0) {
        if (!t || depth > 8 || copy_kind(t) == Copy::yes) return "";
        if (t->is(Kind::function)) return std::format("{} cannot be cloned (it owns a callable)", quoted(t));
        if (t->is(Kind::array)) return clone_blocker(t->inner, depth + 1);
        if (t->is(Kind::tuple)) {
            for (const Type* e : t->args) {
                if (std::string b = clone_blocker(e, depth + 1); !b.empty()) return b;
            }
            return "";
        }
        if (t->is(Kind::external)) {
            std::string_view base = t->external_base();
            if (base == "std::unique_ptr" || base == "std::file" || base == "std::mutex" || base == "std::atomic") {
                return std::format("{} cannot be cloned", quoted(t));
            }
            return "";
        }
        if (!t->is(Kind::user)) return "";
        const Symbol* s = t->symbol;
        if (s->kind == SymbolKind::class_) {
            if (!s->members.count("clone")) return std::format("class {} has no 'clone()' method", quoted(t));
            // Shared pointers clone the pointer (one more owner), never what they point to.
            if (std::string k = s->key(); k == "std::shared_ptr" || k == "std::weak_ptr") return "";
            for (const Type* a : s->template_args) {   // `std::darray<T>` clones its elements
                std::string why = clone_blocker(a, depth + 1);
                if (!why.empty()) return why;
            }
            return "";
        }
        if (s->kind == SymbolKind::struct_) {
            for (const Symbol* m : s->member_order) {
                if (m->kind != SymbolKind::field || m->is_static) continue;
                const Type* ft = lower(*m->decl->as<VariableDecl>().type, m);
                std::string why = clone_blocker(ft, depth + 1);
                if (!why.empty()) return std::format("field '{}': {}", m->name, why);
            }
        }
        if (s->kind == SymbolKind::enum_) {
            for (const Symbol* a : s->member_order) {
                if (!a->alternative || !a->alternative->payload) continue;
                std::string why = clone_blocker(lower(*a->alternative->payload, a), depth + 1);
                if (!why.empty()) return std::format("alternative '{}': {}", a->name, why);
            }
        }
        return "";
    }

    // --- type and signature rules ---------------------------------------------------------

    void check_types_and_signatures(Module& m) {
        for (Symbol* s : m.item_order) {
            if (s->kind == SymbolKind::global && s->decl && s->decl->kind == DeclKind::variable && s->decl->as<VariableDecl>().type) {
                const auto& v = s->decl->as<VariableDecl>();
                if (v.storage != Storage::compile_time && must_consume(lower(*v.type))) {
                    note(error(DiagCode::E5031, v.type->span,
                               std::format("'{}' has type {}, which is @std::must_consume, but a module-level variable is destroyed "
                                           "implicitly after main", s->name, quoted(lower(*v.type))),
                               "never consumed"),
                         "keep it in a type with a destructor that ends it (that destructor is where it is consumed)");
                }
            }
            if (s->kind == SymbolKind::struct_ || s->kind == SymbolKind::class_) {
                bool view = s->decl->as<TypeDecl>().is_view;
                for (Symbol* f : s->member_order) {
                    if (f->kind == SymbolKind::method) {
                        check_signature(*f, /*is_method=*/!f->is_static);
                        continue;
                    }
                    if (f->kind != SymbolKind::field || view) continue;
                    const auto& v  = f->decl->as<VariableDecl>();
                    const Type* ft = lower(*v.type);
                    if (s->decl->as<TypeDecl>().is_union) {   // spec 34: nothing to destroy, since nobody knows the member
                        if (copy_kind(ft) == Copy::no || ft->is(Kind::reference)) {
                            note(error(DiagCode::E5001, v.type->span,
                                       std::format("member '{}::{}' has type {}, which is not a copy type", s->name, f->name, quoted(ft)),
                                       "not plain data"),
                                 "a union doesn't know which member it holds, so it can't destroy or copy one: store plain data, "
                                 "or use an enum with payloads");
                        }
                        if (v.init) {
                            error(DiagCode::E5001, v.init->span, std::format("member '{}::{}' of a union has a default", s->name, f->name),
                                  "a literal sets one member");
                        }
                        continue;
                    }
                    if (ft->is(Kind::reference)) {
                        Diagnostic& d = error(DiagCode::E5010, v.type->span,
                                              std::format("field '{}::{}' is a reference", s->name, f->name),
                                              "reference field");
                        note(d, "references only live in parameters, locals and loops; store a value, a smart "
                                "pointer, or declare the type 'view'");
                    } else if (is_view(ft)) {
                        Diagnostic& d = error(DiagCode::E5011, v.type->span,
                                              std::format("field '{}::{}' has view type {}, but '{}' is not a view type",
                                                          s->name, f->name, quoted(ft), s->name),
                                              "view field");
                        note(d, std::format("declare it 'view {} {}', or store an owning type such as std::string",
                                            sema::to_string(s->kind), s->name));
                    }
                }
            } else if (s->kind == SymbolKind::function) {
                check_signature(*s, false);
            }
        }
    }

    // A `compile_time` constant (global or local) whose value is stored in the program: static
    // data, which lives as long as the program does (spec 15).
    static bool is_static_data(const Symbol* s) {
        if (!s) return false;
        if (s->kind == SymbolKind::local) return s->is_compile_time_local;
        return s->kind == SymbolKind::global && s->decl && s->decl->kind == DeclKind::variable &&
               s->decl->as<VariableDecl>().storage == Storage::compile_time;
    }

    // The path, member or index chain `e` starts at (`table.items[2]` -> table), or null.
    static const Symbol* root_symbol(const Expr& e) {
        switch (e.kind) {
        case ExprKind::path: return e.as<PathExpr>().symbol;
        case ExprKind::member: return root_symbol(*e.as<MemberExpr>().object);
        case ExprKind::index: return root_symbol(*e.as<IndexExpr>().object);
        default: return nullptr;
        }
    }

    // Whether `v` is (a part of) static data, `std::none`, `std::some` of static data, or the
    // result of a call that borrows from nothing (which can only be static data itself).
    bool static_value(const Expr& v) {
        if (v.kind == ExprKind::path) {
            const Symbol* s = v.as<PathExpr>().symbol;
            if (s && s->kind == SymbolKind::alternative) return true;
        }
        if (is_static_data(root_symbol(v))) return true;
        if (v.kind != ExprKind::call) return false;
        const auto& c = v.as<CallExpr>();
        const Symbol* callee = c.callee->kind == ExprKind::path ? c.callee->as<PathExpr>().symbol : nullptr;
        if (callee && callee->kind == SymbolKind::alternative) return c.args.size() == 1 && static_value(*c.args[0]);
        if (!callee || callee->kind != SymbolKind::function) return false;
        for (const ExprPtr& a : c.args) {
            if (a->type && is_view(a->type)) return false;
        }
        return v.type && is_view(v.type);
    }

    // Whether every value the body returns is (a part of) static data: then a reference result
    // needs no parameter to borrow from.
    bool returns_static_data(const FunctionDecl& f) {
        if (!f.body) return false;
        bool any = false, all = true;
        auto returned = [&](const Expr& v) {
            any = true;
            all = all && static_value(v);
        };
        ast::walk_exprs(*f.body, [&](Expr& e) {
            if (e.kind == ExprKind::lambda) return false;
            if (e.kind == ExprKind::return_ && e.as<ReturnExpr>().value) returned(*e.as<ReturnExpr>().value);
            return true;
        });
        if (f.body->tail) returned(*f.body->tail);
        return any && all;
    }

    // A function returning a reference or view must have one place to borrow from (spec 12).
    void check_signature(const Symbol& s, bool is_method) {
        const FunctionDecl* f = s.function();
        if (!f || !f->result || f->is_destructor) return;
        const Type* r = lower(*f->result, &s);
        if (!is_view(r) || is_method) return;
        // Compile-time-only code returns values of the interpreter, which live for the whole
        // compilation (`std::build::current_mode()`, spec 24).
        if (f->is_compile_time && !f->is_run_time) return;
        std::vector<const Param*> sources;
        for (const Param& p : f->params) {
            // In a template, a parameter whose type depends on the template's parameters
            // (`std::span<T>`) is known only per instance: it may be the place to borrow from.
            const Type* t = lower(*p.type, &s);
            if (is_view(t) || (f->is_template && t && t->kind == Kind::error)) sources.push_back(&p);
        }
        if (sources.size() == 1) return;
        if (const FunctionDecl* b = body_of(&s); sources.empty() && b) {
            if (returns_static_data(*b)) return;
            // A std template whose body is parsed at its first use: its returns are checked in
            // the instances (E5013), where the body exists.
            if (b->is_template && b->has_deferred_body()) return;
        }   // a compile_time constant lives as long as the program
        if (sources.empty() && has_singletons_) {   // `mut renderer& renderer()`: borrows a singleton's field
            if (auto it = summaries_.find(body_of(&s)); it != summaries_.end() && (it->second.returns || !it->second.returns_parts.empty())) return;
        }
        if (sources.empty()) {
            Diagnostic& d = error(DiagCode::E5012, f->result->span,
                                  std::format("'{}' returns {} but has no reference parameter to borrow from", f->name,
                                              quoted(r)),
                                  "nothing to borrow from");
            note(d, "return an owning value (e.g. std::string) instead");
        } else {
            Diagnostic& d = error(DiagCode::E5012, f->result->span,
                                  std::format("'{}' returns {}, which could borrow from '{}' or '{}'", f->name, quoted(r),
                                              sources[0]->name, sources[1]->name),
                                  "ambiguous source");
            note(d, "a returned reference must borrow from 'this' or from the only reference parameter");
        }
    }

    // --- function walk --------------------------------------------------------------------

    void walk_file(ast::File& file) {
        for (DeclPtr& d : file.decls) walk_decl(*d);
    }

    void walk_decl(Decl& d) {
        switch (d.kind) {
        case DeclKind::function:
            if (program_.deferred_errors.count(&d)) break;   // a broken instance method nobody uses
            if (program_.pending_methods.count(&d)) break;   // never used: never checked
            walk_function(d.as<FunctionDecl>());
            break;
        case DeclKind::struct_:
        case DeclKind::class_:
        case DeclKind::interface:
            for (DeclPtr& m : d.as<TypeDecl>().members) walk_decl(*m);
            break;
        default: break;
        }
    }

    std::map<std::uint32_t, std::string> consumed_by_;   // the span of a consuming call: its method's name

    struct FunctionFrame {
        State                          state;
        std::vector<LoopContext>       loops;
        std::vector<Borrow>            borrows;
        std::vector<ViewBorrow>        views;
        int                            depth = 0;
        std::map<const Symbol*, std::uint32_t> live_end;
        bool                           returns_view = false;
        std::string                    name;
    };

    void walk_function(FunctionDecl& fn) {
        if (!fn.body) return;
        FunctionFrame saved = std::move(frame_);
        frame_              = FunctionFrame{};
        frame_.name         = fn.name;
        const Type* result  = fn.result && (fn.result->kind == ast::TypeKind::deduce || fn.result->kind == ast::TypeKind::auto_)
                                  ? fn.deduced_result
                                  : fn.result ? lower(*fn.result) : nullptr;
        frame_.returns_view = result && is_view(result);
        compute_live_ranges(*fn.body);
        for (const Param& p : fn.params) {   // a by-value parameter that must be consumed ends with the body
            if (p.symbol && p.type && p.type->kind != ast::TypeKind::reference && must_consume(lower(*p.type))) {
                frame_.state.must_alive[p.symbol] = p.span;
                holder_depth_[p.symbol]          = 1;
            }
        }
        walk_block(*fn.body);
        frame_ = std::move(saved);
    }

    // For every local: the position up to which it is used. A use inside a loop that the
    // local was declared outside of keeps it alive until the end of that loop.
    void compute_live_ranges(BlockExpr& body) {
        std::vector<Span> loop_spans;
        std::function<void(Expr&)> visit = [&](Expr& e) {
            if (e.kind == ExprKind::path) {
                const Symbol* s = e.as<PathExpr>().symbol;
                if (s && s->kind == SymbolKind::local) {
                    std::uint32_t end = e.span.end;
                    for (const Span& l : loop_spans) {
                        if (s->span.begin < l.begin && e.span.begin >= l.begin) end = std::max(end, l.end);
                    }
                    frame_.live_end[s] = std::max(frame_.live_end[s], end);
                }
            }
            bool is_loop = e.kind == ExprKind::while_ || e.kind == ExprKind::for_;
            if (is_loop) loop_spans.push_back(e.span);
            for_each_child(e, visit);
            if (is_loop) loop_spans.pop_back();
        };
        visit(body);
    }

    // Calls `f` on every direct sub-expression (statements included).
    static void for_each_child(Expr& e, const std::function<void(Expr&)>& f) {
        auto stmt = [&](Stmt& s) {
            switch (s.kind) {
            case StmtKind::variable:
                if (s.as<VariableStmt>().init) f(*s.as<VariableStmt>().init);
                break;
            case StmtKind::assign:
                f(*s.as<AssignStmt>().target);
                f(*s.as<AssignStmt>().value);
                break;
            case StmtKind::discard: f(*s.as<DiscardStmt>().value); break;
            case StmtKind::destructure: f(*s.as<DestructureStmt>().init); break;
            case StmtKind::expression: f(*s.as<ExprStmt>().expr); break;
            case StmtKind::check: {   // only the run-time part runs in the program (spec 23)
                Check& c = s.as<CheckStmt>().check;
                if (c.run_active && c.condition) {
                    f(*c.condition);
                    f(*c.message);
                }
                break;
            }
            }
        };
        switch (e.kind) {
        case ExprKind::unary: f(*e.as<UnaryExpr>().operand); break;
        case ExprKind::binary:
            f(*e.as<BinaryExpr>().lhs);
            f(*e.as<BinaryExpr>().rhs);
            break;
        case ExprKind::range:
            f(*e.as<RangeExpr>().lo);
            f(*e.as<RangeExpr>().hi);
            break;
        case ExprKind::call:
            f(*e.as<CallExpr>().callee);
            for (ExprPtr& a : e.as<CallExpr>().args) f(*a);
            if (e.as<CallExpr>().wrapped) f(*e.as<CallExpr>().wrapped);
            break;
        case ExprKind::index:
            f(*e.as<IndexExpr>().object);
            f(*e.as<IndexExpr>().index);
            break;
        case ExprKind::member: f(*e.as<MemberExpr>().object); break;
        case ExprKind::string_literal:
            for (FormatPart& part : e.as<LiteralExpr>().format_parts) {
                if (part.expr) f(*part.expr);
            }
            break;
        case ExprKind::try_: f(*e.as<TryExpr>().operand); break;
        case ExprKind::cast: f(*e.as<CastExpr>().operand); break;
        case ExprKind::bit: f(*e.as<BitExpr>().operand); break;
        case ExprKind::struct_literal:
            for (FieldInit& fi : e.as<StructLiteralExpr>().fields) f(*fi.value);
            break;
        case ExprKind::tuple:
            for (ExprPtr& x : e.as<TupleExpr>().elements) f(*x);
            break;
        case ExprKind::list:
            for (ExprPtr& x : e.as<ListExpr>().elements) f(*x);
            break;
        case ExprKind::lambda:
            for (Capture& c : e.as<LambdaExpr>().captures) {
                if (c.init) f(*c.init);
            }
            f(*e.as<LambdaExpr>().body);
            break;
        case ExprKind::if_: {
            auto& i = e.as<IfExpr>();
            if (i.is_compile_time && i.taken >= 0) {   // only the taken branch exists (spec 15)
                if (i.taken == 0) f(*i.then_block);
                if (i.taken == 1) f(*i.else_branch);
                break;
            }
            f(*i.condition);
            f(*i.then_block);
            if (i.else_branch) f(*i.else_branch);
            break;
        }
        case ExprKind::match:
            f(*e.as<MatchExpr>().scrutinee);
            for (MatchArm& a : e.as<MatchExpr>().arms) {
                if (a.guard) f(*a.guard);
                f(*a.body);
            }
            break;
        case ExprKind::block:
            for (StmtPtr& s : e.as<BlockExpr>().statements) stmt(*s);
            if (e.as<BlockExpr>().tail) f(*e.as<BlockExpr>().tail);
            break;
        case ExprKind::while_:
            f(*e.as<WhileExpr>().condition);
            f(*e.as<WhileExpr>().body);
            break;
        case ExprKind::for_:
            if (e.as<ForExpr>().unrolled) {   // `for compile_time`: the checked copies (spec 26)
                for (BlockPtr& copy : e.as<ForExpr>().copies) f(*copy);
                break;
            }
            f(*e.as<ForExpr>().iterable);
            f(*e.as<ForExpr>().body);
            break;
        case ExprKind::return_:
            if (e.as<ReturnExpr>().value) f(*e.as<ReturnExpr>().value);
            break;
        case ExprKind::yield_: f(*e.as<YieldExpr>().value); break;
        case ExprKind::await_: f(*e.as<AwaitExpr>().value); break;
        default: break;
        }
    }

    // --- uses, moves, mutations -----------------------------------------------------------

    static const Symbol* local_of(const Expr& e) {
        if (e.kind != ExprKind::path) return nullptr;
        const Symbol* s = e.as<PathExpr>().symbol;
        return s && s->kind == SymbolKind::local ? s : nullptr;
    }

    // The local an expression's place is rooted in: `a.b[i].c` -> a. `this` has its own root.
    const Symbol* root_of(const Expr& e) {
        switch (e.kind) {
        case ExprKind::path: {
            if (const Symbol* s = e.as<PathExpr>().symbol; is_singleton(s)) return s;
            return local_of(e);
        }
        case ExprKind::this_: return &this_root_;
        case ExprKind::member: return e.as<MemberExpr>().arrow ? nullptr : root_of(*e.as<MemberExpr>().object);
        case ExprKind::index: return root_of(*e.as<IndexExpr>().object);
        case ExprKind::unary: {
            UnaryOp op = e.as<UnaryExpr>().op;
            return op == UnaryOp::move || op == UnaryOp::mut_marker ? root_of(*e.as<UnaryExpr>().operand) : nullptr;
        }
        default: return nullptr;
        }
    }

    void use(const Symbol* s, Span span) {
        if (!frame_.state.reachable) return;
        if (auto it = frame_.state.moved.find(s); it != frame_.state.moved.end()) {
            if (silent_ == 0 && reported_.insert({s, span.begin}).second) {
                bool earlier_iteration = it->second.begin > span.begin;
                Diagnostic& d = error(DiagCode::E5002, span, std::format("'{}' is used after it was moved", s->name),
                                      "used after move");
                std::string where = earlier_iteration ? "moved here, in an earlier iteration of the loop" : "moved here";
                if (auto c = consumed_by_.find(it->second.begin); c != consumed_by_.end()) {
                    where += std::format(" by the consuming method '{}'", c->second);
                }
                note(d, where, it->second);
                note(d, std::format("assign a new value to '{}' first, or move a '.clone()' instead", s->name));
            }
        }
        for (const ViewBorrow& v : frame_.views) {
            if (v.root == s && v.exclusive && view_active(v, span) && reaches_view(v, place_)) view_conflict(v, span, "use");
        }
        for (const LoopContext& l : frame_.loops) {
            if (l.borrowed == s && l.borrow_mut && reaches_loop(l, place_)) {
                Diagnostic& d = error(DiagCode::E5021, span,
                                      std::format("'{}' is used while the loop borrows it mutably through '{}'", s->name, l.var),
                                      "conflicting use");
                note(d, "a 'mut T&' is the only way to reach the object while it is alive", l.span);
            }
        }
    }

    // The end of what is evaluated before the change being checked: the value of an assignment, or the value
    // arguments of a mut method call. A reference whose last use is in it no longer borrows (`x = f(r)`,
    // `counts.insert(key, r + 1)`).
    std::uint32_t evaluated_to_ = 0;

    // The end of a call's arguments when all of them are copied before the call starts (two-phase), else 0: a
    // reference or a view among them is still used while the method runs.
    std::uint32_t copied_arguments_end(const CallExpr& c, const FunctionDecl& fn, const Symbol* owner) {
        if (c.args.empty() || c.args.size() > fn.params.size() || (fn.is_template && !(owner && owner->template_of))) return 0;
        for (std::size_t i = 0; i < c.args.size(); ++i) {
            const Type* param = lower(*fn.params[i].type, owner);
            if (!param || param->is(Kind::reference) || is_view(param) || !c.args[i]->type || is_view(types::strip_ref(c.args[i]->type))) return 0;
        }
        return c.args.back()->span.end;
    }

    // --- what a type's own methods change -------------------------------------------------------
    // `this.step()` inside a method of the same type changes the fields that `step` changes, itself or
    // through the methods it calls on `this`; the others stay free for references held meanwhile.
    // Only for calls on `this`: from outside, a type's methods borrow all of the object, so what a
    // caller may do never depends on a method's body.

    using Path = std::vector<std::string>;

    struct OwnWrites {
        std::vector<Path>                fields;    // an empty path: all of `this`
        std::vector<const FunctionDecl*> calls;     // the methods it calls on `this`
        bool                             returns_mut = false;
    };
    std::unordered_map<const FunctionDecl*, OwnWrites> own_writes_;

    // The method that `this.name(...)` runs when that is known here, or null: another receiver, or a
    // method that a derived class may replace.
    const FunctionDecl* own_method(const MemberExpr& callee) {
        if (callee.arrow || callee.object->kind != ExprKind::this_) return nullptr;
        const FunctionDecl* f = body_of(callee.symbol);
        if (!f || !f->body || f->is_static || f->is_move || f->is_abstract || f->is_virtual || f->is_override) return nullptr;
        return f;
    }

    const OwnWrites& own_writes(const FunctionDecl* f) {
        auto [it, fresh] = own_writes_.try_emplace(f);
        if (!fresh) return it->second;
        OwnWrites out;
        // What a `mut` method returns a reference to may be changed through it by the method's caller.
        out.returns_mut = f->is_mut && f->result && (f->result->kind == TypeKind::tuple ||
                                                     (f->result->kind == TypeKind::reference && f->result->as<ReferenceType>().is_mut));
        for_each_part(*f->body, [&](Expr& e, bool write) { find_own_writes(e, write, out); });
        if (f->body->tail && out.returns_mut) find_own_writes(*f->body->tail, true, out);
        return own_writes_[f] = std::move(out);
    }

    // Every expression directly in a block, and whether its place is changed there.
    static void for_each_part(BlockExpr& b, const std::function<void(Expr&, bool)>& visit) {
        for (StmtPtr& st : b.statements) {
            switch (st->kind) {
            case StmtKind::variable:
                if (auto& v = st->as<VariableStmt>(); v.init) visit(*v.init, makes_mut_reference(v));
                break;
            case StmtKind::assign:
                visit(*st->as<AssignStmt>().target, true);
                visit(*st->as<AssignStmt>().value, false);
                break;
            case StmtKind::discard: visit(*st->as<DiscardStmt>().value, false); break;
            case StmtKind::destructure: visit(*st->as<DestructureStmt>().init, false); break;
            case StmtKind::expression: visit(*st->as<ExprStmt>().expr, false); break;
            case StmtKind::check:
                if (Check& c = st->as<CheckStmt>().check; c.condition) visit(*c.condition, false);
                break;
            }
        }
        if (b.tail) visit(*b.tail, false);
    }

    void find_own_writes(Expr& e, bool write, OwnWrites& out) {
        if (root_of(e) == &this_root_) {
            if (write) {
                Path path;
                bool ended = false;
                field_path(e, path, ended);
                out.fields.push_back(std::move(path));
            }
            if (e.kind == ExprKind::this_) return;
        }
        auto visit = [&](Expr& x, bool w) { find_own_writes(x, w, out); };
        switch (e.kind) {
        case ExprKind::member: visit(*e.as<MemberExpr>().object, false); return;
        case ExprKind::unary: {
            auto& u = e.as<UnaryExpr>();
            visit(*u.operand, write || u.op == UnaryOp::mut_marker || u.op == UnaryOp::address_of_mut || u.op == UnaryOp::move);
            return;
        }
        case ExprKind::call: {
            auto& c = e.as<CallExpr>();
            if (c.callee->kind == ExprKind::member) {
                auto& me = c.callee->as<MemberExpr>();
                if (const FunctionDecl* own = own_method(me)) {
                    if (own->is_mut) out.calls.push_back(own);
                } else {
                    const FunctionDecl* fn      = me.symbol ? me.symbol->function() : nullptr;
                    const Type*         t       = types::strip_ref(me.object->type);
                    bool                unknown = !me.symbol && (!t || t->is_unknown());
                    visit(*me.object, unknown || (fn && !fn->is_static && (fn->is_mut || fn->is_move)) ||
                                          (!me.symbol && types::is_mutating_library_method(t, me.name.segments.back().name)));
                }
            } else {
                visit(*c.callee, false);
            }
            for (ExprPtr& a : c.args) visit(*a, false);
            if (c.wrapped) for_each_part(*c.wrapped, visit);
            return;
        }
        case ExprKind::lambda: {
            auto& l = e.as<LambdaExpr>();
            for (Capture& cap : l.captures) {
                if (cap.init) visit(*cap.init, cap.kind == CaptureKind::mut_ref);
            }
            for_each_part(*l.body, visit);
            return;
        }
        case ExprKind::cast: visit(*e.as<CastExpr>().operand, casts_to_mut(e.as<CastExpr>())); return;
        case ExprKind::return_:
            if (e.as<ReturnExpr>().value) visit(*e.as<ReturnExpr>().value, out.returns_mut);
            return;
        case ExprKind::tuple: for_each_child(e, [&](Expr& x) { visit(x, write); }); return;
        case ExprKind::block: for_each_part(e.as<BlockExpr>(), visit); return;
        case ExprKind::for_: {
            auto& f = e.as<ForExpr>();
            if (f.unrolled) {
                for (BlockPtr& copy : f.copies) for_each_part(*copy, visit);
                return;
            }
            visit(*f.iterable, f.is_mut || (f.type && f.type->kind == ast::TypeKind::reference && f.type->as<ReferenceType>().is_mut));
            for_each_part(*f.body, visit);
            return;
        }
        default: for_each_child(e, [&](Expr& x) { visit(x, false); }); return;
        }
    }

    // `this.method()` while something borrows a field that the method changes.
    void check_own_call(const FunctionDecl& method, Span span) {
        std::vector<std::pair<const FunctionDecl*, std::string>> queue{{&method, method.name}};
        std::set<const FunctionDecl*>                            seen{&method};
        for (std::size_t i = 0; i < queue.size(); ++i) {
            auto [f, chain]      = queue[i];
            const OwnWrites& own = own_writes(f);
            for (const Path& path : own.fields) {
                if (own_conflict(method, path, chain, span)) return;
            }
            for (const FunctionDecl* next : own.calls) {
                if (seen.insert(next).second) queue.push_back({next, chain + " -> " + next->name});
            }
        }
    }

    bool own_conflict(const FunctionDecl& method, const Path& changed, const std::string& chain, Span span) {
        auto report = [&](DiagCode code, std::string_view holder, Span held_at) {
            if (silent_ != 0 || !reported_.insert({&this_root_, span.begin}).second) return true;
            Diagnostic& d = error(code, span, std::format("'{}' changes '{}', which '{}' refers to", method.name,
                                                          place_text(Effect{&this_root_, changed, true}), holder),
                                  "changes a borrowed field");
            note(d, std::format("'{}' borrows it here", holder), held_at);
            note(d, std::format("through {}", chain));
            return true;
        };
        for (const ViewBorrow& v : frame_.views) {
            if (v.root == &this_root_ && view_active(v, span) && overlaps(v.path, changed)) return report(DiagCode::E5022, v.holder->name, v.at);
        }
        for (const LoopContext& l : frame_.loops) {
            if (l.borrowed == &this_root_ && overlaps(l.path, changed)) return report(DiagCode::E5021, l.var, l.span);
        }
        for (const Borrow& b : frame_.borrows) {
            if (b.root == &this_root_ && span.begin > b.decl.end && std::max(span.begin, evaluated_to_) < b.live_end && overlaps(b.path, changed)) {
                return report(DiagCode::E5022, b.ref->name, b.decl);
            }
        }
        return false;
    }

    void mutation(const Symbol* root, Span span, std::string_view action, const Expr* place = nullptr) {
        if (!root) return;
        for (const ViewBorrow& v : frame_.views) {
            if (v.root == root && !v.exclusive && view_active(v, span) && reaches_view(v, place ? place : place_)) view_conflict(v, span, action);
        }
        for (const LoopContext& l : frame_.loops) {
            if (l.borrowed == root && reaches_loop(l, place)) {
                Diagnostic& d = error(DiagCode::E5021, span,
                                      std::format("cannot {} '{}' while the loop borrows it", action, root->name),
                                      "the loop holds a reference");
                note(d, std::format("'{}' refers into '{}' for the whole loop", l.var, root->name), l.span);
            }
        }
        std::vector<std::string> changed;   // the fields changed: different fields are separate places (spec 34)
        {
            bool ended = false;
            if (const Expr* at = place ? place : place_) field_path(*at, changed, ended);
        }
        for (const Borrow& b : frame_.borrows) {
            if (!overlaps(b.path, changed)) continue;
            if (b.root == root && span.begin > b.decl.end && std::max(span.begin, evaluated_to_) < b.live_end) {
                Diagnostic& d = error(DiagCode::E5022, span,
                                      std::format("cannot {} '{}' while '{}' refers to it", action, root->name, b.ref->name),
                                      "still borrowed");
                note(d, std::format("'{}' borrows from '{}' here and is used later", b.ref->name, root->name), b.decl);
            }
        }
    }

    // --- consumption: copies and implicit moves -------------------------------------------

    // `value` is stored into a place of type `target` (or returned / passed by value).
    void consume(Expr& value, const Type* target, bool is_return = false) {
        // binds a reference or view (std::string -> std::str): no copy. A std::format_args is a view
        // that moves: formatting it consumes it (spec 31).
        const Type* tt = target ? types::strip_ref(target) : nullptr;
        bool format_args = tt && tt->is(Kind::external) && tt->name == "std::format_args" && !target->is(Kind::reference);
        if (target && is_view(target) && !format_args) return;
        check_copy(value, is_return);
    }

    void check_copy(Expr& e, bool is_return) {
        switch (e.kind) {
        case ExprKind::unary: {
            UnaryOp op = e.as<UnaryExpr>().op;
            if (op == UnaryOp::move || op == UnaryOp::mut_marker) return;
            if (op != UnaryOp::deref) return;
            break;   // *p copies the pointee
        }
        case ExprKind::block:
            if (e.as<BlockExpr>().tail) check_copy(*e.as<BlockExpr>().tail, is_return);
            return;
        case ExprKind::if_: {
            auto& i = e.as<IfExpr>();
            check_copy(*i.then_block, is_return);
            if (i.else_branch) check_copy(*i.else_branch, is_return);
            return;
        }
        case ExprKind::match:
            for (MatchArm& a : e.as<MatchExpr>().arms) check_copy(*a.body, is_return);
            return;
        case ExprKind::path: {
            const Symbol* sym = e.as<PathExpr>().symbol;
            if (sym && sym->kind == SymbolKind::alternative) return;   // `std::none`, `token::end`: a new value
            break;
        }
        case ExprKind::member:
        case ExprKind::index: break;
        case ExprKind::call:   // a call that gives a reference (`first(xs)`, `map.get(k).value_or(...)`) names a place
            if (e.type && e.type->is(Kind::reference)) break;
            return;
        default: return;   // temporaries are moved
        }
        const Type* t = types::strip_ref(e.type);
        if (copy_kind(t) != Copy::no) return;
        const Symbol* local = local_of(e);
        if (local && frame_.state.moved.count(local)) return;   // already reported as E5002
        if (is_return && local && !local->is_reference && !local->borrows_match &&
            (local->local_kind == LocalKind::variable || local->local_kind == LocalKind::value_param ||
             local->local_kind == LocalKind::binding || local->local_kind == LocalKind::capture)) {
            return;   // `return x;` moves a local implicitly (spec 12)
        }
        std::string what = e.kind == ExprKind::path ? ast::to_string(e.as<PathExpr>().path) : "this value";
        if (e.kind == ExprKind::member) what = "this field";
        Diagnostic& d = error(DiagCode::E5001, e.span,
                              std::format("{} has type {}, which is not a copy type",
                                          e.kind == ExprKind::path ? "'" + what + "'" : what, quoted(t)),
                              "would be copied");
        if (local && local->borrows_match) {
            note(d, std::format("'{0}' names a part of the matched value, which is borrowed: use '{0}.clone()', or match a temporary or 'move x' to take it", what));
        } else if (local && !local->is_reference) {
            note(d, std::format("write 'move {0}' to transfer ownership, or '{0}.clone()' for a visible copy", what));
        } else if (e.kind == ExprKind::member) {
            note(d, "a field cannot be moved out: use '.clone()', 'std::take(mut obj.field)' or 'std::replace(...)'");
        } else {
            note(d, "use '.clone()' to make a visible copy");
        }
    }

    // --- statements and expressions -------------------------------------------------------

    void walk_block(BlockExpr& b) {
        std::size_t borrows = frame_.borrows.size();
        ++frame_.depth;
        for (StmtPtr& s : b.statements) walk_stmt(*s);
        if (b.tail) walk(*b.tail);
        if (b.tail) {   // a block's value moves out of it
            if (const Symbol* l = local_of(*b.tail)) frame_.state.must_alive.erase(l);
        }
        if (frame_.state.reachable) {   // the block's locals end here
            for (auto it = frame_.state.must_alive.begin(); it != frame_.state.must_alive.end();) {
                auto d = holder_depth_.find(it->first);
                if (d != holder_depth_.end() && d->second >= frame_.depth) {
                    must_consume_error(it->first, Span{b.span.file, b.span.end > 0 ? b.span.end - 1 : 0, b.span.end},
                                       "goes out of scope without being consumed");
                    it = frame_.state.must_alive.erase(it);
                } else {
                    ++it;
                }
            }
        }
        frame_.borrows.resize(borrows);   // references declared in the block are gone
        int d = frame_.depth--;
        std::erase_if(frame_.views, [&](const ViewBorrow& v) { return v.depth >= d; });   // so are its views
    }

    // --- views that borrow (spec 12, 27) ----------------------------------------------------

    std::map<const Symbol*, int> holder_depth_;
    std::set<const Symbol*>      loop_holders_;   // loop variables that borrow: their borrow ends with the loop

    // Whether destroying a value of `t` runs code (a destructor somewhere inside).
    bool drops(const Type* t, int depth = 0) {
        if (!t || depth > 20) return false;
        switch (t->kind) {
        case Kind::array: return drops(t->inner, depth + 1);
        case Kind::tuple:
            return std::any_of(t->args.begin(), t->args.end(), [&](const Type* e) { return drops(e, depth + 1); });
        case Kind::function: return true;
        case Kind::generator: return true;   // its locals are known only to code generation
        case Kind::closure: {
            const LambdaExpr* l = tc_.lambda_of(t);
            if (!l) return false;
            for (const Capture& c : l->captures) {
                if ((c.kind == CaptureKind::move || c.kind == CaptureKind::init) && c.symbol && drops(c.symbol->type, depth + 1)) return true;
            }
            return false;
        }
        case Kind::user: {
            const Symbol* s = t->symbol;
            for (const Symbol* m : s->member_order) {
                if (m->kind == SymbolKind::method && m->function() && m->function()->is_destructor) return true;
                if (m->kind == SymbolKind::field && !m->is_static && drops(lower(*m->decl->as<VariableDecl>().type, m), depth + 1)) return true;
                if (m->kind == SymbolKind::alternative && m->alternative->payload && drops(lower(*m->alternative->payload, m), depth + 1)) return true;
            }
            if (const Symbol* b = s->base_class()) return drops(tc_.user(b), depth + 1);
            return false;
        }
        default: return false;
        }
    }

    // What the value of `e` borrows: (root, exclusive) pairs.
    std::vector<std::pair<const Symbol*, bool>> borrows_of(const Expr& e) {
        std::vector<std::pair<const Symbol*, bool>> out;
        auto add_holder = [&](const Symbol* holder) {
            for (const ViewBorrow& v : frame_.views) {
                if (v.holder == holder) out.push_back({v.root, v.exclusive});
            }
        };
        switch (e.kind) {
        case ExprKind::lambda:
            for (const Capture& c : e.as<LambdaExpr>().captures) {
                const Symbol* outer = c.captured;
                if (!outer) continue;
                if (c.kind == CaptureKind::ref || c.kind == CaptureKind::mut_ref) {
                    if (outer->kind == SymbolKind::local) out.push_back({outer, c.kind == CaptureKind::mut_ref});
                    add_holder(outer);
                } else {
                    add_holder(outer);   // a view captured by copy or move keeps its borrows
                }
            }
            return out;
        case ExprKind::path:
            if (const Symbol* l = local_of(e)) add_holder(l);
            return out;
        case ExprKind::member: {   // a view field of a view or of a reference: `info.name` borrows what `info` borrows
            const auto& me = e.as<MemberExpr>();
            if (me.arrow || !e.type || !is_view(e.type)) return out;
            if (const Symbol* root = root_of(*me.object)) {
                add_holder(root);
                for (const Borrow& b : frame_.borrows) {
                    if (b.ref == root) out.push_back({b.root, false});
                }
                return out;
            }
            return temporary_sources(*me.object);
        }
        case ExprKind::unary: {
            const auto& u = e.as<UnaryExpr>();
            if (u.op == UnaryOp::move || u.op == UnaryOp::mut_marker) return borrows_of(*u.operand);
            return out;
        }
        case ExprKind::cast: {   // `cast::dynamic<T&>(x)`: a reference to the same object
            const auto& c = e.as<CastExpr>();
            if (c.variant != "dynamic") return out;
            if (const Symbol* root = root_of(*c.operand)) {
                out.push_back({root, casts_to_mut(c)});
                add_holder(root);
                return out;
            }
            return temporary_sources(*c.operand);
        }
        case ExprKind::call: {
            const auto& c = e.as<CallExpr>();
            if (!c.type || !is_view(c.type) || c.type->is(Kind::reference)) return out;
            if (c.callee->kind == ExprKind::member) {   // `s.as_str()`, `list.as_mut_span()`: borrows the receiver
                const auto& me = c.callee->as<MemberExpr>();
                const FunctionDecl* fn = me.symbol ? me.symbol->function() : nullptr;
                if (fn && !fn->is_static) {
                    const Symbol* root = root_of(*me.object);
                    if (root) out.push_back({root, fn->is_mut});
                    if (root) add_holder(root);
                    if (!root) {   // a method of a temporary view: `list.as_mut_span().chunks(n)`
                        for (auto b : borrows_of(*me.object)) out.push_back(b);
                    }
                } else if (!me.symbol) {
                    for (auto b : passed_on(*me.object)) out.push_back(b);
                }
            }
            // A generator keeps its parameters: what goes to a reference parameter stays borrowed while
            // it lives (functions/generators.md).
            if (types::strip_ref(c.type)->is(Kind::generator)) {
                const Symbol*       g  = types::strip_ref(c.type)->symbol;
                const FunctionDecl* fn = g ? g->function() : nullptr;
                for (std::size_t i = 0; fn && i < c.args.size() && i < fn->params.size(); ++i) {
                    const Type* pt = fn->params[i].symbol ? fn->params[i].symbol->type : nullptr;
                    if (!pt || !pt->is(Kind::reference)) continue;
                    if (const Symbol* root = root_of(*c.args[i])) {
                        out.push_back({root, pt->is_mut});
                        add_holder(root);
                    } else {
                        for (auto b : borrows_of(*c.args[i])) out.push_back(b);
                    }
                }
            }
            // A function's view result borrows what its view arguments borrow (spec 12):
            // `std::thread::spawn([&x]() { ... })`. With several view arguments it may borrow from
            // any of them (`spawn(options{ .name = ... }, [mut &x]() { ... })`), so all of them count.
            // A `std::str` can't be where a reference to an object comes from: `find(name.as_str())`.
            bool objects = refers_to_objects(c.type);
            for (const ExprPtr& a : c.args) {
                if (a->type && is_view(a->type) && !(objects && types::strip_ref(a->type)->external_base() == "std::str")) {
                    for (auto b : borrows_of(*a)) out.push_back(b);
                }
            }
            return out;
        }
        default: return out;
        }
    }

    // Whether the only thing `t` borrows is an object of a struct, class or enum: `T&`, `std::option<T&>`.
    bool refers_to_objects(const Type* t, int depth = 0) {
        if (!t || depth > 4) return false;
        if (t->is(Kind::reference)) return t->inner && t->inner->is(Kind::user) && !is_view(t->inner);
        const std::vector<const Type*>* args = nullptr;
        if (std::string_view base = t->external_base(); base == "std::option" || base == "std::result") args = tc_.external_args(t);
        if (t->is(Kind::user) && t->symbol->template_of && t->symbol->ns == "std" && (t->symbol->template_of->name == "option" || t->symbol->template_of->name == "result")) {
            args = &t->symbol->template_args;
        }
        if (!args || args->empty()) return false;
        return std::all_of(args->begin(), args->end(), [&](const Type* a) { return !is_view(a) || refers_to_objects(a, depth + 1); }) &&
               std::any_of(args->begin(), args->end(), [&](const Type* a) { return is_view(a); });
    }

    // Whether `cast::dynamic<mut T&>(...)`.
    static bool casts_to_mut(const CastExpr& c) {
        return c.variant == "dynamic" && c.target && c.target->kind == TypeKind::reference && c.target->as<ReferenceType>().is_mut;
    }

    // What a method the compiler provides (`expect`, `value_or` of option and result) passes on
    // from its receiver `object`: the views the option or result holds.
    std::vector<std::pair<const Symbol*, bool>> passed_on(const Expr& object) {
        std::vector<std::pair<const Symbol*, bool>> out;
        if (const Symbol* root = root_of(object)) {
            for (const ViewBorrow& v : frame_.views) {
                if (v.holder == root) out.push_back({v.root, v.exclusive});
            }
            return out;
        }
        return borrows_of(object);
    }

    // The roots a reference local borrows when its value comes from a call on a temporary:
    // `list.get(0).expect("first")` borrows `list` as `list.get(0)` does.
    std::vector<std::pair<const Symbol*, bool>> reference_sources(const Expr& e) {
        if (e.kind != ExprKind::call) return {};
        const auto& c = e.as<CallExpr>();
        if (c.callee->kind != ExprKind::member) return {};
        const auto& me = c.callee->as<MemberExpr>();
        if (me.symbol) return {};
        return passed_on(*me.object);
    }

    // What a temporary borrows, whose field is read: `lib.value<T>(n).expect(n).name`. A reference
    // result borrows the receiver of the method that returned it.
    std::vector<std::pair<const Symbol*, bool>> temporary_sources(const Expr& object) {
        if (!object.type || !object.type->is(Kind::reference)) return borrows_of(object);
        if (object.kind != ExprKind::call) return {};
        if (std::vector<std::pair<const Symbol*, bool>> from = reference_sources(object); !from.empty()) return from;
        const auto& c = object.as<CallExpr>();
        if (c.callee->kind != ExprKind::member) return {};
        const auto&         me = c.callee->as<MemberExpr>();
        const FunctionDecl* fn = me.symbol ? me.symbol->function() : nullptr;
        if (!fn || fn->is_static) return {};
        if (const Symbol* root = root_of(*me.object)) {
            std::vector<std::pair<const Symbol*, bool>> out{{root, fn->is_mut}};
            for (const ViewBorrow& v : frame_.views) {
                if (v.holder == root) out.push_back({v.root, v.exclusive});
            }
            return out;
        }
        return borrows_of(*me.object);
    }

    // Whether `holder` borrows until its scope ends: its destructor may use what it borrows. A reference
    // destroys nothing. A loop's variable borrows for the whole loop, which reads the container again
    // for each element.
    bool held_to_scope_end(const Symbol* holder) {
        if (loop_holders_.contains(holder)) return true;
        return !(holder->type && holder->type->is(Kind::reference)) && destroys_borrowed(types::strip_ref(holder->type));
    }

    // Whether destroying a value of view type `t` may use what it borrows: its written destructor may, and
    // those of its fields that borrow. A string next to a reference in a struct is no reason.
    bool destroys_borrowed(const Type* t, int depth = 0) {
        if (!t || depth > 20 || !drops(t)) return false;
        const Symbol* s = t->is(Kind::user) ? t->symbol : nullptr;
        if (!s || s->template_of || (s->kind != SymbolKind::struct_ && s->kind != SymbolKind::class_) || s->base_class()) return true;
        for (const Symbol* m : s->member_order) {
            if (m->kind == SymbolKind::method && m->function() && m->function()->is_destructor) return true;
            if (m->kind != SymbolKind::field || m->is_static) continue;
            const Type* ft = lower(*m->decl->as<VariableDecl>().type, m);
            if (ft && !ft->is(Kind::reference) && is_view(ft) && destroys_borrowed(ft, depth + 1)) return true;
        }
        return false;
    }

    // The field of `root` that `value` comes from: `bodies` for `this.bodies.get_mut(e).expect("a body")`; empty
    // when it isn't known (an argument, a local that holds a view).
    std::vector<std::string> made_from(const Expr& value, const Symbol* root) {
        const Expr* at = &value;
        while (true) {
            if (at->kind == ExprKind::unary && (at->as<UnaryExpr>().op == UnaryOp::move || at->as<UnaryExpr>().op == UnaryOp::mut_marker)) {
                at = at->as<UnaryExpr>().operand.get();
            } else if (at->kind == ExprKind::cast) {
                at = at->as<CastExpr>().operand.get();
            } else if (at->kind == ExprKind::call && at->as<CallExpr>().callee->kind == ExprKind::member) {
                for (const ExprPtr& a : at->as<CallExpr>().args) {
                    if (root_of(*a) == root && a->type && (is_view(a->type) || copy_kind(a->type) != Copy::yes)) return {};   // it may come from there
                }
                at = at->as<CallExpr>().callee->as<MemberExpr>().object.get();
            } else {
                break;
            }
        }
        std::vector<std::string> path;
        bool                     ended = false;
        if (root_of(*at) == root) field_path(*at, path, ended);
        return path;
    }

    // `holder` (declared at `at`) now borrows what `value` borrows.
    void hold(const Symbol* holder, const Expr& value, Span at) {
        if (!holder) return;
        int depth = holder_depth_.contains(holder) ? holder_depth_[holder] : frame_.depth;
        bool to_end = held_to_scope_end(holder);
        // A view of a field borrows that field only: `t.position.as_mut_span()` leaves `t.velocity` free.
        const Expr* made = &value;
        while (made->kind == ExprKind::unary && (made->as<UnaryExpr>().op == UnaryOp::move || made->as<UnaryExpr>().op == UnaryOp::mut_marker)) {
            made = made->as<UnaryExpr>().operand.get();
        }
        for (auto [root, exclusive] : borrows_of(value)) {
            if (root == holder || is_singleton(root)) continue;   // a singleton's fields: hold_singletons
            bool known = std::any_of(frame_.views.begin(), frame_.views.end(), [&](const ViewBorrow& v) {
                return v.holder == holder && v.root == root && v.at.begin == at.begin;
            });
            if (!known) {
                frame_.views.push_back(ViewBorrow{holder, root, exclusive, at, to_end, depth, made_from(*made, root)});
            }
            // Through a reference (`T& m = list[0]; auto l = m.view();`): what that one borrows, too
            std::vector<Borrow> through;
            for (const Borrow& b : frame_.borrows) {
                if (b.ref == root && !is_singleton(b.root)) through.push_back(b);
            }
            for (Borrow& b : through) frame_.views.push_back(ViewBorrow{holder, b.root, exclusive && b.exclusive, at, to_end, depth, std::move(b.path)});
        }
        hold_parts(holder, value, at);
    }

    // The references given to a view as it is made: the fields of `context{ .world = w, .events = r }`, the payload
    // of `std::some(list[0])` where a reference is wanted, a tuple's elements.
    void hold_parts(const Symbol* holder, const Expr& value, Span at) {
        auto part = [&](const Expr& given, const Type* wanted) {
            if (!wanted) return;
            if (wanted->is(Kind::reference)) hold_place(holder, given, wanted->is_mut, at);
            else if (is_view(wanted)) {
                hold(holder, given, at);
                if (has_singletons_) hold_singletons(holder, given, at);   // `.name = state.name.as_str()`
            }
        };
        const Type* t = types::strip_ref(value.type);
        switch (value.kind) {
        case ExprKind::unary:
            if (value.as<UnaryExpr>().op == UnaryOp::move) hold_parts(holder, *value.as<UnaryExpr>().operand, at);
            return;
        case ExprKind::struct_literal:
            if (!t || !t->is(Kind::user)) return;
            for (const FieldInit& f : value.as<StructLiteralExpr>().fields) {
                auto it = t->symbol->members.find(f.name);
                if (it != t->symbol->members.end()) part(*f.value, lower(*it->second.front()->decl->as<VariableDecl>().type, it->second.front()));
            }
            return;
        case ExprKind::tuple:
            if (!t || !t->is(Kind::tuple)) return;
            for (std::size_t i = 0; i < value.as<TupleExpr>().elements.size() && i < t->args.size(); ++i) part(*value.as<TupleExpr>().elements[i], t->args[i]);
            return;
        case ExprKind::call: {   // `std::some(place)`, `std::ok(place)`
            const auto& c = value.as<CallExpr>();
            if (c.args.size() != 1 || c.callee->kind != ExprKind::path || !t || !t->is(Kind::user) || t->symbol->kind != SymbolKind::enum_) return;
            const auto& segments = c.callee->as<PathExpr>().path.segments;
            for (const Symbol* a : t->symbol->member_order) {
                if (!segments.empty() && a->name == segments.back().name && a->alternative && a->alternative->payload) {
                    part(*c.args[0], lower(*a->alternative->payload, a));
                }
            }
            return;
        }
        default: return;
        }
    }

    // `holder` keeps a reference to `place`.
    void hold_place(const Symbol* holder, const Expr& place, bool exclusive, Span at) {
        int  depth  = holder_depth_.contains(holder) ? holder_depth_[holder] : frame_.depth;
        bool to_end = held_to_scope_end(holder);
        auto add    = [&](const Symbol* root, bool mut, std::vector<std::string> path) {
            if (root != holder) frame_.views.push_back(ViewBorrow{holder, root, mut, at, to_end, depth, std::move(path)});
        };
        if (const Symbol* root = root_of(place)) {
            std::vector<std::string> path;
            bool                     ended = false;
            field_path(place, path, ended);
            add(root, exclusive, std::move(path));
            std::vector<ViewBorrow> held;   // through a reference or a view: what that one borrows, too
            for (const Borrow& b : frame_.borrows) {
                if (b.ref == root) held.push_back(ViewBorrow{holder, b.root, exclusive && b.exclusive, at, to_end, depth, b.path});
            }
            for (const ViewBorrow& v : frame_.views) {
                if (v.holder == root) held.push_back(ViewBorrow{holder, v.root, exclusive && v.exclusive, at, to_end, depth, v.path});
            }
            frame_.views.insert(frame_.views.end(), held.begin(), held.end());
        } else if (std::optional<Effect> p = singleton_place(place)) {
            add(p->root, exclusive || p->write, p->path);
        } else {
            for (const auto& [from, mut] : temporary_sources(place)) add(from, exclusive && mut, made_from(place, from));
        }
    }

    // Whether using `place` (a member or index expression, or the whole variable when null) touches
    // what `v` borrows.
    bool reaches_view(const ViewBorrow& v, const Expr* place) {
        if (!place || v.path.empty()) return true;
        std::vector<std::string> path;
        bool                     ended = false;
        field_path(*place, path, ended);
        return overlaps(path, v.path);
    }

    bool view_active(const ViewBorrow& v, Span span) {
        if (span.begin <= v.at.end) return false;
        if (frame_.state.moved.count(v.holder)) return false;   // joined, consumed or moved away
        if (v.to_scope_end) return true;
        auto it = frame_.live_end.find(v.holder);
        return it != frame_.live_end.end() && std::max(span.begin, evaluated_to_) < it->second;
    }

    void view_conflict(const ViewBorrow& v, Span span, std::string_view action) {
        if (silent_ != 0 || !reported_.insert({v.root, span.begin}).second) return;
        std::string what = v.root->name;
        for (const std::string& part : v.path) {
            if (part == "[]") break;
            what += "." + part;
        }
        Diagnostic& d = v.exclusive
            ? error(DiagCode::E5023, span,
                    std::format("'{}' is already borrowed mutably by '{}'", what, v.holder->name), "borrowed mutably")
            : error(DiagCode::E5022, span,
                    std::format("cannot {} '{}' while '{}' borrows it", action, what, v.holder->name), "still borrowed");
        std::string holder_type = v.holder->type ? types::to_string(types::strip_ref(v.holder->type)) : std::string();
        bool        joins       = holder_type.find("thread") != std::string::npos || holder_type.find("task") != std::string::npos;
        note(d, loop_holders_.contains(v.holder) ? std::format("the borrow lasts until the loop over '{}' ends", what)
                : !v.to_scope_end ? std::format("the borrow lasts until the last use of '{}'", v.holder->name)
                : joins         ? std::format("the borrow lasts until '{}' is joined, consumed or destroyed", v.holder->name)
                                : std::format("the borrow lasts until '{}' is destroyed or moved: put it in a block of its own", v.holder->name),
             v.at);
        if (v.exclusive) {
            const Type* held = v.holder->type ? types::strip_ref(v.holder->type) : nullptr;
            std::string held_name = held ? types::to_string(held) : std::string();
            if (held_name.find("thread") != std::string::npos) {
                note(d, "a 'mut &' borrow is the only way to reach the value while it lasts; to share a counter between threads "
                        "use a std::atomic or a std::mutex (spec 27)");
            } else {
                note(d, std::format("a 'mut &' borrow is the only way to reach the value while it lasts: read what you need "
                                    "from '{}' before '{}' is made, or put '{}' in a block of its own",
                                    v.root->name, v.holder->name, v.holder->name));
            }
        }
    }

    void walk_stmt(Stmt& s) {
        switch (s.kind) {
        case StmtKind::check: {
            Check& c = s.as<CheckStmt>().check;
            if (c.run_active && c.condition) {
                walk(*c.condition);
                walk(*c.message);
            }
            return;
        }
        case StmtKind::variable: {
            auto& v = s.as<VariableStmt>();
            if (v.init) {
                walk(*v.init);
                consume(*v.init, v.symbol ? v.symbol->type : nullptr);
            }
            if (v.symbol) {
                frame_.state.moved.erase(v.symbol);
                const Type* t = v.symbol->type;
                holder_depth_[v.symbol] = frame_.depth;
                if (v.init && must_consume(t)) frame_.state.must_alive[v.symbol] = v.span;
                if (t && !t->is(Kind::reference) && is_view(t) && v.init) hold(v.symbol, *v.init, v.span);
                if (t && !t->is(Kind::reference) && v.init && has_singletons_) hold_singletons(v.symbol, *v.init, v.span);
                if (t && t->is(Kind::reference) && v.init) {
                    if (const Symbol* root = root_of(*v.init); root) {
                        borrow_place(v.symbol, *v.init, root, v.span, t->is_mut);
                    } else if (std::optional<Effect> place = singleton_place(*v.init)) {   // `mut renderer& r = renderer();`
                        frame_.borrows.push_back(Borrow{v.symbol, place->root, v.span, frame_.live_end[v.symbol], place->path, t->is_mut});
                    } else if (!root) {
                        for (const auto& source : reference_sources(*v.init)) {
                            frame_.borrows.push_back(Borrow{v.symbol, source.first, v.span, frame_.live_end[v.symbol], made_from(*v.init, source.first)});
                        }
                    }
                }
            }
            return;
        }
        case StmtKind::assign: {
            auto& a = s.as<AssignStmt>();
            walk(*a.value);
            const Symbol* target_local = local_of(*a.target);
            evaluated_to_ = a.value->span.end;
            if (a.op == TokenKind::eq && target_local) {
                mutation(target_local, a.target->span, "assign to");
                if (frame_.state.must_alive.count(target_local)) {
                    must_consume_error(target_local, a.target->span, "is overwritten while it still holds a value");
                }
                frame_.state.moved.erase(target_local);   // a moved-from variable is alive again
                if (must_consume(target_local->type)) frame_.state.must_alive[target_local] = a.target->span;
            } else {
                walk(*a.target);
                mutation(root_of(*a.target), a.target->span, "change", a.target.get());
                if (a.op == TokenKind::eq && must_consume(types::strip_ref(a.target->type)) && silent_ == 0) {
                    note(error(DiagCode::E5031, a.target->span,
                               std::format("assigning here destroys the {} this place holds", quoted(types::strip_ref(a.target->type))),
                               "the old value isn't consumed"),
                         "take the old value out first and consume it: 'consume(std::replace(mut place, new_value));'");
                }
            }
            evaluated_to_ = 0;
            if (a.op == TokenKind::eq) consume(*a.value, a.target->type);
            return;
        }
        case StmtKind::discard:
            walk(*s.as<DiscardStmt>().value);
            discarded(*s.as<DiscardStmt>().value);
            return;
        case StmtKind::expression:
            walk(*s.as<ExprStmt>().expr);
            discarded(*s.as<ExprStmt>().expr);
            return;
        case StmtKind::destructure: {   // consumes the tuple: its elements move into the new variables
            auto& d = s.as<DestructureStmt>();
            walk(*d.init);
            if (!d.by_reference) consume(*d.init, d.init->type);   // a loop's names for a container's element refer into it
            for (DestructureBinding& b : d.bindings) {
                if (!b.symbol) continue;
                frame_.state.moved.erase(b.symbol);
                holder_depth_[b.symbol] = frame_.depth;
                if (b.symbol->type && is_view(b.symbol->type)) hold(b.symbol, *d.init, d.span);
            }
            return;
        }
        }
    }

    void walk(Expr& e) {
        switch (e.kind) {
        case ExprKind::path:
            if (const Symbol* s = local_of(e)) use(s, e.span);
            if (const Symbol* s = e.as<PathExpr>().symbol; is_singleton(s)) singleton_read(s, e.span);
            return;
        case ExprKind::unary: {
            auto& u = e.as<UnaryExpr>();
            walk(*u.operand);
            if (u.op == UnaryOp::move) {
                if (const Symbol* s = local_of(*u.operand); s && s->borrows_match && u.operand->kind == ExprKind::path &&
                                                             copy_kind(types::strip_ref(u.operand->type)) == Copy::no) {
                    Diagnostic& d = error(DiagCode::E3032, e.span,
                                          std::format("'{}' names a part of the matched value, which is borrowed: it can't be moved", s->name),
                                          "borrowed");
                    note(d, "a match on a variable or a field borrows it; match a temporary or 'move x' to take its parts");
                    note(d, "or take the value out first ('std::take(mut x.field)'), or use '.clone()'");
                    return;
                }
                if (const Symbol* s = local_of(*u.operand)) {
                    mutation(s, e.span, "move");
                    if (frame_.state.reachable) {
                        frame_.state.moved[s] = e.span;
                        frame_.state.must_alive.erase(s);
                    }
                }
            } else if (u.op == UnaryOp::address_of_mut) {
                mutation(root_of(*u.operand), e.span, "take a mutable pointer to");
            }
            return;
        }
        case ExprKind::call:
            if (e.as<CallExpr>().wrapped) {   // the wrapped function body: its returns end only the body
                State saved = frame_.state;
                walk_block(*e.as<CallExpr>().wrapped);
                frame_.state = saved;
                return;
            }
            walk_call(e.as<CallExpr>());
            return;
        case ExprKind::try_: {
            Expr& operand = *e.as<TryExpr>().operand;
            walk(operand);
            consume(operand, nullptr);   // `r?` takes the value out of `r` (spec 11)
            return;
        }
        case ExprKind::cast: {
            auto& c = e.as<CastExpr>();
            walk(*c.operand);
            if (casts_to_mut(c)) mutation(root_of(*c.operand), c.operand->span, "cast to a mutable reference", c.operand.get());
            if (c.variant.empty()) consume(*c.operand, nullptr);   // `cast<meters>(x)`, `cast<path>(move p)` take the value (spec 34)
            return;
        }
        case ExprKind::struct_literal: {
            auto&       sl = e.as<StructLiteralExpr>();
            const Type* t  = types::strip_ref(e.type);
            for (FieldInit& f : sl.fields) {
                walk(*f.value);
                const Type* ft = nullptr;
                if (t && t->is(Kind::user)) {
                    if (auto it = t->symbol->members.find(f.name); it != t->symbol->members.end()) {
                        ft = lower(*it->second.front()->decl->as<VariableDecl>().type, it->second.front());
                    }
                }
                // A field of a type not known here (`holder<C>` in a template's own body): a reference
                // given to it may be bound to a reference field, so it isn't taken as a copy. The
                // instances are checked with the field types known.
                if (!ft && f.value->type && f.value->type->is(Kind::reference)) continue;
                consume(*f.value, ft);
            }
            return;
        }
        case ExprKind::tuple: {
            auto&       te = e.as<TupleExpr>();
            const Type* t  = types::strip_ref(e.type);
            for (std::size_t i = 0; i < te.elements.size(); ++i) {
                walk(*te.elements[i]);
                consume(*te.elements[i], t && t->is(Kind::tuple) && i < t->args.size() ? t->args[i] : nullptr);
            }
            return;
        }
        case ExprKind::list: {
            auto&       le = e.as<ListExpr>();
            const Type* lt = types::strip_ref(e.type);
            const Type* el = nullptr;   // the element type: std::span<T>, std::array<T, N>, std::raw::array<T, N>
            if (lt && lt->is(Kind::array)) el = lt->inner;
            else if (lt && lt->is(Kind::user) && !lt->symbol->template_args.empty()) el = lt->symbol->template_args[0];
            for (ExprPtr& x : le.elements) {
                walk(*x);
                consume(*x, el ? el : x->type);
            }
            return;
        }
        case ExprKind::lambda: walk_lambda(e.as<LambdaExpr>()); return;
        case ExprKind::if_: {
            auto& i = e.as<IfExpr>();
            if (i.is_compile_time && i.taken >= 0) {
                if (i.taken == 0) walk_block(*i.then_block);
                if (i.taken == 1) walk(*i.else_branch);
                return;
            }
            walk(*i.condition);
            State before = frame_.state;
            walk_block(*i.then_block);
            State then_state = frame_.state;
            frame_.state     = before;
            if (i.else_branch) walk(*i.else_branch);
            frame_.state = merge(then_state, frame_.state);
            return;
        }
        case ExprKind::match: {
            auto& m = e.as<MatchExpr>();
            walk(*m.scrutinee);
            // Bindings of a match on a place are references into it: a returned binding borrows the place.
            if (root_of(*m.scrutinee)) {
                for (MatchArm& arm : m.arms) note_place_bindings(*arm.pattern, *m.scrutinee);
            }
            State before = frame_.state;
            State after  = State::unreachable();
            for (MatchArm& arm : m.arms) {
                frame_.state = before;
                forget_bindings(*arm.pattern);   // fresh bindings in every arm (and iteration)
                std::size_t borrows = frame_.borrows.size();
                borrow_bindings(*arm.pattern, *m.scrutinee);
                if (arm.guard) walk(*arm.guard);
                walk(*arm.body);
                frame_.borrows.resize(borrows);
                std::erase_if(frame_.views, [&](const ViewBorrow& v) { return v.depth > frame_.depth; });
                after = merge(after, frame_.state);
            }
            if (!m.arms.empty()) frame_.state = after;
            return;
        }
        case ExprKind::block: walk_block(e.as<BlockExpr>()); return;
        case ExprKind::while_: {
            auto& w = e.as<WhileExpr>();
            bool  forever = w.condition->kind == ExprKind::bool_literal && w.condition->as<LiteralExpr>().bool_value;
            walk_loop(w.condition.get(), *w.body, nullptr, nullptr, false, e.span, "", forever);
            return;
        }
        case ExprKind::for_: {
            auto& f = e.as<ForExpr>();
            if (f.unrolled) {   // the copies run one after the other; break/continue leave a copy
                frame_.loops.push_back(LoopContext{});
                frame_.loops.back().depth = frame_.depth;
                for (BlockPtr& copy : f.copies) {
                    walk_block(*copy);
                    frame_.state                    = merge(frame_.state, frame_.loops.back().continues);
                    frame_.loops.back().continues   = State::unreachable();
                }
                State breaks = frame_.loops.back().breaks;
                frame_.loops.pop_back();
                frame_.state = merge(frame_.state, breaks);
                return;
            }
            walk(*f.iterable);
            if (f.symbol && f.symbol->type && is_view(f.symbol->type)) {   // `for (std::span<mut T> part : list.as_mut_span().chunks(n))`
                holder_depth_[f.symbol] = frame_.depth;
                loop_holders_.insert(f.symbol);
                hold(f.symbol, *f.iterable, f.iterable->span);
            }
            const Symbol* borrowed = nullptr;
            bool          by_ref   = f.symbol && f.symbol->type ? f.symbol->type->is(Kind::reference)   // `auto` too
                                                                  : f.type->kind == TypeKind::reference;
            if (by_ref) borrowed = root_of(*f.iterable);
            if (f.drain_symbol && (by_ref || !f.symbol || !f.symbol->type || copy_kind(f.symbol->type) != Copy::no)) {
                f.drain_symbol = nullptr;   // copies of the elements are enough
                f.next_symbol  = nullptr;
            }
            if (!by_ref && f.len_symbol && !f.drain_symbol && f.symbol && f.symbol->type && copy_kind(f.symbol->type) == Copy::no && silent_ == 0) {
                note(error(DiagCode::E5001, f.type->span,
                           std::format("the elements of a container are {}, which isn't a copy type: they can't be taken by value",
                                       quoted(f.symbol->type)),
                           "would copy each element"),
                     std::format("write '{}&' (or 'mut {}&'), or take them out with a stream that hands out values: 'list.drain()'",
                                 types::to_string(f.symbol->type), types::to_string(f.symbol->type)));
            }
            bool is_mut = by_ref && f.symbol && f.symbol->type ? f.symbol->type->is_mut : by_ref && f.type->as<ReferenceType>().is_mut;
            Path path;
            if (borrowed) {   // `for (f32& v : w.b)` borrows w.b, not w.a (spec 34)
                bool ended = false;
                field_path(*f.iterable, path, ended);
            }
            walk_loop(nullptr, *f.body, f.symbol, borrowed, is_mut, e.span, f.name, false, std::move(path));
            if (f.symbol) {   // the loop variable is gone after the loop, and so is what it borrowed
                std::erase_if(frame_.views, [&](const ViewBorrow& v) { return v.holder == f.symbol; });
            }
            return;
        }
        case ExprKind::return_: {
            auto& r = e.as<ReturnExpr>();
            if (r.value) {
                walk(*r.value);
                if (const Symbol* l = local_of(*r.value)) frame_.state.must_alive.erase(l);   // `return x;` moves x
                if (!frame_.returns_view) consume(*r.value, nullptr, /*is_return=*/true);   // a reference is not a copy
                if (frame_.returns_view) check_returned_reference(*r.value);
            }
            if (frame_.state.reachable) {
                for (const auto& [l, at] : frame_.state.must_alive) must_consume_error(l, e.span, "isn't consumed before this return");
            }
            frame_.state = State::unreachable();
            return;
        }
        case ExprKind::yield_: {   // the value leaves, to whoever called next() (functions/generators.md)
            auto& y = e.as<YieldExpr>();
            walk(*y.value);
            if (const Symbol* l = local_of(*y.value)) frame_.state.must_alive.erase(l);
            consume(*y.value, nullptr, /*is_return=*/false);
            return;
        }
        case ExprKind::break_:
            leave_loop_body(e.span);
            if (!frame_.loops.empty()) frame_.loops.back().breaks = merge(frame_.loops.back().breaks, frame_.state);
            frame_.state = State::unreachable();
            return;
        case ExprKind::continue_:
            leave_loop_body(e.span);
            if (!frame_.loops.empty()) frame_.loops.back().continues = merge(frame_.loops.back().continues, frame_.state);
            frame_.state = State::unreachable();
            return;
        case ExprKind::member:
        case ExprKind::index: {   // `w.a`, `w.a[i]`: the place used, for loops that borrow another field (spec 34)
            const Expr* saved = place_;
            if (!place_) place_ = &e;
            for_each_child(e, [&](Expr& c) { walk(c); });
            place_ = saved;
            return;
        }
        default: {
            const Expr* saved = std::exchange(place_, nullptr);   // arguments, operands: places of their own
            for_each_child(e, [&](Expr& c) { walk(c); });
            place_ = saved;
            return;
        }
        }
    }

    const Expr* place_ = nullptr;   // the member or index expression whose root is being walked

    // Whether `place` (null: the whole variable) can reach what the loop `l` borrows.
    bool reaches_loop(const LoopContext& l, const Expr* place) {
        if (!place || l.path.empty()) return true;
        std::vector<std::string> path;
        bool                     ended = false;
        field_path(*place, path, ended);
        return overlaps(path, l.path);
    }

    void note_place_bindings(const Pattern& p, const Expr& place) {
        switch (p.kind) {
        case PatternKind::binding:
            if (p.as<BindingPattern>().symbol) binding_places_[p.as<BindingPattern>().symbol] = &place;
            return;
        case PatternKind::enum_alternative:
            if (p.as<EnumPattern>().payload) note_place_bindings(*p.as<EnumPattern>().payload, place);
            return;
        case PatternKind::struct_:
            for (const FieldPattern& f : p.as<StructPattern>().fields) note_place_bindings(*f.pattern, place);
            return;
        default: return;
        }
    }

    // `ref`, declared at `at`, refers to `place`, rooted in `root`. A reference to a field borrows that
    // field only: `mut T& r = st.items[0];` leaves `st.count` free (spec 34). When `root` is itself a
    // reference or a view, `ref` also borrows what that one borrows, and may outlive its last use.
    void borrow_place(const Symbol* ref, const Expr& place, const Symbol* root, Span at, bool exclusive) {
        std::uint32_t live_end = frame_.live_end[ref];
        Borrow        direct{ref, root, at, live_end};
        bool          ended = false;
        field_path(place, direct.path, ended);
        direct.exclusive = exclusive;
        std::vector<Borrow> all{std::move(direct)};
        for (const Borrow& b : frame_.borrows) {
            if (b.ref == root) all.push_back(Borrow{ref, b.root, at, live_end, b.path, exclusive && b.exclusive});
        }
        for (const ViewBorrow& v : frame_.views) {
            if (v.holder == root) all.push_back(Borrow{ref, v.root, at, live_end, v.path, exclusive && v.exclusive});
        }
        for (Borrow& b : all) frame_.borrows.push_back(std::move(b));
    }

    // A binding of `match (scrutinee)` refers into the matched value while the arm runs, as a named
    // reference would: the place stays borrowed until the binding's last use. A copy type matched
    // without `mut` is copied out and borrows nothing. A binding that is itself a reference or a view
    // (`match (map.get_mut(k)) { std::some(v) => ... }`) borrows what the matched value borrows.
    void borrow_bindings(const Pattern& p, const Expr& scrutinee) {
        switch (p.kind) {
        case PatternKind::binding: {
            const Symbol* b = p.as<BindingPattern>().symbol;
            if (!b || !b->type) return;
            bool copied = copy_kind(b->type) == Copy::yes;
            if (b->type->is(Kind::reference) || is_view(b->type)) {
                holder_depth_[b] = frame_.depth + 1;
                hold(b, scrutinee, p.span);
                if (has_singletons_ && !root_of(scrutinee)) {
                    if (std::optional<Effect> place = singleton_place(scrutinee)) {
                        frame_.borrows.push_back(Borrow{b, place->root, p.span, frame_.live_end[b], place->path, place->write});
                    }
                }
                if (b->type->is(Kind::reference)) return;
            }
            const Symbol* root   = root_of(scrutinee);
            bool          is_mut = scrutinee.kind == ExprKind::unary && scrutinee.as<UnaryExpr>().op == UnaryOp::mut_marker;
            if (scrutinee.kind == ExprKind::unary && !is_mut) return;   // `move x`: the parts are the arm's own
            if (!root || (!is_mut && copied)) return;
            borrow_place(b, scrutinee, root, p.span, is_mut);
            return;
        }
        case PatternKind::enum_alternative:
            if (p.as<EnumPattern>().payload) borrow_bindings(*p.as<EnumPattern>().payload, scrutinee);
            return;
        case PatternKind::struct_:
            for (const FieldPattern& f : p.as<StructPattern>().fields) borrow_bindings(*f.pattern, scrutinee);
            return;
        default: return;
        }
    }

    void forget_bindings(const Pattern& p) {
        switch (p.kind) {
        case PatternKind::binding:
            if (p.as<BindingPattern>().symbol) frame_.state.moved.erase(p.as<BindingPattern>().symbol);
            return;
        case PatternKind::enum_alternative:
            if (p.as<EnumPattern>().payload) forget_bindings(*p.as<EnumPattern>().payload);
            return;
        case PatternKind::struct_:
            for (const FieldPattern& f : p.as<StructPattern>().fields) forget_bindings(*f.pattern);
            return;
        default: return;
        }
    }

    // A stream's element of a @std::must_consume type: each must be consumed by the end of its pass.
    void own_loop_value(const Symbol* loop_var, Span span) {
        if (!loop_var || !loop_var->type || !must_consume(loop_var->type)) return;
        holder_depth_[loop_var]               = frame_.depth + 1;
        frame_.state.must_alive[loop_var]     = loop_var->span.end > 0 ? loop_var->span : span;
    }

    void walk_loop(Expr* cond, BlockExpr& body, const Symbol* loop_var, const Symbol* borrowed, bool borrow_mut,
                   Span span, std::string var, bool forever, Path path = {}) {
        State pre   = frame_.state;
        State entry = pre;
        // Find the state at the loop head by iterating to a fixpoint without reporting,
        // then walk once more reporting errors.
        for (int pass = 0; pass < 4; ++pass) {
            ++silent_;
            LoopContext ctx;
            ctx.depth = frame_.depth;
            frame_.loops.push_back(ctx);
            frame_.state = entry;
            if (loop_var) frame_.state.moved.erase(loop_var);
            if (cond) walk(*cond);
            own_loop_value(loop_var, span);
            walk_block(body);
            State end = merge(frame_.state, frame_.loops.back().continues);
            frame_.loops.pop_back();
            --silent_;
            State next = merge(pre, end);
            if (next == entry) break;
            entry = next;
        }
        LoopContext ctx;
        ctx.depth      = frame_.depth;
        ctx.borrowed   = borrowed;
        ctx.borrow_mut = borrow_mut;
        ctx.path       = std::move(path);
        ctx.span       = span;
        ctx.var        = std::move(var);
        frame_.loops.push_back(ctx);
        frame_.state = entry;
        if (loop_var) frame_.state.moved.erase(loop_var);
        if (cond) walk(*cond);
        State on_exit = forever ? State::unreachable() : frame_.state;
        own_loop_value(loop_var, span);
        walk_block(body);
        State end    = merge(frame_.state, frame_.loops.back().continues);
        State breaks = frame_.loops.back().breaks;
        frame_.loops.pop_back();
        if (!cond && !forever) on_exit = merge(entry, end);   // for: leaves when the range is done
        frame_.state = merge(on_exit, breaks);
    }

    void walk_call(CallExpr& c) {
        if (has_singletons_) check_call_effects(c);
        Expr&         callee = *c.callee;
        const FunctionDecl* fn = nullptr;
        const Symbol*       owner_sym = nullptr;
        const Symbol* receiver = nullptr;
        bool          mut_receiver = false;
        const EnumAlternative* alt = nullptr;
        if (callee.kind == ExprKind::member) {
            auto& me = callee.as<MemberExpr>();
            walk(*me.object);
            if (me.symbol) fn = me.symbol->function();
            if (me.symbol && me.symbol->kind == SymbolKind::function) {   // `text.split(c)`: str_split(text, c)
                for (ExprPtr& a : c.args) walk(*a);
                return;
            }
            if (!me.symbol && types::is_mutating_library_method(types::strip_ref(me.object->type), me.name.segments.back().name)) {
                receiver     = root_of(*me.object);
                mut_receiver = true;
                mutation(receiver, me.object->span, std::format("call '{}' on", me.name.segments.back().name), me.object.get());
            }
            const FunctionDecl* own = fn && fn->is_mut ? own_method(me) : nullptr;
            const std::uint32_t outer_end = evaluated_to_;
            if (fn && fn->is_mut) evaluated_to_ = std::max(outer_end, copied_arguments_end(c, *fn, me.symbol));
            if (own) {   // `this.step()`: only the fields it changes
                receiver     = &this_root_;
                mut_receiver = true;
                check_own_call(*own, me.object->span.end > me.object->span.begin ? me.object->span : c.span);
            } else if (fn && fn->is_mut) {
                receiver     = root_of(*me.object);
                mut_receiver = true;
                mutation(receiver, me.object->span, std::format("call mut method '{}' on", fn->name), me.object.get());
                // A view passed to a mut method of a view (`running.push(handle)`) borrows as long
                // as that object is alive (spec 12).
                if (const Symbol* holder = local_of(*me.object); holder && is_view(types::strip_ref(holder->type))) {
                    for (ExprPtr& a : c.args) {
                        if (a->type && is_view(a->type)) hold(holder, *a, c.span);
                    }
                }
            }
            evaluated_to_ = outer_end;
            if (fn && fn->is_move) {   // a consuming method (spec 06, 27): the receiver is moved
                const Expr* o = me.object.get();
                if (o->kind == ExprKind::unary && o->as<UnaryExpr>().op == UnaryOp::move) o = o->as<UnaryExpr>().operand.get();
                if (const Symbol* l = local_of(*o)) {
                    mutation(l, me.object->span, std::format("call the consuming method '{}' on", fn->name));
                    for (ExprPtr& a : c.args) {
                        walk(*a);
                        consume(*a, nullptr);
                    }
                    if (frame_.state.reachable) {
                        frame_.state.moved[l] = me.name.span;
                        frame_.state.must_alive.erase(l);
                        consumed_by_[me.name.span.begin] = fn->name;
                    }
                    return;
                }
            }
            check_clone(c, me);
            if (!me.symbol && types::is_std_query_method(me.name.segments.back().name) &&
                types::is_std_builtin_method(me.object->type, me.name.segments.back().name)) {
                return;   // is_some and friends only look
            }
            if (!me.symbol && types::is_std_builtin_method(me.object->type, me.name.segments.back().name)) {
                consume(*me.object, nullptr);   // value_or, expect, or_error, map_error take the value (spec 11)
                for (ExprPtr& a : c.args) {
                    walk(*a);
                    consume(*a, nullptr);
                }
                return;
            }
        } else if (callee.kind == ExprKind::path) {
            if (ct::raw_intrinsic(c) == "write" && c.args.size() == 2) {   // the value moves into memory (spec 13)
                walk(*c.args[0]);
                walk(*c.args[1]);
                consume(*c.args[1], nullptr);
                return;
            }
            const Symbol* s = callee.as<PathExpr>().symbol;
            if (s && s->kind == SymbolKind::local) use(s, callee.span);
            if (s && (s->kind == SymbolKind::function || s->kind == SymbolKind::method)) fn = s->function(), owner_sym = s;
            if (s && s->kind == SymbolKind::alternative) alt = s->alternative, owner_sym = s;
        } else {
            walk(callee);
        }
        std::vector<bool> copied(c.args.size(), false);
        for (std::size_t i = 0; i < c.args.size(); ++i) {
            Expr& arg = *c.args[i];
            walk(arg);
            bool marked = arg.kind == ExprKind::unary && arg.as<UnaryExpr>().op == UnaryOp::mut_marker;
            if (marked) mutation(root_of(arg), arg.span, "pass as a mutable reference", &arg);
            const Type* param = nullptr;
            if (fn && i < fn->params.size() && (!fn->is_template || (owner_sym && owner_sym->template_of))) {
                param = lower(*fn->params[i].type, owner_sym);
            }
            if (alt && alt->payload) param = lower(*alt->payload, owner_sym);
            // std::println, std::format, std::panic (compiler built-ins) consume a std::format_args (spec 31).
            const Type* at = types::strip_ref(arg.type);
            if (!fn && !alt && at && at->is(Kind::external) && at->name == "std::format_args" && arg.kind == ExprKind::path) {
                param = at;
            }
            if (param && !marked) consume(arg, param);
            // A value parameter gets a copy made before the call starts (two-phase): reading a
            // place that a mutable reference of the same call also reaches is fine then, unless
            // the value itself holds references.
            if (param && !marked && !param->is(Kind::reference) && !is_view(param)) copied[i] = true;
        }
        check_aliasing(c, receiver, mut_receiver, copied);
    }

    // The fields from the root to a place (spec 34, disjoint borrows): `w.a.b` -> a, b. An index
    // ends the path with "[]": the elements of a container are one place (`xs[i]` and `xs[j]` may
    // be the same element), and so is everything inside them.
    void field_path(const Expr& e, std::vector<std::string>& out, bool& ended) {
        switch (e.kind) {
        case ExprKind::member: {
            const auto& me = e.as<MemberExpr>();
            field_path(*me.object, out, ended);
            if (!ended) out.push_back(me.name.segments.back().name);
            return;
        }
        case ExprKind::index:
            field_path(*e.as<IndexExpr>().object, out, ended);
            if (!ended) out.push_back("[]");
            ended = true;
            return;
        case ExprKind::unary: {
            UnaryOp op = e.as<UnaryExpr>().op;
            if (op == UnaryOp::move || op == UnaryOp::mut_marker) field_path(*e.as<UnaryExpr>().operand, out, ended);
            return;
        }
        default: return;
        }
    }

    // Two places of one root overlap unless their paths part ways at some field: `w.a` and
    // `w.b` are disjoint, `w` and `w.a` are not.
    static bool overlaps(const std::vector<std::string>& a, const std::vector<std::string>& b) {
        for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) {
            if (a[i] != b[i]) return false;
        }
        return true;
    }

    // One mutable reference at a time: `f(mut a, a)`, `f(mut a, mut a)`, `a.push(mut a)`. Different
    // fields of one value are different places: `f(mut w.positions, w.velocities)` (spec 34).
    void check_aliasing(CallExpr& c, const Symbol* receiver, bool mut_receiver, const std::vector<bool>& copied = {}) {
        struct Arg {
            const Symbol*            root;
            bool                     is_mut;
            Span                     span;
            std::vector<std::string> path;
            bool                     view_call = false;   // a view made for the call: `xs.as_span()`
            bool                     receiver  = false;
        };
        std::vector<Arg> args;
        if (receiver) {
            Arg r{receiver, mut_receiver, c.callee->span, {}};
            r.receiver = true;
            if (c.callee->kind == ExprKind::member) {
                bool ended = false;
                field_path(*c.callee->as<MemberExpr>().object, r.path, ended);
            }
            args.push_back(std::move(r));
        }
        for (std::size_t k = 0; k < c.args.size(); ++k) {
            ExprPtr& a = c.args[k];
            bool marked = a->kind == ExprKind::unary && a->as<UnaryExpr>().op == UnaryOp::mut_marker;
            if (k < copied.size() && copied[k]) continue;
            const Symbol* root = root_of(*a);
            if (a->kind == ExprKind::unary && a->as<UnaryExpr>().op == UnaryOp::move) root = nullptr;
            if (!root && a->kind == ExprKind::call) {
                // A view made for the call borrows its source for the call's duration:
                // `copy_into(xs.as_mut_span(), xs.as_span())` holds `xs` mutably and shared at once.
                // A view of a field borrows that field: `each(t.position.as_mut_span(), t.velocity.as_span())`.
                const Symbol*            receiver_root = nullptr;
                std::vector<std::string> receiver_path;
                if (const auto& vc = a->as<CallExpr>(); vc.callee->kind == ExprKind::member) {
                    const Expr& object = *vc.callee->as<MemberExpr>().object;
                    receiver_root      = root_of(object);
                    bool ended         = false;
                    field_path(object, receiver_path, ended);
                }
                for (auto [borrowed, exclusive] : borrows_of(*a)) {
                    Arg v{borrowed, exclusive, a->span, {}};
                    v.view_call = true;
                    if (borrowed == receiver_root) v.path = receiver_path;
                    args.push_back(std::move(v));
                }
                continue;
            }
            if (!root) continue;
            Arg  arg{root, marked, a->span, {}};
            bool ended = false;
            field_path(*a, arg.path, ended);
            args.push_back(std::move(arg));
        }
        for (std::size_t i = 0; i < args.size(); ++i) {
            for (std::size_t j = i + 1; j < args.size(); ++j) {
                if (args[i].root != args[j].root || !(args[i].is_mut || args[j].is_mut)) continue;
                if (!overlaps(args[i].path, args[j].path)) continue;
                // A view of the receiver passed to its own method (`g.add_sources(t, g.glob(...))`)
                // is not checked yet: only views passed next to each other are.
                if ((args[i].receiver && args[j].view_call) || (args[j].receiver && args[i].view_call)) continue;
                const Arg& m = args[i].is_mut ? args[i] : args[j];
                const Arg& o = args[i].is_mut ? args[j] : args[i];
                std::string name = args[i].root == &this_root_ ? "this" : args[i].root->name;
                const std::vector<std::string>& shorter = args[i].path.size() <= args[j].path.size() ? args[i].path : args[j].path;
                for (const std::string& part : shorter) {
                    if (part == "[]") break;
                    name += "." + part;
                }
                Diagnostic& d = error(DiagCode::E5020, o.span,
                                      std::format("'{}' is passed as a mutable reference and also as another argument", name),
                                      "second reference");
                note(d, "the mutable reference is here; while it exists it must be the only way to reach the value", m.span);
                return;
            }
        }
    }

    void check_clone(CallExpr& c, MemberExpr& me) {
        if (me.symbol || !c.args.empty() || me.name.segments.back().name != "clone") return;
        const Type* t = types::strip_ref(me.object->type);
        if (!t || !t->is(Kind::user)) return;
        std::string why = clone_blocker(t);
        if (why.empty()) return;
        Diagnostic& d = error(DiagCode::E5030, c.span, std::format("{} cannot be cloned", quoted(t)), "not cloneable");
        note(d, why);
    }

    void walk_lambda(LambdaExpr& l) {
        for (Capture& cap : l.captures) {
            if (cap.init) {
                walk(*cap.init);
                consume(*cap.init, nullptr);
                continue;
            }
            const Symbol* outer = cap.captured;
            if (!outer) continue;
            use(outer, cap.span);
            if (cap.kind == CaptureKind::move) {
                mutation(outer, cap.span, "move");
                if (frame_.state.reachable) {
                    frame_.state.moved[outer] = cap.span;
                    frame_.state.must_alive.erase(outer);
                }
            } else if (cap.kind == CaptureKind::copy && copy_kind(types::strip_ref(outer->type)) == Copy::no) {
                Diagnostic& d = error(DiagCode::E5001, cap.span,
                                      std::format("capturing '{}' by copy would copy a {}", outer->name,
                                                  quoted(types::strip_ref(outer->type))),
                                      "copy capture");
                note(d, std::format("capture it as '[move {0}]', '[&{0}]', or '[{0} = {0}.clone()]'", outer->name));
            } else if (cap.kind == CaptureKind::mut_ref) {
                mutation(outer, cap.span, "capture a mutable reference to");
            }
        }
        // The body is its own function: fresh moves, no enclosing loops.
        FunctionFrame saved  = std::move(frame_);
        frame_               = FunctionFrame{};
        frame_.name          = "lambda";
        frame_.live_end      = saved.live_end;
        walk_block(*l.body);
        frame_ = std::move(saved);
    }

    // A returned reference must point into `this` or into a reference parameter.
    void check_returned_reference(Expr& value) {
        if (value.kind == ExprKind::tuple) {   // `(mut this.a, this.b)` (spec 34): each element, and distinct places
            const Type* t = types::strip_ref(value.type);
            auto&       elements = value.as<TupleExpr>().elements;
            struct Ref {
                const Symbol*            root;
                bool                     is_mut;
                Span                     span;
                std::vector<std::string> path;
            };
            std::vector<Ref> refs;
            for (std::size_t i = 0; i < elements.size(); ++i) {
                Expr& el = *elements[i];
                if (!t || !t->is(Kind::tuple) || i >= t->args.size() || !(t->args[i]->is(Kind::reference) || is_view(t->args[i]))) continue;
                check_returned_reference(el);
                Ref r{root_of(el), t->args[i]->is(Kind::reference) && t->args[i]->is_mut, el.span, {}};
                bool ended = false;
                field_path(el, r.path, ended);
                if (r.root) refs.push_back(std::move(r));
            }
            for (std::size_t i = 0; i < refs.size(); ++i) {
                for (std::size_t j = i + 1; j < refs.size(); ++j) {
                    if (refs[i].root != refs[j].root || !(refs[i].is_mut || refs[j].is_mut) || !overlaps(refs[i].path, refs[j].path)) continue;
                    const Ref& m = refs[i].is_mut ? refs[i] : refs[j];
                    const Ref& o = refs[i].is_mut ? refs[j] : refs[i];
                    note(error(DiagCode::E5020, o.span, "the references of a returned tuple must be distinct fields",
                               "overlaps a mutable reference"),
                         "the mutable reference is here; while it exists it must be the only way to reach the value", m.span);
                    return;
                }
            }
            return;
        }
        if (value.kind == ExprKind::lambda) {   // what a returned lambda refers to must outlive the call
            for (Capture& c : value.as<LambdaExpr>().captures) {
                if ((c.kind != CaptureKind::ref && c.kind != CaptureKind::mut_ref) || !c.captured) continue;
                const Symbol* s = c.captured;
                if (s->is_reference || s->local_kind == LocalKind::ref_param) continue;
                note(error(DiagCode::E5013, c.span,
                           std::format("returns a lambda that refers to '{}', which is destroyed when '{}' returns", s->name, frame_.name),
                           "does not outlive the function"),
                     std::format("capture it by value ('[{0}]' or '[move {0}]') instead", s->name));
            }
            return;
        }
        if (value.kind == ExprKind::call && types::is_std_instance(types::strip_ref(value.type), "option")) {
            // `std::some(place)` as a `std::option<T&>` borrows the place (spec 20)
            auto&       c    = value.as<CallExpr>();
            const auto& args = types::strip_ref(value.type)->symbol->template_args;
            bool payload_ref = !args.empty() && args[0] && args[0]->is(Kind::reference);
            if (payload_ref && c.args.size() == 1 && c.callee->kind == ExprKind::path) {
                check_returned_reference(*c.args[0]);
                return;
            }
        }
        if (value.kind == ExprKind::call && value.type && is_view(value.type) && !value.type->is(Kind::reference)) {
            auto& c = value.as<CallExpr>();
            if (const Type* gt = types::strip_ref(value.type); gt->is(Kind::generator) && gt->symbol && gt->symbol->function()) {
                // a generator keeps what its reference parameters refer to
                const FunctionDecl* fn = gt->symbol->function();
                for (std::size_t i = 0; i < c.args.size() && i < fn->params.size(); ++i) {
                    const Type* pt = fn->params[i].symbol ? fn->params[i].symbol->type : nullptr;
                    if (pt && pt->is(Kind::reference)) check_returned_reference(*c.args[i]);
                }
            }
            if (c.callee->kind == ExprKind::member && !c.callee->as<MemberExpr>().arrow) {
                // `s.as_str()`, `text.trim()`: the view borrows the receiver, which must outlive the call.
                auto&               me = c.callee->as<MemberExpr>();
                const FunctionDecl* fn = me.symbol ? me.symbol->function() : nullptr;
                if (fn && !fn->is_static) {
                    Expr& object = *me.object;
                    const Type* ot = object.type ? types::strip_ref(object.type) : nullptr;
                    if (root_of(object) || (ot && is_view(ot)) || (object.type && object.type->is(Kind::reference))) {
                        check_returned_reference(object);
                    } else if (ot && !ot->is(Kind::static_str)) {
                        error(DiagCode::E5013, value.span, "returns a view of a temporary", "destroyed at the end of the statement");
                    }
                    return;
                }
            }
            if (c.callee->kind == ExprKind::path) {
                // `std::some(view)`, `make_view(x)`: the result borrows what its view arguments borrow.
                for (ExprPtr& a : c.args) {
                    if (a->type && is_view(a->type)) check_returned_reference(*a);
                }
                return;
            }
        }
        const Symbol* root = root_of(value);
        if (root == &this_root_ || is_singleton(root)) return;   // a singleton lives until after main
        if (!root) {
            if (value.kind == ExprKind::struct_literal) {
                // A new view value borrows what its fields borrow (spec 12); a reference to the
                // literal itself would dangle.
                if (value.type && is_view(value.type) && !value.type->is(Kind::reference)) {
                    const Type* t = types::strip_ref(value.type);
                    for (FieldInit& f : value.as<StructLiteralExpr>().fields) {
                        const Type* ft = nullptr;   // a reference field borrows its value's place
                        if (t && t->is(Kind::user)) {
                            if (auto it = t->symbol->members.find(f.name); it != t->symbol->members.end()) {
                                ft = lower(*it->second.front()->decl->as<VariableDecl>().type, it->second.front());
                            }
                        }
                        // A view field given an owning value (`.name = local_string`) borrows that value.
                        const Type* vt = f.value && f.value->type ? types::strip_ref(f.value->type) : nullptr;
                        bool static_text = vt && vt->is(Kind::static_str);   // lives forever
                        if (f.value && !static_text && (is_view(f.value->type) || (ft && (ft->is(Kind::reference) || is_view(ft))))) {
                            check_returned_reference(*f.value);
                        }
                    }
                    return;
                }
                error(DiagCode::E5013, value.span, "returns a reference to a temporary", "destroyed at the end of the statement");
            }
            return;
        }
        if (root->is_reference || is_view(root->type) || root->local_kind == LocalKind::ref_param) return;
        if (is_static_data(root)) return;   // a compile_time constant: stored in the program
        if (auto bound = binding_places_.find(root); bound != binding_places_.end()) {   // a binding into a matched place
            check_returned_reference(const_cast<Expr&>(*bound->second));
            return;
        }
        Diagnostic& d = error(DiagCode::E5013, value.span,
                              std::format("returns a reference into {} '{}', which is destroyed when '{}' returns",
                                          root->local_kind == LocalKind::value_param ? "by-value parameter" : "local",
                                          root->name, frame_.name),
                              "does not outlive the function");
        note(d, "return an owning value instead, or borrow from a reference parameter");
    }

    // --- values that must be consumed (@std::must_consume) -----------------------------------

    // std's own code is where held values end (containers, retire queues); its methods that would
    // destroy such values refuse them at compile time instead (`clear()` of a darray of them).
    bool must_consume(const Type* t) {
        if (!t || t->is(Kind::reference)) return false;
        if (module_ && module_->project == "std") return false;
        auto it = must_consume_memo_.find(t);
        if (it != must_consume_memo_.end()) return it->second;
        return must_consume_memo_[t] = sema::must_consume_type(tc_, t);
    }
    std::map<const Type*, bool> must_consume_memo_;

    void must_consume_error(const Symbol* local, Span span, std::string_view what) {
        if (silent_ != 0 || !reported_.insert({local, span.begin}).second) return;
        Diagnostic& d = error(DiagCode::E5031, span, std::format("'{}' {}", local->name, what), "not consumed");
        note(d, std::format("{} is @std::must_consume: move it into the function that ends it (a consuming method, or "
                            "the owner's release function)", quoted(types::strip_ref(local->type))),
             local->span);
    }

    // A value thrown away (an expression statement, `_ = ...`) is destroyed right there.
    void discarded(const Expr& value) {
        if (!must_consume(value.type) || value.kind == ExprKind::path || silent_ != 0) return;
        note(error(DiagCode::E5031, value.span, std::format("this {} is thrown away", quoted(value.type)), "not consumed"),
             "it is @std::must_consume: keep it in a variable or move it into the function that ends it");
    }

    // `break` / `continue`: the locals of the loop's body end.
    void leave_loop_body(Span span) {
        if (frame_.loops.empty() || !frame_.state.reachable) return;
        int depth = frame_.loops.back().depth;
        for (auto it = frame_.state.must_alive.begin(); it != frame_.state.must_alive.end();) {
            auto d = holder_depth_.find(it->first);
            if (d != holder_depth_.end() && d->second > depth) {
                must_consume_error(it->first, span, "isn't consumed before leaving the loop");
                it = frame_.state.must_alive.erase(it);   // it ends here
            } else {
                ++it;
            }
        }
    }

    // --- singletons ---------------------------------------------------------------------------
    // A singleton's fields are borrowed like a local's fields. What a function touches of them,
    // also through the functions and lambdas it calls, is worked out over the whole program, so
    // a call that writes a field someone holds is an error at the call, and so is work handed to
    // another thread that touches what this one holds (singletons).

    struct Effect {
        const Symbol*            root  = nullptr;   // the singleton
        std::vector<std::string> path;              // the fields from it ("[]" ends at an element)
        bool                     write = false;
        bool operator==(const Effect& o) const { return root == o.root && path == o.path && write == o.write; }
    };

    // What one function body (or lambda) touches: `direct` in its own code, `effects` also through
    // what it calls. `returns`: the singleton place a returned reference or view borrows.
    struct Summary {
        std::string                 name;
        std::vector<Effect>         direct;
        std::vector<Effect>         effects;
        std::vector<const void*>    callees;   // FunctionDecl or LambdaExpr
        std::vector<const Symbol*>  dispatched;   // interface and virtual methods: every implementation counts
        std::optional<Effect>       returns;
        std::vector<const void*>    returns_via;   // a function whose result this one returns
        // A view result made of several references (`context{ .sessions = state.sessions, .events = state.router }`):
        // each place it refers to. The caller's local holds all of them.
        std::vector<Effect>         returns_parts;
        std::vector<std::pair<const void*, bool>> parts_via;   // functions whose results are parts of this one's; held as `mut`
        std::vector<const void*>    writes_via;    // functions whose returned place this one changes (`list().push(x)`)
        std::vector<const types::Type*> indirect;  // callable types it calls values of (std::function, fn_ptr)
        std::vector<const Symbol*>  runs_kept;     // types whose kept callables it runs (@std::runs_kept)
        Span                        at;            // its body
        std::set<std::string>       open;          // what it may call that another binary may implement (open_calls)
    };

    std::map<const void*, Summary> summaries_;
    // The code that may run when a value of a callable type is called: every lambda and function
    // converted to that type anywhere in the program.
    std::map<const types::Type*, std::vector<const void*>> callable_sources_;
    // The callables handed to a type's `@std::kept` parameters, run by its `@std::runs_kept` methods.
    std::map<const Symbol*, std::vector<const void*>> kept_;
    std::set<const void*>                             lambda_keys_;   // the keys of callable_sources_ that are lambdas
    std::vector<const Symbol*>     all_types_;
    std::unordered_map<const Symbol*, std::vector<const Symbol*>> derived_;   // of all_types_, by base (implementations_of)
    bool                                                          derived_known_ = false;
    bool                           has_singletons_ = false;

    static bool is_singleton(const Symbol* s) {
        return s && s->kind == SymbolKind::global && s->decl && s->decl->kind == DeclKind::variable &&
               s->decl->as<VariableDecl>().storage == Storage::singleton_;
    }

    static const FunctionDecl* body_of(const Symbol* s) {
        if (!s) return nullptr;
        if (s->definition && s->definition->kind == DeclKind::function) return &s->definition->as<FunctionDecl>();
        return s->function();
    }

    static bool add_effect(std::vector<Effect>& to, const Effect& e) {
        if (std::find(to.begin(), to.end(), e) != to.end()) return false;
        to.push_back(e);
        return true;
    }

    static std::string place_text(const Effect& e) {
        std::string t = e.root->name;
        for (const std::string& part : e.path) {
            if (part == "[]") {
                t += "[...]";
                break;
            }
            t += "." + part;
        }
        return t;
    }

    // The singleton a place expression is rooted in: `plugins.services.renderer` -> plugins.
    const Symbol* singleton_root(const Expr& e) {
        switch (e.kind) {
        case ExprKind::path: return is_singleton(e.as<PathExpr>().symbol) ? e.as<PathExpr>().symbol : nullptr;
        case ExprKind::member: return e.as<MemberExpr>().arrow ? nullptr : singleton_root(*e.as<MemberExpr>().object);
        case ExprKind::index: return singleton_root(*e.as<IndexExpr>().object);
        case ExprKind::unary: {
            UnaryOp op = e.as<UnaryExpr>().op;
            return op == UnaryOp::move || op == UnaryOp::mut_marker ? singleton_root(*e.as<UnaryExpr>().operand) : nullptr;
        }
        default: return nullptr;
        }
    }

    // The singleton place a value borrows, when it is one: a place of it, a method's reference or
    // view into such a place, the result of a function that returns one, `.expect()` of those.
    std::optional<Effect> singleton_place(const Expr& e) {
        if (const Symbol* l = local_of(e)) {   // a binding of `match (mut state.window) { std::some(w) => ... }`
            auto bound = binding_places_.find(l);
            if (bound == binding_places_.end()) return std::nullopt;
            const Expr&           place = *bound->second;
            std::optional<Effect> p     = singleton_place(place);
            if (p) p->write = p->write || (place.kind == ExprKind::unary && place.as<UnaryExpr>().op == UnaryOp::mut_marker);
            return p;
        }
        if (const Symbol* root = singleton_root(e)) {
            Effect p{root, {}, e.type && e.type->is(Kind::reference) && e.type->is_mut};
            bool   ended = false;
            field_path(e, p.path, ended);
            return p;
        }
        if (e.kind == ExprKind::cast && e.as<CastExpr>().variant == "dynamic") {
            std::optional<Effect> p = singleton_place(*e.as<CastExpr>().operand);
            if (p) p->write = p->write || casts_to_mut(e.as<CastExpr>());
            return p;
        }
        // a field or an element of what a function returned: `sessions().list[0]` is in the place `sessions()` returned
        if (e.kind == ExprKind::member && !e.as<MemberExpr>().arrow) {
            std::optional<Effect> p = singleton_place(*e.as<MemberExpr>().object);
            if (p && (p->path.empty() || p->path.back() != "[]")) p->path.push_back(e.as<MemberExpr>().name.segments.back().name);
            return p;
        }
        if (e.kind == ExprKind::index) {
            std::optional<Effect> p = singleton_place(*e.as<IndexExpr>().object);
            if (p && (p->path.empty() || p->path.back() != "[]")) p->path.push_back("[]");
            return p;
        }
        if (e.kind == ExprKind::unary && (e.as<UnaryExpr>().op == UnaryOp::move || e.as<UnaryExpr>().op == UnaryOp::mut_marker)) {
            std::optional<Effect> p = singleton_place(*e.as<UnaryExpr>().operand);
            if (p) p->write = p->write || e.as<UnaryExpr>().op == UnaryOp::mut_marker;
            return p;
        }
        if (e.kind != ExprKind::call) return std::nullopt;
        const auto& c = e.as<CallExpr>();
        bool exclusive = e.type && e.type->is(Kind::reference) && e.type->is_mut;
        if (c.callee->kind == ExprKind::member && !c.callee->as<MemberExpr>().arrow) {
            const auto&         me = c.callee->as<MemberExpr>();
            const FunctionDecl* fn = me.symbol ? me.symbol->function() : nullptr;
            if (!me.symbol) return singleton_place(*me.object);   // `.expect()`, `.value_or()` pass on what they hold
            if (fn && !fn->is_static && (e.type && (e.type->is(Kind::reference) || is_view(e.type)))) {
                if (std::optional<Effect> p = singleton_place(*me.object)) {
                    // what a method that can't change its object hands out can't change it either, however the
                    // object was reached (`services().name.as_str()` through a `mut` accessor)
                    p->write = exclusive || fn->is_mut;
                    return p;
                }
            }
            return std::nullopt;
        }
        if (c.callee->kind == ExprKind::path) {
            const Symbol* s = c.callee->as<PathExpr>().symbol;
            if (s && (s->kind == SymbolKind::function || s->kind == SymbolKind::method)) {
                if (auto it = summaries_.find(body_of(s)); it != summaries_.end() && it->second.returns) {
                    Effect p = *it->second.returns;
                    p.write  = p.write || exclusive;
                    return p;
                }
            }
        }
        return std::nullopt;
    }

    void compute_singleton_effects() {
        for (auto& [name, m] : program_.modules) {
            for (const Symbol* item : m->item_order) {
                if (is_singleton(item)) has_singletons_ = true;
                if (item->kind == SymbolKind::struct_ || item->kind == SymbolKind::class_) all_types_.push_back(item);
            }
        }
        if (!has_singletons_) return;
        for (const Symbol* inst : program_.instances) {
            if (inst->kind == SymbolKind::struct_ || inst->kind == SymbolKind::class_) all_types_.push_back(inst);
        }
        // Every body of the program: functions, methods, and the members of template instances.
        std::function<void(Decl&, const Decl*)> visit_decl = [&](Decl& d, [[maybe_unused]] const Decl* owner) {
            if (d.kind == DeclKind::function) {
                auto& f = d.as<FunctionDecl>();
                if (f.body && !program_.pending_methods.count(&d)) summarize(&f, f.name, *f.body, f.is_unsafe);
            } else if (d.kind == DeclKind::struct_ || d.kind == DeclKind::class_ || d.kind == DeclKind::interface) {
                for (DeclPtr& m : d.as<TypeDecl>().members) visit_decl(*m, &d);
            }
        };
        for (auto& [name, m] : program_.modules) {
            if (m->header) {
                for (DeclPtr& d : m->header->ast.decls) visit_decl(*d, nullptr);
            }
            if (m->source) {
                for (DeclPtr& d : m->source->ast.decls) visit_decl(*d, nullptr);
            }
        }
        for (ast::Decl* copy : program_.instance_copies) {
            if (copy) visit_decl(*copy, nullptr);
        }
        for (auto& [name, m] : program_.modules) {
            if (m->library.empty()) continue;
            for (const Symbol* item : m->item_order) shares_state_ = shares_state_ || is_singleton(item);
        }
        if (shares_state_) {
            for (auto& [key, sum] : summaries_) sum.open = open_calls(sum);
        }
        // Through calls: until nothing changes (calls may form cycles).
        for (bool changed = true; changed;) {
            changed = false;
            for (auto& [key, sum] : summaries_) {
                for (const void* callee : edges(sum)) {
                    auto it = summaries_.find(callee);
                    if (it == summaries_.end() || &it->second == &sum) continue;
                    for (const Effect& e : it->second.effects) changed = add_effect(sum.effects, e) || changed;
                    for (const std::string& o : it->second.open) changed = sum.open.insert(o).second || changed;
                }
                if (!sum.returns) {
                    for (const void* via : sum.returns_via) {
                        auto it = summaries_.find(via);
                        if (it != summaries_.end() && it->second.returns) {
                            sum.returns = it->second.returns;
                            changed     = true;
                            break;
                        }
                    }
                }
                // what is changed through a reference another function returned changes the place it returned
                for (const void* via : sum.writes_via) {
                    auto it = summaries_.find(via);
                    if (it == summaries_.end()) continue;
                    if (it->second.returns) {
                        Effect written = *it->second.returns;
                        written.write  = true;
                        changed        = add_effect(sum.effects, written) || changed;
                    }
                    for (Effect written : it->second.returns_parts) {
                        written.write = true;
                        changed       = add_effect(sum.effects, written) || changed;
                    }
                }
                // the parts of a returned view that other functions returned
                for (const auto& [via, exclusive] : sum.parts_via) {
                    auto it = summaries_.find(via);
                    if (it == summaries_.end() || &it->second == &sum) continue;
                    if (it->second.returns) {
                        Effect part = *it->second.returns;
                        part.write  = part.write || exclusive;
                        changed     = add_effect(sum.returns_parts, part) || changed;
                    }
                    for (Effect part : it->second.returns_parts) {
                        part.write = part.write || exclusive;
                        changed    = add_effect(sum.returns_parts, part) || changed;
                    }
                }
            }
        }
    }

    // What the code of `sum` may run: what it calls, every implementation of what it calls
    // dynamically, what may be inside the callable values it calls, and the kept callables it runs.
    std::vector<const void*> edges(const Summary& sum) {
        std::vector<const void*> out = sum.callees;
        for (const Symbol* m : sum.dispatched) {
            for (const FunctionDecl* impl : implementations_of(m)) out.push_back(impl);
        }
        for (const types::Type* t : sum.indirect) {
            if (auto it = callable_sources_.find(t); it != callable_sources_.end()) out.insert(out.end(), it->second.begin(), it->second.end());
        }
        for (const Symbol* owner : sum.runs_kept) {
            if (auto it = kept_.find(owner); it != kept_.end()) out.insert(out.end(), it->second.begin(), it->second.end());
        }
        return out;
    }

    // A callable type whose values hold this program's code: std::function, std::inline_function
    // and std::fn_ptr, not functions of C libraries or plugins (other binaries).
    static bool program_callable(const types::Type* t) {
        return t && (t->is(Kind::function) || (t->is(Kind::fn_ptr) && !t->is_c_function() && !t->is_plugin_function()));
    }

    // The lambda an argument is: written there, or a local holding one.
    const void* lambda_key(const Expr& a) {
        if (a.kind == ExprKind::lambda) return &a;
        const types::Type* t = types::strip_ref(a.type);
        if (t && t->is(Kind::closure)) return tc_.lambda_of(t);
        return nullptr;
    }

    // The type whose method `s` is.
    static const Symbol* owner_of(const Symbol* s) { return s ? s->parent : nullptr; }

    // `@std::runs_kept` on the function `s` (or on the template it is an instance of).
    static bool runs_kept(const Symbol* s) {
        for (const Symbol* x : {s, s ? s->template_of : nullptr}) {
            const FunctionDecl* f = x ? x->function() : nullptr;
            if (f && sema::find_annotation(f->annotations, "std::runs_kept")) return true;
        }
        return false;
    }

    // Which arguments of a call to `s` the callee keeps to run later (`@std::kept` parameters).
    static std::vector<bool> kept_params(const Symbol* s, std::size_t n) {
        std::vector<bool>   out(n, false);
        const Symbol*       generic = s && s->template_of ? s->template_of : s;
        const FunctionDecl* f       = generic ? generic->function() : nullptr;
        if (!f) f = s ? s->function() : nullptr;
        if (!f) return out;
        for (std::size_t i = 0; i < f->params.size() && i < n; ++i) {
            out[i] = sema::find_annotation(f->params[i].annotations, "std::kept") != nullptr;
        }
        return out;
    }

    // --- singletons of a plugin ------------------------------------------------------------------
    // A plugin's singletons belong to its one entry object (one per load): the program reaches
    // them only through that object, so its borrow of the object orders every use. Code the
    // program can run without the object (exported functions, objects of other classes handed out
    // through its interfaces, lambdas handed out as callable values) must not touch them. The
    // entry object can move to another thread (fields must be std::sendable); the non-mut methods
    // of a std::shareable interface may run on several threads at once (they only read, and only
    // std::shareable fields).

    static bool interface_requires(const Symbol* iface, std::string_view what, int depth = 0) {
        if (!iface || !iface->decl || depth > 32) return false;
        for (const TypePtr& b : iface->decl->as<TypeDecl>().bases) {
            if (ast::to_string(*b) == what) return true;
        }
        for (const Symbol* b : iface->bases) {
            if (b->kind == SymbolKind::interface && interface_requires(b, what, depth + 1)) return true;
        }
        return false;
    }

    const sema::Program::ThreadSafety* thread_safety_of(const Effect& e) {
        std::string key = e.root->key() + ":";
        for (std::size_t k = 0; k < e.path.size() && e.path[k] != "[]"; ++k) key += (k ? "." : "") + e.path[k];
        auto ts = program_.singleton_thread_safety.find(key);
        return ts == program_.singleton_thread_safety.end() ? nullptr : &ts->second;
    }

    bool plugin_own(const Symbol* s) const { return s && program_.plugin_own_modules.contains(s->module); }

    // Whether `t` implements an interface of the program (declared outside the plugin's folder).
    bool implements_host_interface(const Symbol* t, int depth = 0) {
        if (!t || depth > 32) return false;
        for (const Symbol* b : t->bases) {
            if (b->kind == SymbolKind::interface && !plugin_own(b)) return true;
            if (implements_host_interface(b, depth + 1)) return true;
        }
        return false;
    }

    // The callable types inside `t`: `std::function<...>`, also as an argument (`std::darray<...>`).
    void callables_in(const Type* t, std::set<const Type*>& out, int depth = 0) {
        if (!t || depth > 8) return;
        if (program_callable(t)) out.insert(t);
        if (t->inner) callables_in(t->inner, out, depth + 1);
        for (const Type* a : t->args) callables_in(a, out, depth + 1);
        if (t->is(Kind::user) && t->symbol) {
            for (const Type* a : t->symbol->template_args) callables_in(a, out, depth + 1);
        }
    }

    void plugin_error_at(Span at, const void* from, const Effect& e, std::string what, std::string why) {
        if (silent_ != 0 || !reported_.insert({e.root, at.begin}).second) return;
        Diagnostic& d = error(DiagCode::E4233, at, std::format("{} {} '{}', a singleton of the {}", what, e.write ? "changes" : "reads",
                                                               place_text(e), e.root->module && !e.root->module->library.empty() ? "program" : "plugin"),
                              "the program may run this at any time");
        note(d, why);
        note(d, std::format("through {}", effect_chain(from, e)));
    }

    void check_plugin_singletons() {
        if (!program_.is_plugin || !has_singletons_) return;
        auto effects_of = [&](const void* key) -> const std::vector<Effect>* {
            auto it = summaries_.find(key);
            return it == summaries_.end() ? nullptr : &it->second.effects;
        };
        std::set<const Type*> handed_out;   // callable types the program can get from the plugin
        auto signature_callables = [&](const FunctionDecl& f, const Symbol* s) {
            if (f.result) callables_in(lower(*f.result, s), handed_out);
            for (const Param& p : f.params) {
                if (p.type && p.type->kind == TypeKind::reference && p.type->as<ReferenceType>().is_mut) callables_in(lower(*p.type, s), handed_out);
            }
        };
        // Exported functions: called through std::plugin_library::function from anywhere.
        for (const Symbol* x : program_.plugin_exports) {
            const FunctionDecl* f = body_of(x);
            if (!f || !f->body) continue;
            signature_callables(*f, x);
            if (const auto* fx = effects_of(f)) {
                for (const Effect& e : *fx) {
                    plugin_error_at(x->span, f, e, std::format("the exported function '{}'", x->name),
                                    "the program can call an exported function from any thread at any time; a plugin's "
                                    "singletons are reached only through its @std::plugin_entry object");
                }
            }
        }
        const Symbol* entry     = program_.plugin_class;
        bool          shareable = entry && interface_requires(program_.plugin_interface, "std::shareable");
        for (const Symbol* t : all_types_) {
            bool is_entry = t == entry;
            if (!is_entry && !implements_host_interface(t)) continue;
            for (const Symbol* m : t->member_order) {
                if (m->kind != SymbolKind::method || m->is_static) continue;
                const FunctionDecl* f = body_of(m);
                if (!f || !f->body) continue;
                signature_callables(*f, m);
                const auto* fx = effects_of(f);
                if (!fx) continue;
                for (const Effect& e : *fx) {
                    if (!e.root->module || !e.root->module->library.empty()) continue;   // the program's: checked with what its callers hold
                    if (!is_entry) {
                        plugin_error_at(m->span, f, e, std::format("'{}::{}'", t->name, m->name),
                                        std::format("'{}' implements an interface of the program, so the program may call it "
                                                    "while it holds no borrow of the plugin's entry object; keep the state in the "
                                                    "entry object's class or pass it in", t->name));
                        continue;
                    }
                    if (f->is_destructor) continue;
                    const sema::Program::ThreadSafety* ts = thread_safety_of(e);
                    bool shared_call = shareable && !f->is_mut && !f->is_move;
                    if (shared_call && e.write) {
                        plugin_error_at(m->span, f, e, std::format("'{}::{}', which isn't 'mut',", t->name, m->name),
                                        std::format("'{}' is std::shareable, so the program may call this method from several "
                                                    "threads at once; changing the plugin's state needs a 'mut' method",
                                                    program_.plugin_interface->name));
                    } else if (shared_call && ts && !ts->shareable) {
                        plugin_error_at(m->span, f, e, std::format("'{}::{}', which isn't 'mut',", t->name, m->name),
                                        std::format("several threads may run it at once, but '{}' can't be shared between threads{}",
                                                    ts->type, ts->why.empty() ? "" : ": " + ts->why));
                    } else if (ts && !ts->sendable) {
                        plugin_error_at(m->span, f, e, std::format("'{}::{}'", t->name, m->name),
                                        std::format("the plugin's object may move to another thread, but '{}' can't be handed "
                                                    "over{}", ts->type, ts->why.empty() ? "" : ": " + ts->why));
                    }
                }
            }
        }
        // Lambdas made into callable values that the program can get.
        for (const Type* t : handed_out) {
            auto it = callable_sources_.find(t);
            if (it == callable_sources_.end()) continue;
            for (const void* k : it->second) {
                const auto* fx = lambda_keys_.contains(k) ? effects_of(k) : nullptr;
                if (!fx) continue;
                const auto* l = static_cast<const LambdaExpr*>(k);
                for (const Effect& e : *fx) {
                    if (!e.root->module || !e.root->module->library.empty()) continue;
                    plugin_error_at(l->span, k, e, std::format("this lambda, a {} the program can get,", quoted(t)),
                                    "the program may call it at any time, without the plugin's entry object");
                }
            }
        }
    }

    // The methods that a call of the interface or virtual method `m` may run: the overrides in
    // every class of this program that has m's owner as a base. A plugin's code is another binary,
    // with singletons of its own, so it touches none of this program's.
    std::vector<const FunctionDecl*> implementations_of(const Symbol* m) {
        std::vector<const FunctionDecl*> out;
        const Symbol*                    owner = m->parent;
        if (!owner) return out;
        if (!derived_known_) {
            derived_known_ = true;
            for (const Symbol* t : all_types_) {
                std::vector<const Symbol*> above(t->bases.begin(), t->bases.end());
                for (std::size_t i = 0; i < above.size(); ++i) {   // each once, also when several bases share one
                    for (const Symbol* b : above[i]->bases) {
                        if (std::find(above.begin(), above.end(), b) == above.end()) above.push_back(b);
                    }
                    derived_[above[i]].push_back(t);
                }
            }
        }
        auto derived = derived_.find(owner);
        if (derived == derived_.end()) return out;
        for (const Symbol* t : derived->second) {
            if (auto it = t->members.find(m->name); it != t->members.end()) {
                for (const Symbol* impl : it->second) {
                    if (const FunctionDecl* f = body_of(impl); f && f->body) out.push_back(f);
                }
            }
        }
        return out;
    }

    // --- state shared by several binaries ------------------------------------------------------------
    // The singletons of a shared library are used by the program, by the library and by the plugins that
    // link it. Each is checked like a whole program, except that the others' bodies aren't there: what one
    // holds while calling out, and what its own code does when it is called, are written down as rows
    // (sema::Program::EffectRow) and compared when the binaries are built together and when one is loaded.

    bool shares_state_ = false;   // some imported module is in a shared library and declares a singleton

    static std::string qualified(const Symbol* s) {
        const Symbol* named = s && s->template_of ? s->template_of : s;
        return !named ? std::string() : named->ns.empty() ? named->name : named->ns + "::" + named->name;
    }

    static std::string open_method(const Symbol* m) { return qualified(m->parent) + "::" + m->name; }

    // What the code of `sum` itself calls that another binary may implement.
    static std::set<std::string> open_calls(const Summary& sum) {
        std::set<std::string> out;
        for (const Symbol* m : sum.dispatched) out.insert(open_method(m));
        for (const types::Type* t : sum.indirect) out.insert("fn " + types::to_string(t));
        for (const Symbol* owner : sum.runs_kept) out.insert("kept " + qualified(owner));
        return out;
    }

    // The same for the call `c`, through everything it calls.
    std::set<std::string> open_calls_of(const CallExpr& c) {
        std::set<std::string> out;
        auto add_from = [&](const void* key) {
            if (auto it = summaries_.find(key); it != summaries_.end()) out.insert(it->second.open.begin(), it->second.open.end());
        };
        const Symbol* s = nullptr;
        if (c.callee->kind == ExprKind::member) s = c.callee->as<MemberExpr>().symbol;
        else if (c.callee->kind == ExprKind::path) s = c.callee->as<PathExpr>().symbol;
        if (s && (s->kind == SymbolKind::function || s->kind == SymbolKind::method)) {
            const FunctionDecl* f = body_of(s);
            add_from(f);
            if (f && (f->is_abstract || f->is_virtual || f->is_override || (s->parent && s->parent->kind == SymbolKind::interface))) {
                out.insert(open_method(s));
                for (const FunctionDecl* impl : implementations_of(s)) add_from(impl);
            }
            if (runs_kept(s)) out.insert("kept " + qualified(owner_of(s)));
        } else if (const types::Type* t = types::strip_ref(c.callee->type)) {
            if (t->is(Kind::closure)) add_from(tc_.lambda_of(t));
            else if (program_callable(t)) out.insert("fn " + types::to_string(t));
        }
        std::vector<bool> kept = kept_params(s, c.args.size());
        for (std::size_t i = 0; i < c.args.size(); ++i) {
            if (kept[i] || c.args[i]->conversion == Expr::Conversion::to_callable) continue;
            if (const void* lk = lambda_key(*c.args[i])) add_from(lk);
        }
        return out;
    }

    static bool shared(const Effect& e) { return e.root && e.root->module && !e.root->module->library.empty(); }

    // Whether the code being checked is compiled into this binary (not declared from a shared library).
    bool compiled_here(const Symbol* s) const { return !program_.shared_modules.contains(s->module) || s->template_of; }

    void add_row(std::vector<sema::Program::EffectRow>& rows, const std::string& library, const std::string& call, std::string field, bool write,
                 std::string code, Span at) {
        for (const sema::Program::EffectRow& r : rows) {
            if (r.library == library && r.call == call && r.field == field && r.write == write) return;
        }
        rows.push_back(sema::Program::EffectRow{library, call, std::move(field), write, std::move(code), at, {}});
    }

    static std::string shared_place(const Effect& e) {
        std::string text = place_text(e);
        return e.root->ns.empty() ? text : e.root->ns + "::" + text;
    }

    void note_held(const std::set<std::string>& calls, const Effect& held, Span at) {
        if (!shared(held)) return;
        for (const std::string& call : calls) add_row(program_.held_rows, held.root->module->library, call, shared_place(held), held.write, frame_.name, at);
    }

    // What this binary's implementations of open calls touch of the shared state.
    void note_touched_rows() {
        auto note_all = [&](const void* key, const std::string& call) {
            auto it = summaries_.find(key);
            if (it == summaries_.end()) return;
            for (const Effect& e : it->second.effects) {
                if (shared(e)) add_row(program_.touched_rows, e.root->module->library, call, shared_place(e), e.write, effect_chain(key, e), it->second.at);
            }
        };
        for (const Symbol* t : all_types_) {
            if (!compiled_here(t)) continue;
            std::function<void(const Symbol*, const FunctionDecl*, const Symbol*, int)> bases = [&](const Symbol* at, const FunctionDecl* f, const Symbol* m, int depth) {
                if (depth > 32) return;
                for (const Symbol* b : at->bases) {
                    if (!b) continue;
                    if (b->members.contains(m->name)) note_all(f, qualified(b) + "::" + m->name);
                    bases(b, f, m, depth + 1);
                }
            };
            for (const Symbol* m : t->member_order) {
                if (m->kind != SymbolKind::method || m->is_static) continue;
                if (const FunctionDecl* f = body_of(m); f && f->body) bases(t, f, m, 0);
            }
        }
        for (const auto& [type, sources] : callable_sources_) {
            for (const void* key : sources) note_all(key, "fn " + types::to_string(type));
        }
        for (const auto& [owner, sources] : kept_) {
            for (const void* key : sources) note_all(key, "kept " + qualified(owner));
        }
    }

    void summarize(const void* key, std::string name, BlockExpr& body, bool is_unsafe = false) {
        if (summaries_.count(key)) return;
        summaries_[key].name = std::move(name);
        summaries_[key].at   = body.span;
        int outer      = unsafe_depth_;
        unsafe_depth_  = is_unsafe ? 1 : 0;
        collect_block(body, key);
        if (body.tail) note_return(*body.tail, key);
        unsafe_depth_  = outer;
        summaries_[key].effects = summaries_[key].direct;
    }

    // Inside `unsafe` code, calls of callable values aren't followed: code that erases the types of
    // callables (raw pointers, `std::raw::write`) states what runs where itself, with a handle that
    // holds the effects (std::thread_pool) or with `@std::kept` / `@std::runs_kept`.
    int unsafe_depth_ = 0;

    void record(const void* key, Effect e) { add_effect(summaries_[key].direct, e); }

    void collect_block(BlockExpr& b, const void* key) {
        if (b.is_unsafe) ++unsafe_depth_;
        collect_statements(b, key);
        if (b.is_unsafe) --unsafe_depth_;
    }

    void collect_statements(BlockExpr& b, const void* key) {
        for (StmtPtr& st : b.statements) {
            switch (st->kind) {
            case StmtKind::variable:
                if (st->as<VariableStmt>().init) {
                    collect(*st->as<VariableStmt>().init, makes_mut_reference(st->as<VariableStmt>()), key);
                    if (st->as<VariableStmt>().symbol) local_inits_[st->as<VariableStmt>().symbol] = st->as<VariableStmt>().init.get();
                }
                break;
            case StmtKind::assign:
                collect(*st->as<AssignStmt>().target, true, key);
                collect(*st->as<AssignStmt>().value, false, key);
                break;
            case StmtKind::discard: collect(*st->as<DiscardStmt>().value, false, key); break;
            case StmtKind::destructure: collect(*st->as<DestructureStmt>().init, false, key); break;
            case StmtKind::expression: collect(*st->as<ExprStmt>().expr, false, key); break;
            case StmtKind::check: {
                Check& c = st->as<CheckStmt>().check;
                if (c.run_active && c.condition) collect(*c.condition, false, key);
                break;
            }
            }
        }
        if (b.tail) collect(*b.tail, false, key);
    }

    // `mut T& r = place;`: what is changed through `r` later changes the place.
    static bool makes_mut_reference(const VariableStmt& v) {
        const Type* t = v.symbol ? v.symbol->type : nullptr;
        return t && t->is(Kind::reference) && t->is_mut;
    }

    void note_return(Expr& value, const void* key) {
        note_returned_parts(value, key, 0);
        if (std::optional<Effect> p = singleton_place_static(value, key)) {
            Summary& sum = summaries_[key];
            if (!sum.returns) {
                sum.returns = *p;
            } else if (sum.returns->root == p->root) {   // several returns: their common place
                std::size_t n = 0;
                while (n < sum.returns->path.size() && n < p->path.size() && sum.returns->path[n] == p->path[n]) ++n;
                sum.returns->path.resize(n);
                sum.returns->write = sum.returns->write || p->write;
            }
        }
    }

    // The places a returned view is made of, when it is made of several: the fields of a view struct literal, a
    // tuple's elements, the payload of `std::some(place)`, or a local that was made so. What a part gets from another
    // function is resolved by the fixpoint (parts_via).
    void note_returned_parts(const Expr& value, const void* key, int depth) {
        if (depth > 8) return;
        auto part = [&](const Expr& given, const Type* wanted) {
            if (!wanted) return;
            if (wanted->is(Kind::reference)) note_returned_part(given, wanted->is_mut, key);
            else if (is_view(wanted)) {
                note_returned_part(given, false, key);
                note_returned_parts(given, key, depth + 1);
            }
        };
        const Type* t = types::strip_ref(value.type);
        switch (value.kind) {
        case ExprKind::unary:
            if (value.as<UnaryExpr>().op == UnaryOp::move) note_returned_parts(*value.as<UnaryExpr>().operand, key, depth + 1);
            return;
        case ExprKind::path: {   // `return ctx;`: what the local was made from
            auto made = local_inits_.find(value.as<PathExpr>().symbol);
            if (made != local_inits_.end() && is_view(t) && !(value.type && value.type->is(Kind::reference))) {
                note_returned_parts(*made->second, key, depth + 1);
                const Expr* init = made->second;
                while (init->kind == ExprKind::unary && init->as<UnaryExpr>().op == UnaryOp::move) init = init->as<UnaryExpr>().operand.get();
                if (const Symbol* f = called_function(*init); f && init->type && is_view(init->type) && !init->type->is(Kind::reference)) {
                    summaries_[key].parts_via.push_back({body_of(f), false});
                }
            }
            return;
        }
        case ExprKind::struct_literal:
            if (!t || !t->is(Kind::user)) return;
            for (const FieldInit& f : value.as<StructLiteralExpr>().fields) {
                auto it = t->symbol->members.find(f.name);
                if (it != t->symbol->members.end() && it->second.front()->decl && (it->second.front()->decl->kind == DeclKind::variable || it->second.front()->decl->kind == DeclKind::field)) {
                    part(*f.value, lower(*it->second.front()->decl->as<VariableDecl>().type, it->second.front()));
                }
            }
            return;
        case ExprKind::tuple:
            if (!t || !t->is(Kind::tuple)) return;
            for (std::size_t i = 0; i < value.as<TupleExpr>().elements.size() && i < t->args.size(); ++i) part(*value.as<TupleExpr>().elements[i], t->args[i]);
            return;
        case ExprKind::call: {
            const auto& c = value.as<CallExpr>();
            if (const Symbol* f = called_function(value)) {   // `return other_context();`
                if (value.type && is_view(value.type) && !value.type->is(Kind::reference)) summaries_[key].parts_via.push_back({body_of(f), false});
                return;
            }
            if (const Type* payload = alternative_payload(c)) part(*c.args[0], payload);   // `std::some(place)`
            return;
        }
        default: return;
        }
    }

    // One reference a returned view keeps: a place of a singleton, or what another function returned.
    void note_returned_part(const Expr& given, bool exclusive, const void* key) {
        const Expr* place = &given;
        while (place->kind == ExprKind::unary && (place->as<UnaryExpr>().op == UnaryOp::move || place->as<UnaryExpr>().op == UnaryOp::mut_marker)) {
            exclusive = exclusive || place->as<UnaryExpr>().op == UnaryOp::mut_marker;
            place     = place->as<UnaryExpr>().operand.get();
        }
        if (place->kind == ExprKind::call && place->as<CallExpr>().callee->kind == ExprKind::path) {
            if (const Symbol* f = called_function(*place); f && place->type && (place->type->is(Kind::reference) || is_view(place->type))) {
                summaries_[key].parts_via.push_back({body_of(f), exclusive});
            }
            return;
        }
        if (std::optional<Effect> p = singleton_place(*place)) {
            p->write = p->write || exclusive;
            add_effect(summaries_[key].returns_parts, *p);
        } else if (const Symbol* f = base_call(*place)) {
            summaries_[key].parts_via.push_back({body_of(f), exclusive});
        }
    }

    // The function or method a call expression calls by name, or null.
    static const Symbol* called_function(const Expr& e) {
        if (e.kind != ExprKind::call) return nullptr;
        const auto&   c = e.as<CallExpr>();
        const Symbol* s = c.callee->kind == ExprKind::path ? c.callee->as<PathExpr>().symbol
                          : c.callee->kind == ExprKind::member ? c.callee->as<MemberExpr>().symbol : nullptr;
        return s && (s->kind == SymbolKind::function || s->kind == SymbolKind::method) ? s : nullptr;
    }

    // The payload type of the alternative that `std::some(x)` (one argument) constructs, or null.
    const Type* alternative_payload(const CallExpr& c) {
        const Type* t = types::strip_ref(c.type);
        if (c.args.size() != 1 || c.callee->kind != ExprKind::path || !t || !t->is(Kind::user) || !t->symbol || t->symbol->kind != SymbolKind::enum_) return nullptr;
        const auto& segments = c.callee->as<PathExpr>().path.segments;
        for (const Symbol* a : t->symbol->member_order) {
            if (!segments.empty() && a->name == segments.back().name && a->alternative && a->alternative->payload) return lower(*a->alternative->payload, a);
        }
        return nullptr;
    }

    // `singleton_place` while summaries are still being made: a call of another function is noted
    // as `returns_via` and resolved by the fixpoint.
    std::optional<Effect> singleton_place_static(const Expr& e, const void* key) {
        if (e.kind == ExprKind::call && e.as<CallExpr>().callee->kind == ExprKind::path) {
            const Symbol* s = e.as<CallExpr>().callee->as<PathExpr>().symbol;
            if (s && (s->kind == SymbolKind::function || s->kind == SymbolKind::method) && e.type &&
                (e.type->is(Kind::reference) || is_view(e.type))) {
                summaries_[key].returns_via.push_back(body_of(s));
                return std::nullopt;
            }
        }
        if (std::optional<Effect> p = singleton_place(e)) return p;
        // a part of what another function returns (`return services().assets;`): that function's place, as a whole
        if (const Symbol* f = base_call(e)) summaries_[key].returns_via.push_back(body_of(f));
        return std::nullopt;
    }

    // The function whose result `e` is a part or a view of: `f().a[i]`, `f().name.as_str()`. Null for anything else.
    const Symbol* base_call(const Expr& e) {
        const Expr* at = &e;
        for (;;) {
            if (at->kind == ExprKind::unary && (at->as<UnaryExpr>().op == UnaryOp::move || at->as<UnaryExpr>().op == UnaryOp::mut_marker)) {
                at = at->as<UnaryExpr>().operand.get();
            } else if (at->kind == ExprKind::member && !at->as<MemberExpr>().arrow) {
                at = at->as<MemberExpr>().object.get();
            } else if (at->kind == ExprKind::index) {
                at = at->as<IndexExpr>().object.get();
            } else if (at->kind == ExprKind::call && at->as<CallExpr>().callee->kind == ExprKind::member && !at->as<CallExpr>().callee->as<MemberExpr>().arrow &&
                       at->type && (at->type->is(Kind::reference) || is_view(at->type))) {
                at = at->as<CallExpr>().callee->as<MemberExpr>().object.get();
            } else {
                break;
            }
        }
        if (at == &e || at->kind != ExprKind::call || at->as<CallExpr>().callee->kind != ExprKind::path) return nullptr;
        const Symbol* s = at->as<CallExpr>().callee->as<PathExpr>().symbol;
        return s && (s->kind == SymbolKind::function || s->kind == SymbolKind::method) ? s : nullptr;
    }

    void note_callee(const Symbol* s, const void* key) {
        const FunctionDecl* f = body_of(s);
        if (!f) return;
        if (f->body) summaries_[key].callees.push_back(f);
        bool dispatch = f->is_abstract || f->is_virtual || f->is_override || (s->parent && s->parent->kind == SymbolKind::interface);
        if (dispatch) summaries_[key].dispatched.push_back(s);
    }

    // A lambda or function made into a callable value: it may run wherever a value of that type
    // is called.
    void note_callable_source(const Expr& e) {
        if (e.conversion == Expr::Conversion::to_callable && e.converted_to && program_callable(e.converted_to)) {
            if (const types::Type* c = types::strip_ref(e.type); c && c->is(Kind::closure)) {
                if (const void* l = tc_.lambda_of(c)) {
                    add_unique(callable_sources_[e.converted_to], l);
                    lambda_keys_.insert(l);
                }
            }
        }
        if (const void* f = function_value(e)) {
            const types::Type* t = e.converted_to ? e.converted_to : types::strip_ref(e.type);
            if (program_callable(t)) add_unique(callable_sources_[t], f);
        }
    }

    // A function named as a value (`std::fn_ptr<void()> f = tick;`): its body.
    const void* function_value(const Expr& e) {
        if (e.kind != ExprKind::path) return nullptr;
        const Symbol* s = e.as<PathExpr>().symbol;
        if (!s || (s->kind != SymbolKind::function && s->kind != SymbolKind::method)) return nullptr;
        const FunctionDecl* f = body_of(s);
        return f && f->body ? f : nullptr;
    }

    // Calling a value: a lambda's own code, or whatever may be inside a callable value.
    void note_callable_call(const Expr& callee, const void* key) {
        const types::Type* t = types::strip_ref(callee.type);
        if (!t || unsafe_depth_ > 0) return;
        if (t->is(Kind::closure)) {
            if (const void* l = tc_.lambda_of(t)) summaries_[key].callees.push_back(l);
        } else if (program_callable(t)) {
            add_unique(summaries_[key].indirect, t);
        }
    }

    void add_kept(const Symbol* owner, const void* code) {
        if (owner) add_unique(kept_[owner], code);
    }

    template<typename T>
    static void add_unique(std::vector<T>& to, T v) {
        if (std::find(to.begin(), to.end(), v) == to.end()) to.push_back(v);
    }

    // `write`: the place is changed (assigned, passed `mut`, the receiver of a mut method).
    void collect(Expr& e, bool write, const void* key) {
        note_callable_source(e);
        if (const Symbol* root = singleton_root(e)) {
            Effect ef{root, {}, write};
            bool   ended = false;
            field_path(e, ef.path, ended);
            record(key, ef);
            collect_indexes(e, key);
            return;
        }
        switch (e.kind) {
        case ExprKind::unary: {
            auto& u = e.as<UnaryExpr>();
            collect(*u.operand, write || u.op == UnaryOp::mut_marker || u.op == UnaryOp::address_of_mut || u.op == UnaryOp::move, key);
            return;
        }
        case ExprKind::call: {
            auto&         c      = e.as<CallExpr>();
            const Symbol* called = nullptr;
            if (c.callee->kind == ExprKind::member) {
                auto&               me = c.callee->as<MemberExpr>();
                const FunctionDecl* fn = me.symbol ? me.symbol->function() : nullptr;
                bool mutating = (fn && (fn->is_mut || fn->is_move)) ||
                                (!me.symbol && types::is_mutating_library_method(types::strip_ref(me.object->type), me.name.segments.back().name));
                collect(*me.object, mutating, key);
                if (me.symbol && (me.symbol->kind == SymbolKind::method || me.symbol->kind == SymbolKind::function)) {
                    note_callee(me.symbol, key);
                    called = me.symbol;
                }
            } else if (c.callee->kind == ExprKind::path) {
                const Symbol* s = c.callee->as<PathExpr>().symbol;
                if (s && (s->kind == SymbolKind::function || s->kind == SymbolKind::method)) {
                    note_callee(s, key);
                    called = s;
                } else {
                    collect(*c.callee, false, key);
                    note_callable_call(*c.callee, key);
                }
            } else {
                collect(*c.callee, false, key);
                note_callable_call(*c.callee, key);
            }
            if (called && runs_kept(called)) summaries_[key].runs_kept.push_back(owner_of(called));
            // changed through the reference the call returns (`list().push(x)`, `mut T& r = list();`): the place it returned
            if (write && called && e.type && (e.type->is(Kind::reference) || is_view(e.type))) summaries_[key].writes_via.push_back(body_of(called));
            // `std::some(place)` for a `mut T&` payload hands out a way to change the place
            const Type* payload     = called ? nullptr : alternative_payload(c);
            bool        payload_mut = payload && payload->is(Kind::reference) && payload->is_mut;
            std::vector<bool> kept = kept_params(called, c.args.size());
            for (std::size_t i = 0; i < c.args.size(); ++i) {
                if (kept[i] && c.args[i]->kind == ExprKind::lambda) {   // kept to run later: not run by this call
                    auto& l = c.args[i]->as<LambdaExpr>();
                    for (Capture& cap : l.captures) {
                        if (cap.init) collect(*cap.init, false, key);
                    }
                    summarize(&l, "the lambda", *l.body);
                } else {
                    collect(*c.args[i], payload_mut, key);
                }
                if (kept[i]) {
                    if (const void* lk = lambda_key(*c.args[i])) add_kept(owner_of(called), lk);
                    else if (const void* fk = function_value(*c.args[i])) add_kept(owner_of(called), fk);
                }
            }
            if (c.wrapped) collect_block(*c.wrapped, key);
            return;
        }
        case ExprKind::lambda: {
            auto& l = e.as<LambdaExpr>();
            for (Capture& cap : l.captures) {
                if (cap.init) collect(*cap.init, false, key);
            }
            summarize(&l, "the lambda", *l.body);
            // Made into a std::function or fn_ptr, it runs where that value is called (above), not here.
            if (e.conversion != Expr::Conversion::to_callable) summaries_[key].callees.push_back(&l);
            return;
        }
        case ExprKind::match: {
            auto& m = e.as<MatchExpr>();
            if (singleton_root(*m.scrutinee)) {
                for (MatchArm& arm : m.arms) note_place_bindings(*arm.pattern, *m.scrutinee);
            }
            for_each_child(e, [&](Expr& x) { collect(x, false, key); });
            return;
        }
        case ExprKind::cast: collect(*e.as<CastExpr>().operand, casts_to_mut(e.as<CastExpr>()), key); return;
        case ExprKind::block: collect_block(e.as<BlockExpr>(), key); return;
        case ExprKind::if_: {
            // `if (false) { ... }` (a call written only to check its types) and the branch an
            // `if compile_time` didn't take never run.
            auto& i     = e.as<IfExpr>();
            bool  never = i.condition && i.condition->kind == ExprKind::bool_literal && !i.condition->as<LiteralExpr>().bool_value;
            if (i.is_compile_time && i.taken >= 0) {
                if (i.taken == 0 && i.then_block) collect_block(*i.then_block, key);
                if (i.taken == 1 && i.else_branch) collect(*i.else_branch, false, key);
                return;
            }
            if (i.condition && !never) collect(*i.condition, false, key);
            if (i.then_block && !never) collect_block(*i.then_block, key);
            if (i.else_branch) collect(*i.else_branch, false, key);
            return;
        }
        case ExprKind::return_:
            if (e.as<ReturnExpr>().value) {
                collect(*e.as<ReturnExpr>().value, false, key);
                note_return(*e.as<ReturnExpr>().value, key);
            }
            return;
        case ExprKind::yield_: collect(*e.as<YieldExpr>().value, false, key); return;
        case ExprKind::await_: collect(*e.as<AwaitExpr>().value, false, key); return;
        case ExprKind::for_: {
            auto& f = e.as<ForExpr>();
            if (f.unrolled) {
                for (BlockPtr& copy : f.copies) collect_block(*copy, key);
                return;
            }
            bool by_mut_ref = f.is_mut || (f.type && f.type->kind == ast::TypeKind::reference && f.type->as<ReferenceType>().is_mut);
            collect(*f.iterable, by_mut_ref, key);
            collect_block(*f.body, key);
            return;
        }
        // a place reached through what a function returned (`sessions().list[i]`): changing it changes that
        case ExprKind::member: collect(*e.as<MemberExpr>().object, write, key); return;
        case ExprKind::index:
            collect(*e.as<IndexExpr>().object, write, key);
            collect(*e.as<IndexExpr>().index, false, key);
            return;
        // a view made of references: a `mut T&` part is a way to change what it refers to
        case ExprKind::struct_literal: {
            const Type* t = types::strip_ref(e.type);
            for (FieldInit& f : e.as<StructLiteralExpr>().fields) {
                bool as_mut = false;
                if (t && t->is(Kind::user) && t->symbol) {
                    auto it = t->symbol->members.find(f.name);
                    if (it != t->symbol->members.end() && it->second.front()->decl && (it->second.front()->decl->kind == DeclKind::variable || it->second.front()->decl->kind == DeclKind::field)) {
                        const Type* wanted = lower(*it->second.front()->decl->as<VariableDecl>().type, it->second.front());
                        as_mut = wanted && wanted->is(Kind::reference) && wanted->is_mut;
                    }
                }
                if (f.value) collect(*f.value, as_mut, key);
            }
            return;
        }
        case ExprKind::tuple: {
            const Type* t = types::strip_ref(e.type);
            auto&       elements = e.as<TupleExpr>().elements;
            for (std::size_t i = 0; i < elements.size(); ++i) {
                bool as_mut = t && t->is(Kind::tuple) && i < t->args.size() && t->args[i]->is(Kind::reference) && t->args[i]->is_mut;
                collect(*elements[i], as_mut, key);
            }
            return;
        }
        default: for_each_child(e, [&](Expr& x) { collect(x, false, key); }); return;
        }
    }

    // The indexes inside a place: `plugins.list[i]` reads `i`.
    void collect_indexes(Expr& e, const void* key) {
        switch (e.kind) {
        case ExprKind::member: collect_indexes(*e.as<MemberExpr>().object, key); return;
        case ExprKind::index:
            collect_indexes(*e.as<IndexExpr>().object, key);
            collect(*e.as<IndexExpr>().index, false, key);
            return;
        case ExprKind::unary: collect_indexes(*e.as<UnaryExpr>().operand, key); return;
        default: return;
        }
    }

    // What the call `c` touches of the singletons: its function's effects (with every
    // implementation for a dynamic call) and those of the lambdas it is given.
    std::vector<std::pair<Effect, const void*>> call_effects(const CallExpr& c) {
        std::vector<std::pair<Effect, const void*>> out;
        auto add_from = [&](const void* key) {
            auto it = summaries_.find(key);
            if (it == summaries_.end()) return;
            for (const Effect& e : it->second.effects) out.push_back({e, key});
        };
        const Symbol* s = nullptr;
        if (c.callee->kind == ExprKind::member) s = c.callee->as<MemberExpr>().symbol;
        else if (c.callee->kind == ExprKind::path) s = c.callee->as<PathExpr>().symbol;
        if (s && (s->kind == SymbolKind::function || s->kind == SymbolKind::method)) {
            add_from(body_of(s));
            const FunctionDecl* f = body_of(s);
            if (f && (f->is_abstract || f->is_virtual || f->is_override || (s->parent && s->parent->kind == SymbolKind::interface))) {
                for (const FunctionDecl* impl : implementations_of(s)) add_from(impl);
            }
            if (runs_kept(s)) {
                if (auto it = kept_.find(owner_of(s)); it != kept_.end()) {
                    for (const void* k : it->second) add_from(k);
                }
            }
        } else if (const types::Type* t = types::strip_ref(c.callee->type)) {   // calling a value
            if (t->is(Kind::closure)) {
                add_from(tc_.lambda_of(t));
            } else if (program_callable(t)) {
                if (auto it = callable_sources_.find(t); it != callable_sources_.end()) {
                    for (const void* k : it->second) add_from(k);
                }
            }
        }
        std::vector<bool> kept = kept_params(s, c.args.size());
        for (std::size_t i = 0; i < c.args.size(); ++i) {
            if (kept[i] || c.args[i]->conversion == Expr::Conversion::to_callable) continue;   // runs later, where it is called
            if (const void* lk = lambda_key(*c.args[i])) add_from(lk);
        }
        return out;
    }

    // The calls from `from` that lead to code touching `e` itself, for the error's note.
    std::string effect_chain(const void* from, const Effect& e) {
        std::map<const void*, const void*> parent;
        std::vector<const void*>           queue{from};
        parent[from] = nullptr;
        for (std::size_t i = 0; i < queue.size(); ++i) {
            auto it = summaries_.find(queue[i]);
            if (it == summaries_.end()) continue;
            bool here = false;
            for (const Effect& d : it->second.direct) {
                if (d.root == e.root && d.path == e.path && d.write == e.write) here = true;
            }
            if (here) {
                std::vector<std::string> names;
                for (const void* k = queue[i]; k; k = parent[k]) names.insert(names.begin(), summaries_[k].name);
                std::string text;
                for (const std::string& n : names) text += (text.empty() ? "" : " -> ") + n;
                return text;
            }
            for (const void* n : edges(it->second)) {
                if (!parent.count(n)) {
                    parent[n] = queue[i];
                    queue.push_back(n);
                }
            }
        }
        return summaries_.count(from) ? summaries_[from].name : std::string("the call");
    }

    // Whether argument `i` of the call is code that runs on another thread: the parameter's type is
    // a template parameter that must be std::sendable or std::shareable (`std::thread::spawn`,
    // `std::thread_pool::spawn`, `for_chunks`).
    bool runs_elsewhere(const CallExpr& c, std::size_t i) {
        const Symbol* s = nullptr;
        if (c.callee->kind == ExprKind::member) s = c.callee->as<MemberExpr>().symbol;
        else if (c.callee->kind == ExprKind::path) s = c.callee->as<PathExpr>().symbol;
        if (!s) return false;
        const Symbol*       generic = s->template_of ? s->template_of : s;
        const FunctionDecl* f       = generic->function();
        if (!f || i >= f->params.size() || !f->params[i].type || f->params[i].type->kind != ast::TypeKind::named) return false;
        const auto& segs = f->params[i].type->as<ast::NamedType>().path.segments;
        if (segs.size() != 1) return false;
        for (const TemplateParam& tp : f->template_params) {
            if (tp.name != segs[0].name) continue;
            for (const TypePtr& c2 : tp.constraints) {
                std::string text = ast::to_string(*c2);
                if (text == "std::sendable" || text == "std::shareable") return true;
            }
        }
        return false;
    }

    std::set<std::string> shared_libraries() const {
        std::set<std::string> out;
        for (const auto& [name, m] : program_.modules) {
            if (!m->library.empty()) out.insert(m->library);
        }
        return out;
    }

    // Code given to another thread may only touch singleton fields that can be shared (read) or
    // handed over (changed) between threads.
    void check_thread_effects(const CallExpr& c) {
        for (std::size_t i = 0; i < c.args.size(); ++i) {
            const void* lk = lambda_key(*c.args[i]);
            if (!lk || !runs_elsewhere(c, i)) continue;
            auto it = summaries_.find(lk);
            if (it == summaries_.end()) continue;
            if (shares_state_ && silent_ == 0 && checks_own_code_) {   // nothing says what the other threads hold meanwhile
                for (const std::string& library : shared_libraries()) {
                    for (const std::string& call : it->second.open) add_row(program_.held_rows, library, call, "", true, frame_.name, c.args[i]->span);
                }
            }
            for (const Effect& e : it->second.effects) {
                std::string key = e.root->key() + ":";
                for (std::size_t k = 0; k < e.path.size() && e.path[k] != "[]"; ++k) key += (k ? "." : "") + e.path[k];
                auto ts = program_.singleton_thread_safety.find(key);
                if (ts == program_.singleton_thread_safety.end()) continue;
                bool ok = e.write ? ts->second.sendable : ts->second.shareable;
                if (ok || silent_ != 0 || !reported_.insert({e.root, c.args[i]->span.begin}).second) continue;
                Diagnostic& d = error(DiagCode::E4231, c.args[i]->span,
                                      std::format("this code runs on another thread and {} '{}', but {} can't be {} between threads",
                                                  e.write ? "changes" : "reads", place_text(e), "'" + ts->second.type + "'",
                                                  e.write ? "handed over" : "shared"),
                                      e.write ? "not std::sendable" : "not std::shareable");
                if (!ts->second.why.empty()) note(d, ts->second.why);
                note(d, std::format("through {}", effect_chain(lk, e)));
            }
        }
    }

    // A singleton's place that is held while something runs, by whom, and since where.
    struct Held {
        Effect      place;   // `write`: held as `mut`
        std::string by;
        Span        at;
    };

    // The singleton places a call itself holds while its function runs: the object the method is
    // called on (also through a smart pointer in it: `state.parts[0]->run()`) and reference arguments.
    std::vector<Held> held_by_call(const CallExpr& c) {
        std::vector<Held> out;
        const Symbol*     s = nullptr;
        if (c.callee->kind == ExprKind::member) s = c.callee->as<MemberExpr>().symbol;
        else if (c.callee->kind == ExprKind::path) s = c.callee->as<PathExpr>().symbol;
        const FunctionDecl* fn = s ? s->function() : nullptr;
        if (!fn) return out;
        if (c.callee->kind == ExprKind::member && !fn->is_static) {
            const auto& me     = c.callee->as<MemberExpr>();
            const Type* object = types::strip_ref(me.object->type);
            if (!(me.arrow && object && object->is(Kind::pointer))) {
                if (std::optional<Effect> p = singleton_place(*me.object)) {
                    p->write = p->write || fn->is_mut;
                    out.push_back(Held{*p, "the call", me.object->span});
                }
            }
        }
        bool typed = !fn->is_template || s->template_of;
        for (std::size_t i = 0; i < c.args.size() && i < fn->params.size(); ++i) {
            const Type* param = typed ? lower(*fn->params[i].type, s) : nullptr;
            if (!param || !(param->is(Kind::reference) || is_view(param))) continue;
            if (std::optional<Effect> p = singleton_place(*c.args[i])) {
                p->write = p->write || (param->is(Kind::reference) && param->is_mut);
                out.push_back(Held{*p, "the argument", c.args[i]->span});
            }
            for (const Effect& p : returned_parts(*c.args[i])) out.push_back(Held{p, "the argument", c.args[i]->span});
        }
        return out;
    }

    // A call touches what this function holds of a singleton: an error at the call.
    void check_call_effects(const CallExpr& c) {
        if (!frame_.state.reachable) return;
        check_thread_effects(c);
        std::vector<Held> during = held_by_call(c);
        const Symbol* called = c.callee->kind == ExprKind::member ? c.callee->as<MemberExpr>().symbol
                               : c.callee->kind == ExprKind::path ? c.callee->as<PathExpr>().symbol : nullptr;
        const FunctionDecl* body = called && (called->kind == SymbolKind::function || called->kind == SymbolKind::method) ? called->function() : nullptr;
        struct Restore { std::uint32_t& to; std::uint32_t value; ~Restore() { to = value; } } restore{evaluated_to_, evaluated_to_};
        if (body) evaluated_to_ = std::max(evaluated_to_, copied_arguments_end(c, *body, called));
        if (shares_state_ && silent_ == 0 && checks_own_code_) {
            if (std::set<std::string> calls = open_calls_of(c); !calls.empty()) {
                for (const ViewBorrow& v : frame_.views) {
                    if (view_active(v, c.span)) note_held(calls, Effect{v.root, v.path, v.exclusive}, v.at);
                }
                for (const Borrow& b : frame_.borrows) {
                    if (c.span.begin > b.decl.end && std::max(c.span.begin, evaluated_to_) < b.live_end) note_held(calls, Effect{b.root, b.path, b.exclusive}, b.decl);
                }
                for (const LoopContext& l : frame_.loops) {
                    if (l.borrowed) note_held(calls, Effect{l.borrowed, l.path, l.borrow_mut}, l.span);
                }
                for (const Held& h : during) note_held(calls, h.place, h.at);
            }
        }
        for (const auto& [e, from] : call_effects(c)) {
            auto report = [&](const Symbol* key, const std::string& holder, Span held_at, bool exclusive) {
                if (silent_ != 0 || !reported_.insert({key, c.span.begin}).second) return;
                std::string callee = summaries_.count(from) ? summaries_[from].name : "the call";
                std::string chain  = effect_chain(from, e);
                bool        given  = false;
                for (const ExprPtr& a : c.args) given = given || lambda_key(*a) == from;
                const Symbol* fn = c.callee->kind == ExprKind::member ? c.callee->as<MemberExpr>().symbol
                                   : c.callee->kind == ExprKind::path ? c.callee->as<PathExpr>().symbol : nullptr;
                bool named = fn && (fn->kind == SymbolKind::function || fn->kind == SymbolKind::method);
                if (given) {
                    callee = "the lambda given here";
                } else if (named && body_of(fn) != from) {   // a kept callable it runs
                    callee = fn->name;
                    chain  = fn->name + " -> " + chain;
                } else if (fn && !named) {                   // calling a value
                    callee = fn->name;
                }
                Diagnostic& d = error(DiagCode::E5022, c.span,
                                      std::format("'{}' {} '{}', which {} {}", callee, e.write ? "changes" : "reads", place_text(e),
                                                  holder, exclusive ? "holds as 'mut'" : "borrows"),
                                      e.write ? "changes a borrowed field" : "reads a field held as 'mut'");
                note(d, std::format("{} borrows it here", holder), held_at);
                note(d, std::format("through {}", chain));
            };
            bool done = false;   // one holder is enough to say why
            for (const ViewBorrow& v : frame_.views) {
                if (!done && v.root == e.root && view_active(v, c.span) && overlaps(v.path, e.path) && (e.write || v.exclusive)) {
                    report(v.holder, "'" + v.holder->name + "'", v.at, v.exclusive);
                    done = true;
                }
            }
            for (const Borrow& b : frame_.borrows) {
                if (!done && b.root == e.root && c.span.begin > b.decl.end && std::max(c.span.begin, evaluated_to_) < b.live_end && overlaps(b.path, e.path) &&
                    (e.write || b.exclusive)) {
                    report(b.ref, "'" + b.ref->name + "'", b.decl, b.exclusive);
                    done = true;
                }
            }
            for (const LoopContext& l : frame_.loops) {
                if (!done && l.borrowed == e.root && overlaps(l.path, e.path) && (e.write || l.borrow_mut)) {
                    report(e.root, l.var.empty() ? "the loop" : "'" + l.var + "'", l.span, l.borrow_mut);
                    done = true;
                }
            }
            for (const Held& h : during) {
                if (!done && h.place.root == e.root && overlaps(h.place.path, e.path) && (e.write || h.place.write)) {
                    report(e.root, h.by, h.at, h.place.write);
                    done = true;
                }
            }
        }
    }

    // Reading a singleton's place directly: a `mut` reference to it must not be alive.
    void singleton_read(const Symbol* root, Span span) {
        std::vector<std::string> read;
        bool                     ended = false;
        if (place_) field_path(*place_, read, ended);
        for (const Borrow& b : frame_.borrows) {
            if (b.root != root || !b.exclusive || !(span.begin > b.decl.end && span.begin < b.live_end) || !overlaps(b.path, read)) continue;
            if (silent_ != 0 || !reported_.insert({b.ref, span.begin}).second) continue;
            Effect      e{root, read, false};
            Diagnostic& d = error(DiagCode::E5023, span, std::format("'{}' is held as 'mut' by '{}'", place_text(e), b.ref->name),
                                  "borrowed mutably");
            note(d, std::format("'{}' borrows it here and is used later", b.ref->name), b.decl);
        }
        for (const ViewBorrow& v : frame_.views) {
            if (v.root == root && v.exclusive && view_active(v, span) && overlaps(v.path, read)) view_conflict(v, span, "read");
        }
    }

    // A local made from a call that hands lambdas to other code (`std::thread::spawn`,
    // `pool.spawn`): it keeps what those lambdas touch of the singletons borrowed until it is
    // joined or destroyed. A local that is a reference or view into a singleton borrows its place.
    void hold_singletons(const Symbol* holder, const Expr& value, Span at) {
        int  depth  = holder_depth_.contains(holder) ? holder_depth_[holder] : frame_.depth;
        bool to_end = held_to_scope_end(holder);
        if (value.kind == ExprKind::call) {
            for (const auto& [e, from] : call_effects(value.as<CallExpr>())) {
                bool lambda = false;
                for (const ExprPtr& a : value.as<CallExpr>().args) lambda = lambda || lambda_key(*a) == from;
                if (!lambda) continue;
                frame_.views.push_back(ViewBorrow{holder, e.root, e.write, at, to_end, depth, e.path});
            }
        }
        if (is_view(types::strip_ref(holder->type))) {
            if (std::optional<Effect> p = singleton_place(value)) {
                frame_.views.push_back(ViewBorrow{holder, p->root, p->write, at, to_end, depth, p->path});
            }
            for (const Effect& p : returned_parts(value)) frame_.views.push_back(ViewBorrow{holder, p.root, p.write, at, to_end, depth, p.path});
        }
    }

    // The places the view that a call returns is made of, when its function made it of several.
    std::vector<Effect> returned_parts(const Expr& value) {
        const Expr* made = &value;
        while (made->kind == ExprKind::unary && (made->as<UnaryExpr>().op == UnaryOp::move || made->as<UnaryExpr>().op == UnaryOp::mut_marker)) {
            made = made->as<UnaryExpr>().operand.get();
        }
        if (const Symbol* f = called_function(*made)) {
            if (auto it = summaries_.find(body_of(f)); it != summaries_.end()) return it->second.returns_parts;
        }
        return {};
    }

    sema::Program&                         program_;
    DiagnosticEngine&                      diags_;
    types::TypeContext&                    tc_;
    Module*                                module_ = nullptr;
    bool                                   checks_own_code_ = true;   // `module_` is compiled into this binary
    const std::map<const Symbol*, const types::Type*>* cur_subst_ = nullptr;   // of the instance being walked
    FunctionFrame                          frame_;
    int                                    silent_ = 0;
    Diagnostic                             scratch_{DiagCode::E5001, Severity::error, {}, {}, {}, {}};
    std::set<std::pair<const Symbol*, std::uint32_t>> reported_;
    std::map<const Symbol*, Copy>          copy_memo_;
    std::map<const Symbol*, bool>          view_memo_;
    Symbol                                 this_root_;   // stands for `this` in root_of()
    // The place each binding of a match on a place refers into (`match (mut slot.window) { std::some(w) => ... }`)
    std::unordered_map<const Symbol*, const Expr*> binding_places_;
    // What each local was made from (`T x = init;`), for a view that is returned by name
    std::unordered_map<const Symbol*, const Expr*> local_inits_;
};

} // namespace

void check_ownership(sema::Program& program, DiagnosticEngine& diags) {
    if (!program.types) return;
    Ownership(program, diags).run();
}

} // namespace edax
