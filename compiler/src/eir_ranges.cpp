// EIR: check removal (docs/compiler/eir.md, "Check removal"). A forward dataflow analysis gives
// each integer and bool local an interval at every point: assignments compute it, the branches
// refine it on each side (`i < n` makes `i` at most n's upper bound minus one), loop heads widen
// it after a few rounds so the analysis ends. An assert whose condition is true for every value
// left is removed.

#include "edax/compile_time.hpp"
#include "edax/eir.hpp"
#include "edax/symbols.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <functional>
#include <optional>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace edax::eir {

bool holds_no_references(const types::Type* t, int depth) {
    if (!t || depth > 8) return false;
    switch (t->kind) {
    case types::Kind::int_: case types::Kind::float_: case types::Kind::bool_: case types::Kind::char_: case types::Kind::static_str:
    case types::Kind::vector: case types::Kind::mask: case types::Kind::void_:
        return true;
    case types::Kind::array: return holds_no_references(t->inner, depth + 1);
    case types::Kind::tuple:
        return std::all_of(t->args.begin(), t->args.end(), [&](const types::Type* e) { return holds_no_references(e, depth + 1); });
    case types::Kind::user: {
        const sema::Symbol* s = t->symbol;
        if (!s || !s->decl || (s->kind != sema::SymbolKind::struct_ && s->kind != sema::SymbolKind::class_)) return false;
        if (s->decl->as<ast::TypeDecl>().is_view) return false;
        return std::all_of(s->template_args.begin(), s->template_args.end(),
                           [&](const types::Type* a) { return holds_no_references(a, depth + 1); });
    }
    default: return false;
    }
}

namespace {

using types::Kind;
using ct::i128;

struct Range {
    i128 lo = 0;
    i128 hi = -1;   // lo > hi: nothing (an unreached point)

    [[nodiscard]] bool single() const { return lo == hi; }
    bool operator==(const Range&) const = default;
};

// Integers up to 64 bits and bools: their arithmetic is exact in 128 bits.
bool trackable(const types::Type* t) { return t && ((t->is_integer() && t->bits <= 64) || t->is(Kind::bool_)); }

Range full(const types::Type* t) {
    if (t->is(Kind::bool_)) return {0, 1};
    if (t->is_signed) return {-(i128{1} << (t->bits - 1)), (i128{1} << (t->bits - 1)) - 1};
    return {0, (i128{1} << t->bits) - 1};
}

bool within(const Range& r, const Range& bounds) { return r.lo >= bounds.lo && r.hi <= bounds.hi; }

// Operands of at most 64 bits: the products fit in 128.
Range product(Range a, Range b) {
    i128 c[] = {a.lo * b.lo, a.lo * b.hi, a.hi * b.lo, a.hi * b.hi};
    return {*std::min_element(c, c + 4), *std::max_element(c, c + 4)};
}

// A computed interval, or the type's whole range when the result may not fit (it wraps, or panics).
Range fit(Range r, const types::Type* t) { return within(r, full(t)) ? r : full(t); }

std::optional<i128> constant_value(const Constant& c) {
    const types::Type* t = c.type;
    if (!trackable(t)) return std::nullopt;
    u128 bits = c.bits;
    if (c.expr) {
        if (c.expr->constant && c.expr->constant->kind == ct::Value::Kind::integer) {
            bits = c.expr->constant->integer;
        } else if (c.expr->constant && c.expr->constant->kind == ct::Value::Kind::boolean) {
            return c.expr->constant->boolean ? 1 : 0;
        } else if (c.expr->kind == ast::ExprKind::int_literal) {
            bits = c.expr->as<ast::LiteralExpr>().int_value;
        } else if (c.expr->kind == ast::ExprKind::unary && c.expr->as<ast::UnaryExpr>().operand->kind == ast::ExprKind::int_literal) {
            return -static_cast<i128>(c.expr->as<ast::UnaryExpr>().operand->as<ast::LiteralExpr>().int_value);
        } else {
            return std::nullopt;
        }
    }
    if (t->is(Kind::bool_)) return (bits & 1) ? 1 : 0;
    u128 mask = (u128{1} << t->bits) - 1;
    bits &= mask;
    if (t->is_signed && ((bits >> (t->bits - 1)) & 1)) return static_cast<i128>(bits) - (i128{1} << t->bits);
    return static_cast<i128>(bits);
}

// An operand a comparison can refine: a tracked local, or a constant.
struct Simple {
    bool    local = false;
    LocalId id    = 0;
    i128    value = 0;
    bool operator==(const Simple&) const = default;
};

struct Comparison {
    TokenKind op;
    Simple    a, b;
    bool operator==(const Comparison&) const = default;
};

// A value that relations can name: a tracked local (`root`, no fields), or a stable place, one
// that only changes when its root takes a new value as a whole: a field of what an immutable
// reference parameter refers to (`(*_1).count`, `deref`), or of a local whose parts are never
// written, lent mutably or moved (`_1.count`). The aliasing rule keeps the object of a `T&` as it
// is during the call.
struct Key {
    LocalId                          root  = 0;
    bool                             deref = false;
    std::vector<const sema::Symbol*> fields;
    auto operator<=>(const Key&) const = default;
};

// The root of the key of constants: a constant `c` is the term `constant + c`.
constexpr LocalId constant_root = ~LocalId{0};

// A key as the analysis keeps it: its index in the analysis's table of keys.
using KeyId = std::uint32_t;

// A key plus a number: `i + 1` (the `.0` of a CheckedAdd that didn't overflow), `n - 1`, `5`.
struct Term {
    KeyId key    = 0;
    i128  offset = 0;
    bool operator==(const Term&) const = default;
};

// `a op b` over terms, for a bool local.
struct Relation {
    TokenKind op;
    Term      a, b;
    bool operator==(const Relation&) const = default;
};

// A value that copies share until one of them changes it. Used by one thread only.
template <typename T>
class Shared {
public:
    Shared() = default;
    Shared(const Shared& other) : box_(other.box_) {
        if (box_) ++box_->users;
    }
    Shared(Shared&& other) noexcept : box_(std::exchange(other.box_, nullptr)) {}
    Shared& operator=(Shared other) noexcept {
        std::swap(box_, other.box_);
        return *this;
    }
    ~Shared() {
        if (box_ && --box_->users == 0) delete box_;
    }

    const T& operator*() const {
        static const T none{};
        return box_ ? box_->value : none;
    }
    const T* operator->() const { return &**this; }

    T& edit() {
        if (!box_) box_ = new Box{};
        else if (box_->users > 1) *this = Shared(new Box{1, box_->value});
        return box_->value;
    }

    // Whether both are the same object: nothing changed since one was copied from the other.
    bool is(const Shared& other) const { return box_ == other.box_; }

private:
    struct Box {
        unsigned users = 1;
        T        value{};
    };
    explicit Shared(Box* box) : box_(box) {}
    Box* box_ = nullptr;
};

// What is known of one local.
struct Slot {
    Range                     value;        // a tracked one
    Range                     wrapped;      // a pair: `.0` of a CheckedAdd
    Range                     overflow;     // a pair: `.1`
    std::optional<Comparison> comparison;   // a bool: what it was computed from
    std::optional<Relation>   relation;     // a bool: the same over keys
    std::optional<Term>       same;         // a tracked one: the term it equals; a pair: its `.0`
    std::optional<KeyId>      refers;       // a reference: the stable object it refers to

    bool has_facts() const { return comparison || relation || same || refers; }
};

// What is known at one program point. There is a state per block, and most blocks change little: the slots are
// shared in groups between the states, so copying and joining states of a large function is cheap.
class State {
public:
    using Less = std::map<std::pair<KeyId, KeyId>, i128>;

    bool         reached = false;
    Shared<Less> less;   // (a, b) -> g: a + g < b holds

    void resize(std::size_t slots) {
        groups_.resize((slots + group_size - 1) / group_size);
        facts_.assign(slots / 64 + 1, 0);
    }

    const Slot& operator[](std::size_t i) const { return (*groups_[i / group_size])[i % group_size]; }
    Slot&       edit(std::size_t i) { return groups_[i / group_size].edit()[i % group_size]; }
    // The same, to set one of the slot's facts (all but its ranges).
    Slot& edit_facts(std::size_t i) {
        facts_[i / 64] |= std::uint64_t{1} << (i % 64);
        return edit(i);
    }

    // Calls f(i) for every slot with facts; f may drop some.
    template <typename F>
    void each_with_facts(F f) {
        for (std::size_t word = 0; word < facts_.size(); ++word) {
            for (std::uint64_t left = facts_[word]; left; left &= left - 1) {
                std::uint64_t bit = left & (~left + 1);
                std::size_t   i   = word * 64 + static_cast<std::size_t>(std::countr_zero(left));
                f(i);
                if (!(*this)[i].has_facts()) facts_[word] &= ~bit;
            }
        }
    }

    // Whether slot i can't differ from `other`'s: neither state changed anything near it.
    bool shares(const State& other, std::size_t i) const { return groups_[i / group_size].is(other.groups_[i / group_size]); }

    static constexpr std::size_t group_size = 16;

private:
    std::vector<Shared<std::array<Slot, group_size>>> groups_;
    std::vector<std::uint64_t>                        facts_;   // a bit per slot that may have facts
};

// --- effects --------------------------------------------------------------------------------------

// A part of a root that a reference or raw pointer may point into: `field` null for the whole of it.
struct Origin {
    LocalId             root  = 0;
    const sema::Symbol* field = nullptr;
    auto operator<=>(const Origin&) const = default;
};

bool indirect(const types::Type* t) { return t && (t->is(Kind::reference) || t->is(Kind::pointer)); }

// Whether a builtin's AST code, which reads `r.reads` by name, can't keep a reference to any of them
// after statement `st`: its result is dropped or holds none, and no local it reads can store one
// (references themselves are never rebound). Then what it reads is changed there at most.
bool builtin_contained(const Function& f, const Statement& st) {
    const Rvalue& r = st.value;
    if (st.kind == Statement::Kind::assign) {
        if (st.place.global || !st.place.projections.empty() || !holds_no_references(f.locals[st.place.local].type)) return false;
    } else if (st.kind != Statement::Kind::eval) {
        return false;
    }
    for (LocalId l : r.reads) {
        const types::Type* t = f.locals[l].type;
        if (!t->is(Kind::reference) && !holds_no_references(t)) return false;
    }
    return true;
}

// Where each reference and raw pointer local of a function may point, relative to its roots (the
// locals whose objects an analysis follows): flow-insensitive, to a fixed point. `&r.items`, a
// pointer made from it (`p.offset(i)`) and what a call returns that its effects say may point into
// an argument all point into the root; a pointer read out of an object (`(*_1).data`) points
// elsewhere (the heap), and so does a reference read out of one.
class Origins {
public:
    using Set = std::set<Origin>;

    Origins(const Function& f, std::function<bool(LocalId)> is_root, types::TypeContext* tc)
        : f_(f), is_root_(std::move(is_root)), tc_(tc), of_(f.locals.size()) {
        for (LocalId l = 1; l < f_.locals.size(); ++l) {
            if (is_root_(l) && indirect(f_.locals[l].type)) of_[l].insert(Origin{l, nullptr});
        }
        for (bool changed = true; changed;) {
            changed = false;
            for (const Block& b : f_.blocks) {
                for (const Statement& st : b.statements) {
                    if (st.kind != Statement::Kind::assign || st.place.global || !st.place.projections.empty()) continue;
                    LocalId l = st.place.local;
                    if (!indirect(f_.locals[l].type) || is_root_(l)) continue;
                    for (const Origin& o : value(st.value)) changed = of_[l].insert(o).second || changed;
                }
            }
        }
    }

    // The effects of calling the function `r` calls, or null.
    const Effects* callee(const Rvalue& r) const {
        if (!tc_ || r.kind != Rvalue::Kind::call || !r.callee || r.lambda || r.dispatch != Rvalue::Dispatch::direct) return nullptr;
        return effects_of(r.callee, *tc_);
    }

    // What `&p` points into.
    Set place(const Place& p) const {
        if (p.global) return {};
        LocalId            l = p.local;
        const types::Type* t = f_.locals[l].type;
        std::size_t        i = 0;
        Set                base;
        if (!indirect(t)) {
            if (!is_root_(l)) return {};
            base.insert(Origin{l, nullptr});
        } else {
            if (p.projections.empty() || p.projections[0].kind != Projection::Kind::deref) return {};
            base = of_[l];
            i    = 1;
        }
        if (base.empty()) return {};
        const sema::Symbol* field = nullptr;
        bool                whole = i == p.projections.size();
        for (std::size_t k = i; k < p.projections.size(); ++k) {
            const Projection& pr = p.projections[k];
            if (pr.kind == Projection::Kind::deref) return {};   // through what the object holds: elsewhere
            if (k == i && pr.kind == Projection::Kind::field) field = pr.field;
        }
        if (whole) return base;
        Set out;
        for (Origin o : base) {
            if (!o.field) o.field = field;
            out.insert(o);
        }
        return out;
    }

    // What the value of operand `o` (a reference or raw pointer) points into.
    Set operand(const Operand& o) const {
        if (o.kind == Operand::Kind::constant) return {};
        if (o.kind == Operand::Kind::ref) return place(o.place);
        if (o.place.global || !o.place.projections.empty() || !indirect(o.type())) return {};
        return of_[o.place.local];
    }

    // Whether operand `o` lends what it points into mutably.
    static bool lends_mut(const Operand& o) {
        if (o.kind == Operand::Kind::constant) return false;
        const types::Type* t = o.type();
        return indirect(t) && t->is_mut;
    }

    // What the value `r` (a reference or raw pointer) points into.
    Set value(const Rvalue& r) const {
        Set out;
        if (r.kind == Rvalue::Kind::call) {
            const Effects* e = callee(r);
            for (std::size_t j = 0; j < r.operands.size(); ++j) {
                std::size_t param = j + 1;
                if (e && (param >= e->params.size() || !e->params[param].result_into)) continue;
                Set s = operand(r.operands[j]);
                out.insert(s.begin(), s.end());
            }
            return out;
        }
        for (const Operand& o : r.operands) {
            Set s = operand(o);
            out.insert(s.begin(), s.end());
        }
        return out;
    }

    // What statement `st` may change of the roots: (root, field), field null for any part. Also
    // what a value lends where it can't be followed (a closure, a struct, the AST's own code):
    // `escapes`.
    void writes(const Statement& st, std::vector<Origin>& out, std::vector<Origin>* escapes) const {
        auto all_of = [&](const Set& s, std::vector<Origin>& into) {
            for (Origin o : s) into.push_back(o);
        };
        bool part = (st.kind == Statement::Kind::assign && !st.place.global && !st.place.projections.empty()) ||
                    (st.kind == Statement::Kind::drop && !st.place.global);
        if (part) {
            Place target = st.place;
            if (st.kind == Statement::Kind::assign || !target.projections.empty()) {
                // what the place is part of: `&target`
                all_of(place(target), out);
            }
        }
        if (st.kind != Statement::Kind::assign && st.kind != Statement::Kind::eval) return;
        const Rvalue& r = st.value;
        for (LocalId l : r.reads) {   // the AST code may change it through whatever it is
            Set s = is_root_(l) && !indirect(f_.locals[l].type) ? Set{Origin{l, nullptr}} : of_[l];
            bool contained = builtin_contained(f_, st);
            for (Origin o : s) {
                o.field = nullptr;
                out.push_back(o);
                if (escapes && !contained) escapes->push_back(o);
            }
        }
        if (r.kind == Rvalue::Kind::call) {
            const Effects* e = callee(r);
            for (std::size_t j = 0; j < r.operands.size(); ++j) {
                const Operand& o = r.operands[j];
                if (!lends_mut(o)) continue;
                Set s = operand(o);
                if (s.empty()) continue;
                std::size_t param = j + 1;
                if (!e || param >= e->params.size() || e->params[param].all) {
                    all_of(s, out);
                    continue;
                }
                for (Origin x : s) {
                    if (x.field) {
                        if (!e->params[param].fields.empty()) out.push_back(x);
                        continue;
                    }
                    for (const sema::Symbol* fld : e->params[param].fields) out.push_back(Origin{x.root, fld});
                }
            }
            return;
        }
        if (r.kind == Rvalue::Kind::use || r.kind == Rvalue::Kind::cast) return;   // a reference or pointer copied: followed
        bool held = r.kind == Rvalue::Kind::aggregate || r.kind == Rvalue::Kind::tuple || r.kind == Rvalue::Kind::list ||
                    r.kind == Rvalue::Kind::closure || r.kind == Rvalue::Kind::callable || r.kind == Rvalue::Kind::alternative ||
                    r.kind == Rvalue::Kind::convert || r.kind == Rvalue::Kind::format_args || r.kind == Rvalue::Kind::resume;
        for (const Operand& o : r.operands) {
            if (!lends_mut(o)) continue;
            Set s = operand(o);
            for (Origin x : s) {
                out.push_back(Origin{x.root, nullptr});
                if (held && escapes) escapes->push_back(Origin{x.root, nullptr});
            }
        }
    }

    const Set& of(LocalId l) const { return of_[l]; }

private:
    const Function&               f_;
    std::function<bool(LocalId)>  is_root_;
    types::TypeContext*           tc_;
    std::vector<Set>              of_;
};

TokenKind negated(TokenKind op) {
    switch (op) {
    case TokenKind::less: return TokenKind::greater_eq;
    case TokenKind::less_eq: return TokenKind::greater;
    case TokenKind::greater: return TokenKind::less_eq;
    case TokenKind::greater_eq: return TokenKind::less;
    case TokenKind::eq_eq: return TokenKind::bang_eq;
    case TokenKind::bang_eq: return TokenKind::eq_eq;
    default: return TokenKind::error;
    }
}

// 1, 0, or both, for `a op b` over the intervals.
Range decide(TokenKind op, Range a, Range b) {
    auto known = [](bool yes, bool no) { return yes ? Range{1, 1} : no ? Range{0, 0} : Range{0, 1}; };
    switch (op) {
    case TokenKind::less: return known(a.hi < b.lo, a.lo >= b.hi);
    case TokenKind::less_eq: return known(a.hi <= b.lo, a.lo > b.hi);
    case TokenKind::greater: return known(a.lo > b.hi, a.hi <= b.lo);
    case TokenKind::greater_eq: return known(a.lo >= b.hi, a.hi < b.lo);
    case TokenKind::eq_eq: return known(a.single() && b.single() && a.lo == b.lo, a.hi < b.lo || b.hi < a.lo);
    case TokenKind::bang_eq: return known(a.hi < b.lo || b.hi < a.lo, a.single() && b.single() && a.lo == b.lo);
    default: return {0, 1};
    }
}

class Analysis {
public:
    Analysis(Function& f, types::TypeContext* tc) : f_(f), tc_(tc) {}

    void run() {
        find_tracked();
        if (f_.blocks.empty() || !has_checks()) return;
        solve();
        remove();
        remove_unread();
    }

private:
    Function&           f_;
    types::TypeContext* tc_ = nullptr;
    std::optional<Origins> origins_;   // where references and pointers point, relative to the stable objects
    std::vector<Key>         keys_;      // the keys met, by KeyId
    std::map<Key, KeyId>     key_ids_;
    std::vector<bool>   tracked_;   // an integer or bool local whose address is never taken
    std::vector<bool>   pair_;      // a CheckedAdd pair whose elements are only read
    std::vector<bool>   stable_;    // a parameter whose object (or value) doesn't change: see Key
    // The locals a State keeps something for (tracked, pairs, references), and where: a State
    // has one slot per such local.
    std::vector<LocalId>      kept_;
    std::vector<std::int32_t> slot_;   // per local: its index in kept_, or -1

    std::size_t at(LocalId l) const { return static_cast<std::size_t>(slot_[l]); }
    std::vector<State>  in_;
    std::vector<int>    visits_;
    std::vector<int>    joins_;     // per block: how many edges come in (the entry counts for block 0)

    bool has_checks() const {
        for (const Block& b : f_.blocks) {
            for (const Statement& st : b.statements) {
                if (st.kind == Statement::Kind::assert_ || st.kind == Statement::Kind::check) return true;
            }
        }
        return false;
    }

    KeyId intern(const Key& k) {
        auto [it, added] = key_ids_.try_emplace(k, static_cast<KeyId>(keys_.size()));
        if (added) keys_.push_back(k);
        return it->second;
    }

    LocalId root_of(KeyId k) const { return keys_[k].root; }

    // --- which locals ---------------------------------------------------------------------------

    void find_tracked() {
        std::size_t n = f_.locals.size();
        tracked_.assign(n, false);
        pair_.assign(n, false);
        for (LocalId l = 0; l < n; ++l) {
            const types::Type* t = f_.locals[l].type;
            tracked_[l]          = l != 0 && trackable(t);
            pair_[l]             = t && t->is(Kind::tuple) && t->args.size() == 2 && trackable(t->args[0]);
        }
        stable_.assign(n, false);
        // A generator or resumable runs across calls: its caller may change things between them.
        // A value local counts too: a new value of it as a whole forgets what was known (forget_relations).
        for (LocalId l = 1; l < n && !f_.is_generator && !f_.is_resumable; ++l) {
            const types::Type* t = f_.locals[l].type;
            bool reference = t && t->is(Kind::reference);
            stable_[l] = t && !(reference && l > f_.param_count) && !t->is(Kind::pointer);
        }
        auto see_place = [&](const Place& p, bool address) {
            if (p.global) return;
            bool element = p.projections.size() == 1 && p.projections[0].kind == Projection::Kind::element;
            if (address || !p.projections.empty()) tracked_[p.local] = false;
            if (address || (!p.projections.empty() && !element)) pair_[p.local] = false;
        };
        auto see_operand = [&](const Operand& o) {
            if (o.kind == Operand::Kind::constant) return;
            see_place(o.place, o.kind == Operand::Kind::ref);
            // A raw pointer to it may change it anywhere later; a `mut` reference only where it
            // is used (a call that changes it, a write through it: see Origins), unless it is
            // kept in a value (escapes, below).
            bool pointer = o.kind == Operand::Kind::ref && (!o.ref_type || !o.ref_type->is(Kind::reference));
            if (!o.place.global && pointer) stable_[o.place.local] = false;
            if (!o.place.global && o.kind == Operand::Kind::move) stable_[o.place.local] = false;
        };
        for (const Block& b : f_.blocks) {
            for (const Statement& s : b.statements) {
                for (const Operand& o : s.value.operands) see_operand(o);
                // The AST code reads (and may change) it: nothing is assumed of its value; of its
                // parts, nothing after that statement (Origins), or nowhere when it may keep a
                // reference to it.
                bool contained = builtin_contained(f_, s);
                for (LocalId l : s.value.reads) {
                    tracked_[l] = false;
                    if (!contained) stable_[l] = false;
                }
                bool drop = s.kind == Statement::Kind::drop;
                if (s.kind == Statement::Kind::assign || drop) see_place(s.place, drop);
                // A part written: forgotten there (kill), not everywhere.
            }
            if (b.terminator.kind == Terminator::Kind::branch) see_operand(b.terminator.condition);
        }
        // Where references and pointers point, and what goes where it can't be followed.
        std::vector<bool> root = stable_;
        origins_.emplace(f_, [root](LocalId l) { return l < root.size() && root[l]; }, tc_);
        for (const Block& b : f_.blocks) {
            for (const Statement& st : b.statements) {
                std::vector<Origin> written, escapes;
                origins_->writes(st, written, &escapes);
                for (const Origin& x : escapes) stable_[x.root] = false;
            }
        }
        kept_.clear();
        slot_.assign(n, -1);
        for (LocalId l = 0; l < n; ++l) {
            const types::Type* t = f_.locals[l].type;
            if (!tracked_[l] && !pair_[l] && !(t && t->is(Kind::reference))) continue;
            slot_[l] = static_cast<std::int32_t>(kept_.size());
            kept_.push_back(l);
        }
    }

    State entry() {
        State s;
        s.reached = true;
        s.resize(kept_.size());
        for (LocalId l : kept_) {
            if (tracked_[l]) s.edit(at(l)).value = full(f_.locals[l].type);
            if (pair_[l]) {
                s.edit(at(l)).wrapped  = full(f_.locals[l].type->args[0]);
                s.edit(at(l)).overflow = {0, 1};
            }
        }
        return s;
    }

    // --- values ---------------------------------------------------------------------------------

    std::optional<Range> range(const State& s, const Operand& o) {
        if (o.kind == Operand::Kind::constant) {
            std::optional<i128> v = constant_value(o.constant);
            if (v) return Range{*v, *v};
            return std::nullopt;
        }
        if (o.kind == Operand::Kind::ref || o.place.global) return std::nullopt;
        LocalId l = o.place.local;
        if (o.place.projections.empty() && tracked_[l]) return s[at(l)].value;
        if (pair_[l] && o.place.projections.size() == 1 && o.place.projections[0].kind == Projection::Kind::element) {
            return o.place.projections[0].index == 0 ? s[at(l)].wrapped : s[at(l)].overflow;
        }
        if (trackable(o.type())) return full(o.type());
        return std::nullopt;
    }

    std::optional<Simple> simple(const Operand& o) {
        if (o.kind == Operand::Kind::constant) {
            std::optional<i128> v = constant_value(o.constant);
            if (v) return Simple{false, 0, *v};
            return std::nullopt;
        }
        bool whole = o.kind != Operand::Kind::ref && !o.place.global && o.place.projections.empty();
        if (!whole || !tracked_[o.place.local]) return std::nullopt;
        return Simple{true, o.place.local, 0};
    }

    Range evaluate(const State& s, const Rvalue& r, const types::Type* t) {
        auto arg = [&](std::size_t i) { return range(s, r.operands[i]); };
        switch (r.kind) {
        case Rvalue::Kind::use: {
            std::optional<Range> a = arg(0);
            return a ? fit(*a, t) : full(t);
        }
        case Rvalue::Kind::cast: {
            std::optional<Range> a = arg(0);
            return a ? fit(*a, t) : full(t);
        }
        case Rvalue::Kind::unary: {
            std::optional<Range> a = arg(0);
            if (!a) return full(t);
            if (r.unary_op == ast::UnaryOp::logical_not) return {1 - a->hi, 1 - a->lo};
            if (r.unary_op == ast::UnaryOp::negate && r.operand_type && r.operand_type->is_integer()) return fit({-a->hi, -a->lo}, t);
            return full(t);
        }
        case Rvalue::Kind::binary: {
            std::optional<Range> a = arg(0), b = arg(1);
            if (!a || !b) return full(t);
            return binary(r.op, *a, *b, t);
        }
        default: return full(t);
        }
    }

    Range binary(TokenKind op, Range a, Range b, const types::Type* t) {
        switch (op) {
        case TokenKind::less:
        case TokenKind::less_eq:
        case TokenKind::greater:
        case TokenKind::greater_eq:
        case TokenKind::eq_eq:
        case TokenKind::bang_eq: return decide(op, a, b);
        case TokenKind::plus:
        case TokenKind::plus_percent: return fit({a.lo + b.lo, a.hi + b.hi}, t);
        case TokenKind::minus:
        case TokenKind::minus_percent: return fit({a.lo - b.hi, a.hi - b.lo}, t);
        case TokenKind::star:
        case TokenKind::star_percent: return fit(product(a, b), t);
        case TokenKind::slash:
            if (b.lo > 0 || b.hi < 0) {   // C's truncation: the extremes are at the corners
                i128 c[] = {a.lo / b.lo, a.lo / b.hi, a.hi / b.lo, a.hi / b.hi};
                return fit({*std::min_element(c, c + 4), *std::max_element(c, c + 4)}, t);
            }
            return full(t);
        case TokenKind::percent:
            if (a.lo >= 0 && b.lo > 0) return {0, std::min(a.hi, b.hi - 1)};
            return full(t);
        case TokenKind::amp:
            if (a.lo >= 0 && b.lo >= 0) return {0, std::min(a.hi, b.hi)};
            return full(t);
        case TokenKind::shr:
            if (a.lo >= 0 && b.lo >= 0) return {0, a.hi};
            return full(t);
        default: return full(t);
        }
    }

    // --- relations ----------------------------------------------------------------------------

    // Whether `t`'s bytes may change through an immutable reference (@std::interior_mutable).
    static bool interior_mutable(const types::Type* t) {
        if (!t || !t->is(Kind::user) || !t->symbol) return false;
        for (const sema::Symbol* s = t->symbol; s; s = s->template_of) {
            if (s->decl && sema::find_annotation(s->decl->annotations, "std::interior_mutable")) return true;
        }
        return false;
    }

    // The term of a whole tracked local's value: what it equals, or itself.
    Term term_of(const State& s, LocalId l) {
        if (s[at(l)].same) return *s[at(l)].same;
        return Term{intern(Key{l, false, {}}), 0};
    }

    // The stable object or value `p` names, if it is one (then `object` says whether it may be a
    // struct: a reference's target), or a tracked local.
    std::optional<KeyId> key_of(const State& s, const Place& p) {
        std::optional<Key> k = key_place(s, p);
        if (!k) return std::nullopt;
        return intern(*k);
    }

    std::optional<Key> key_place(const State& s, const Place& p) {
        if (p.global) return std::nullopt;
        LocalId l = p.local;
        if (p.projections.empty()) {
            if (stable_[l] && !f_.locals[l].type->is(Kind::reference)) return Key{l, false, {}};
            return std::nullopt;
        }
        Key         k;
        std::size_t first = 0;
        const types::Type* object = f_.locals[l].type;
        if (p.projections[0].kind == Projection::Kind::deref) {
            if (!object->is(Kind::reference)) return std::nullopt;
            if (s[at(l)].refers) k = keys_[*s[at(l)].refers];
            else if (stable_[l] && (!object->is_mut || l <= f_.param_count)) k = Key{l, true, {}};
            else return std::nullopt;
            object = p.projections[0].type;
            first  = 1;
        } else if (stable_[l] && !object->is(Kind::reference)) {
            k = Key{l, false, {}};
        } else {
            return std::nullopt;
        }
        for (std::size_t i = first; i < p.projections.size(); ++i) {
            const Projection& pr = p.projections[i];
            if (pr.kind != Projection::Kind::field || !pr.field || interior_mutable(object)) return std::nullopt;
            k.fields.push_back(pr.field);
            object = pr.type;
        }
        if (interior_mutable(object)) return std::nullopt;
        return k;
    }

    // The term an integer operand is: a constant, a tracked local, the `.0` of a pair that
    // remembers its term, a stable place.
    std::optional<Term> term_of(const State& s, const Operand& o) {
        if (!trackable(o.type()) || o.type()->is(Kind::bool_)) return std::nullopt;
        if (o.kind == Operand::Kind::constant) {
            std::optional<i128> v = constant_value(o.constant);
            if (!v) return std::nullopt;
            return Term{intern(Key{constant_root, false, {}}), *v};
        }
        if (o.kind != Operand::Kind::copy && o.kind != Operand::Kind::move) return std::nullopt;
        const Place& p = o.place;
        if (p.global) return std::nullopt;
        if (p.projections.empty() && tracked_[p.local]) return term_of(s, p.local);
        if (pair_[p.local] && p.projections.size() == 1 && p.projections[0].kind == Projection::Kind::element &&
            p.projections[0].index == 0) {
            return s[at(p.local)].same;
        }
        std::optional<KeyId> k = key_of(s, p);
        if (!k) return std::nullopt;
        return Term{*k, 0};
    }

    // Drops the entries of `less` whose keys match.
    template <typename F>
    static void forget_less(State& s, F mentions) {
        auto matches = [&](const auto& entry) { return mentions(entry.first.first) || mentions(entry.first.second); };
        if (std::any_of(s.less->begin(), s.less->end(), matches)) std::erase_if(s.less.edit(), matches);
    }

    // `l` takes a new value: what named its old one goes.
    void forget(State& s, LocalId l) {
        auto mentions = [&](KeyId k) { return root_of(k) == l; };
        forget_less(s, mentions);
        std::size_t own = slot_[l] >= 0 ? at(l) : ~std::size_t{0};
        s.each_with_facts([&](std::size_t i) {
            const Slot& k        = s[i];
            const auto& c        = k.comparison;
            bool        compares = c && (i == own || (c->a.local && c->a.id == l) || (c->b.local && c->b.id == l));
            bool        same     = k.same && (i == own || mentions(k.same->key));
            bool        refers   = k.refers && (i == own || mentions(*k.refers));
            bool        relates  = k.relation && (i == own || mentions(k.relation->a.key) || mentions(k.relation->b.key));
            if (!compares && !same && !refers && !relates) return;
            Slot& e = s.edit(i);
            if (compares) e.comparison.reset();
            if (same) e.same.reset();
            if (refers) e.refers.reset();
            if (relates) e.relation.reset();
        });
    }

    // The largest g known with `a + g < b`, directly or through one key in between.
    std::optional<i128> gap(const State& s, KeyId a, KeyId b) {
        std::optional<i128> best;
        auto offer = [&](i128 g) { best = best ? std::max(*best, g) : g; };
        const State::Less& less = *s.less;
        if (auto it = less.find({a, b}); it != less.end()) offer(it->second);
        for (auto it = less.lower_bound({a, KeyId{0}}); it != less.end() && it->first.first == a; ++it) {
            if (auto second = less.find({it->first.second, b}); second != less.end()) offer(it->second + second->second + 1);
        }
        return best;
    }

    // Whether `x < y` is known.
    bool known_less(const State& s, const Term& x, const Term& y) {
        if (x.key == y.key) return x.offset < y.offset;
        std::optional<i128> g = gap(s, x.key, y.key);   // x.key + g < y.key
        return g && *g >= x.offset - y.offset;
    }

    bool known_less_eq(const State& s, Term x, const Term& y) {
        x.offset -= 1;
        return known_less(s, x, y);
    }

    // `x < y` (or `x <= y`, `strict` false) holds from here on.
    void learn(State& s, const Term& x, const Term& y, bool strict) {
        if (x.key == y.key) return;
        i128 g = x.offset - y.offset - (strict ? 0 : 1);
        if (auto it = s.less->find({x.key, y.key}); it != s.less->end() && it->second >= g) return;
        s.less.edit().insert_or_assign({x.key, y.key}, g);
    }

    // Whether `a op b` is known from the relations: 1, 0, or both.
    Range known_by_relations(const State& s, const Relation& r) {
        auto known = [](bool yes, bool no) { return yes ? Range{1, 1} : no ? Range{0, 0} : Range{0, 1}; };
        const Term& a = r.a;
        const Term& b = r.b;
        switch (r.op) {
        case TokenKind::less: return known(known_less(s, a, b), known_less_eq(s, b, a));
        case TokenKind::less_eq: return known(known_less_eq(s, a, b), known_less(s, b, a));
        case TokenKind::greater: return known(known_less(s, b, a), known_less_eq(s, a, b));
        case TokenKind::greater_eq: return known(known_less_eq(s, b, a), known_less(s, a, b));
        case TokenKind::eq_eq: return known(false, known_less(s, a, b) || known_less(s, b, a));
        case TokenKind::bang_eq: return known(known_less(s, a, b) || known_less(s, b, a), false);
        default: return {0, 1};
        }
    }

    void relate(State& s, LocalId l, const Rvalue& r) {
        if (pair_[l] && r.kind == Rvalue::Kind::checked && (r.op == TokenKind::plus || r.op == TokenKind::minus)) {
            // Its `.0` is read only after the assert that it didn't overflow: exact.
            std::optional<Term> a = term_of(s, r.operands[0]), b = term_of(s, r.operands[1]);
            bool a_constant = a && root_of(a->key) == constant_root, b_constant = b && root_of(b->key) == constant_root;
            if (a && b_constant && root_of(a->key) != l) s.edit_facts(at(l)).same = Term{a->key, a->offset + (r.op == TokenKind::plus ? b->offset : -b->offset)};
            else if (b && a_constant && r.op == TokenKind::plus && root_of(b->key) != l) s.edit_facts(at(l)).same = Term{b->key, b->offset + a->offset};
            return;
        }
        if (r.kind == Rvalue::Kind::use && r.operands.size() == 1) {
            const Operand& o = r.operands[0];
            const types::Type* t = f_.locals[l].type;
            if (tracked_[l]) {
                std::optional<Term> k = term_of(s, o);
                if (k && root_of(k->key) != l && root_of(k->key) != constant_root) s.edit_facts(at(l)).same = *k;
            } else if (t && t->is(Kind::reference) && !o.place.global) {
                if (o.kind == Operand::Kind::ref) {   // `&P`: refers to P's object
                    if (std::optional<KeyId> k = key_of(s, o.place); k && root_of(*k) != l) s.edit_facts(at(l)).refers = *k;
                } else if (o.kind == Operand::Kind::copy && o.place.projections.empty()) {   // a copy of a reference
                    LocalId m = o.place.local;
                    if (std::optional<KeyId> k = s[at(m)].refers) s.edit_facts(at(l)).refers = k;
                    else if (stable_[m] && (!f_.locals[m].type->is_mut || m <= f_.param_count)) s.edit_facts(at(l)).refers = intern(Key{m, true, {}});
                }
            }
            return;
        }
        if (r.kind == Rvalue::Kind::binary && negated(r.op) != TokenKind::error && r.operands.size() == 2 && tracked_[l]) {
            std::optional<Term> a = term_of(s, r.operands[0]), b = term_of(s, r.operands[1]);
            if (a && b && root_of(a->key) != l && root_of(b->key) != l) s.edit_facts(at(l)).relation = Relation{r.op, *a, *b};
        }
    }

    // --- transfer -------------------------------------------------------------------------------

    // What may have changed in a stable object goes: `x.field` of its root, any part when null.
    void kill(State& s, const Origin& x) {
        auto mentions = [&](KeyId k) {
            const Key& key = keys_[k];
            if (key.root != x.root) return false;
            return !x.field || (!key.fields.empty() && key.fields[0] == x.field);
        };
        forget_less(s, mentions);
        s.each_with_facts([&](std::size_t i) {
            const Slot& k       = s[i];
            bool        same    = k.same && mentions(k.same->key);
            bool        relates = k.relation && (mentions(k.relation->a.key) || mentions(k.relation->b.key));
            if (same) s.edit(i).same.reset();
            if (relates) s.edit(i).relation.reset();
        });
    }

    void transfer(State& s, const Statement& st) {
        if (origins_) {   // a call that changes a part of a stable object, a write into one
            std::vector<Origin> written;
            origins_->writes(st, written, nullptr);
            for (const Origin& x : written) {
                if (stable_[x.root]) kill(s, x);
            }
        }
        if (st.kind != Statement::Kind::assign || st.place.global || !st.place.projections.empty()) return;
        LocalId l = st.place.local;
        forget(s, l);
        relate(s, l, st.value);
        if (pair_[l]) {
            const types::Type* t = f_.locals[l].type->args[0];
            s.edit(at(l)).wrapped         = full(t);
            s.edit(at(l)).overflow        = {0, 1};
            if (st.value.kind == Rvalue::Kind::checked) {
                std::optional<Range> a = range(s, st.value.operands[0]), b = range(s, st.value.operands[1]);
                if (a && b) {
                    Range exact = st.value.op == TokenKind::plus    ? Range{a->lo + b->lo, a->hi + b->hi}
                                : st.value.op == TokenKind::minus   ? Range{a->lo - b->hi, a->hi - b->lo}
                                                                    : product(*a, *b);
                    if (within(exact, full(t))) {   // it can't overflow: the flag is false, the value exact
                        s.edit(at(l)).wrapped  = exact;
                        s.edit(at(l)).overflow = {0, 0};
                    }
                }
                if (st.value.op == TokenKind::minus && !t->is_signed) {   // `a - b` with b <= a known: no wrap
                    std::optional<Term> ta = term_of(s, st.value.operands[0]), tb = term_of(s, st.value.operands[1]);
                    if (ta && tb && known_less_eq(s, *tb, *ta)) {
                        s.edit(at(l)).overflow = {0, 0};
                        if (a && b) s.edit(at(l)).wrapped = Range{std::max<i128>(0, a->lo - b->hi), std::max<i128>(0, a->hi - b->lo)};
                    }
                }
            }
            return;
        }
        if (!tracked_[l]) return;
        const types::Type* t = f_.locals[l].type;
        s.edit(at(l)).value = evaluate(s, st.value, t);
        const Rvalue& r     = st.value;
        if (r.kind == Rvalue::Kind::binary && negated(r.op) != TokenKind::error) {
            std::optional<Simple> a = simple(r.operands[0]), b = simple(r.operands[1]);
            if (a && b && !(a->local && a->id == l) && !(b->local && b->id == l)) s.edit_facts(at(l)).comparison = Comparison{r.op, *a, *b};
        }
        if (s[at(l)].relation && !s[at(l)].value.single()) {   // the relations may decide it
            Range known = known_by_relations(s, *s[at(l)].relation);
            if (known.single()) s.edit(at(l)).value = known;
        }
    }

    // What taking the branch `condition == taken` says about the locals.
    void refine(State& s, const Operand& condition, bool taken) {
        std::optional<Simple> c = simple(condition);
        if (!c || !c->local) return;
        Range cv = s[at(c->id)].value;
        Range want{taken ? 1 : 0, taken ? 1 : 0};
        if (want.lo < cv.lo || want.hi > cv.hi) {   // this side can't be taken
            s.reached = false;
            return;
        }
        if (cv != want) s.edit(at(c->id)).value = want;
        if (s[at(c->id)].relation) {
            Relation  r  = *s[at(c->id)].relation;
            TokenKind op = taken ? r.op : negated(r.op);
            switch (op) {
            case TokenKind::less: learn(s, r.a, r.b, true); break;
            case TokenKind::less_eq: learn(s, r.a, r.b, false); break;
            case TokenKind::greater: learn(s, r.b, r.a, true); break;
            case TokenKind::greater_eq: learn(s, r.b, r.a, false); break;
            case TokenKind::eq_eq:
                learn(s, r.a, r.b, false);
                learn(s, r.b, r.a, false);
                break;
            default: break;
            }
        }
        if (!s[at(c->id)].comparison) return;
        Comparison cmp = *s[at(c->id)].comparison;
        TokenKind  op  = taken ? cmp.op : negated(cmp.op);
        auto get = [&](const Simple& x) { return x.local ? s[at(x.id)].value : Range{x.value, x.value}; };
        Range a = get(cmp.a), b = get(cmp.b);
        Range na = a, nb = b;
        switch (op) {
        case TokenKind::less:
            na.hi = std::min(a.hi, b.hi - 1);
            nb.lo = std::max(b.lo, a.lo + 1);
            break;
        case TokenKind::less_eq:
            na.hi = std::min(a.hi, b.hi);
            nb.lo = std::max(b.lo, a.lo);
            break;
        case TokenKind::greater:
            na.lo = std::max(a.lo, b.lo + 1);
            nb.hi = std::min(b.hi, a.hi - 1);
            break;
        case TokenKind::greater_eq:
            na.lo = std::max(a.lo, b.lo);
            nb.hi = std::min(b.hi, a.hi);
            break;
        case TokenKind::eq_eq:
            na = nb = Range{std::max(a.lo, b.lo), std::min(a.hi, b.hi)};
            break;
        case TokenKind::bang_eq:
            if (b.single() && a.lo == b.lo) na.lo = a.lo + 1;
            if (b.single() && a.hi == b.lo) na.hi = a.hi - 1;
            if (a.single() && b.lo == a.lo) nb.lo = b.lo + 1;
            if (a.single() && b.hi == a.lo) nb.hi = b.hi - 1;
            break;
        default: return;
        }
        if (na.lo > na.hi || nb.lo > nb.hi) {
            s.reached = false;
            return;
        }
        if (cmp.a.local) s.edit(at(cmp.a.id)).value = na;
        if (cmp.b.local) s.edit(at(cmp.b.id)).value = nb;
    }

    // --- the fixed point ----------------------------------------------------------------------

    static Range hull(Range a, Range b) { return {std::min(a.lo, b.lo), std::max(a.hi, b.hi)}; }

    // Joins `incoming` into block `b`'s state; true when it changed. From the third change on, a
    // bound that moves goes to the type's limit (widening), so loops end. Only where edges join:
    // every loop has such a block, and a loop body keeps what its condition refined.
    bool merge(BlockId b, const State& incoming) {
        if (!incoming.reached) return false;
        State& cur = in_[b];
        if (!cur.reached) {
            cur = incoming;
            ++visits_[b];
            return true;
        }
        bool changed = false;
        bool widen   = visits_[b] >= 3 && joins_[b] >= 2;
        auto join    = [&](std::size_t i, Range Slot::*part, const types::Type* t) {
            Range into = cur[i].*part;
            Range h    = hull(into, incoming[i].*part);
            if (widen && t) {
                Range limit = full(t);
                if (h.lo < into.lo) h.lo = limit.lo;
                if (h.hi > into.hi) h.hi = limit.hi;
            }
            if (h != into) {
                cur.edit(i).*part = h;
                changed           = true;
            }
        };
        auto agree = [&](std::size_t i, auto Slot::*part) {   // kept only when both know the same
            if (cur[i].*part && cur[i].*part != incoming[i].*part) {
                (cur.edit(i).*part).reset();
                changed = true;
            }
        };
        for (std::size_t i = 0; i < kept_.size(); ++i) {
            if (i % State::group_size == 0 && cur.shares(incoming, i)) {
                i += State::group_size - 1;
                continue;
            }
            LocalId l = kept_[i];
            if (tracked_[l]) join(i, &Slot::value, f_.locals[l].type);
            if (pair_[l]) {
                join(i, &Slot::wrapped, f_.locals[l].type->args[0]);
                join(i, &Slot::overflow, nullptr);
            }
            agree(i, &Slot::comparison);
            agree(i, &Slot::relation);
            agree(i, &Slot::same);
            agree(i, &Slot::refers);
        }
        if (!cur.less.is(incoming.less)) {   // what both know, the weaker of the two
            State::Less both;
            for (const auto& [keys, gap] : *cur.less) {
                if (auto other = incoming.less->find(keys); other != incoming.less->end()) both.emplace_hint(both.end(), keys, std::min(gap, other->second));
            }
            if (both != *cur.less) {
                cur.less.edit() = std::move(both);
                changed         = true;
            }
        }
        if (!changed) return false;
        ++visits_[b];
        return true;
    }

    void solve() {
        in_.assign(f_.blocks.size(), State{});
        visits_.assign(f_.blocks.size(), 0);
        joins_.assign(f_.blocks.size(), 0);
        joins_[0] = 1;
        for (const Block& b : f_.blocks) {
            for (BlockId to : successors(b.terminator)) ++joins_[to];
        }
        in_[0] = entry();
        visits_[0] = 1;
        // Blocks in reverse postorder: a block's predecessors (but those of back edges) come
        // first, so each block is seen once per round of a loop.
        std::vector<std::size_t> order(f_.blocks.size(), f_.blocks.size());
        {
            std::vector<BlockId> post;
            std::vector<bool>    seen(f_.blocks.size(), false);
            std::vector<std::pair<BlockId, std::size_t>> stack{{0, 0}};
            seen[0] = true;
            while (!stack.empty()) {
                auto& [b, next] = stack.back();
                std::vector<BlockId> succ = successors(f_.blocks[b].terminator);
                if (next < succ.size()) {
                    BlockId to = succ[next++];
                    if (!seen[to]) {
                        seen[to] = true;
                        stack.emplace_back(to, 0);
                    }
                    continue;
                }
                post.push_back(b);
                stack.pop_back();
            }
            for (std::size_t i = 0; i < post.size(); ++i) order[post[post.size() - 1 - i]] = i;
        }
        std::set<std::pair<std::size_t, BlockId>> work{{order[0], 0}};
        auto push = [&](BlockId b) { work.emplace(order[b], b); };
        while (!work.empty()) {
            BlockId b = work.begin()->second;
            work.erase(work.begin());
            State s = in_[b];
            for (const Statement& st : f_.blocks[b].statements) transfer(s, st);
            const Terminator& t = f_.blocks[b].terminator;
            if (t.kind == Terminator::Kind::goto_) {
                if (merge(t.target, s)) push(t.target);
            } else if (t.kind == Terminator::Kind::branch) {
                State no = s;
                refine(s, t.condition, true);
                refine(no, t.condition, false);
                if (merge(t.otherwise, no)) push(t.otherwise);
                if (merge(t.target, s)) push(t.target);
            } else if (t.kind == Terminator::Kind::yield_) {   // the frame keeps the locals while it waits
                if (merge(t.otherwise, s)) push(t.otherwise);
                if (merge(t.target, s)) push(t.target);
            }
        }
    }

    // --- removal --------------------------------------------------------------------------------

    void remove() {
        for (BlockId b = 0; b < f_.blocks.size(); ++b) {
            if (!in_[b].reached) continue;
            State                  s = in_[b];
            std::vector<Statement> kept;
            for (Statement& st : f_.blocks[b].statements) {
                if ((st.kind == Statement::Kind::assert_ || st.kind == Statement::Kind::check) && holds(s, st)) {
                    Span at = st.kind != Statement::Kind::check ? st.value.span : !st.text.empty() ? st.site : st.check->condition->span;
                    f_.proven.push_back(ProvenCheck{at, what(st)});
                    continue;
                }
                transfer(s, st);
                kept.push_back(std::move(st));
            }
            f_.blocks[b].statements = std::move(kept);
        }
    }

    // A removed check leaves its condition: temporaries nothing reads, computed without effects
    // (a comparison, `Not`, a copy), go too.
    void remove_unread() {
        for (bool changed = true; changed;) {
            changed = false;
            std::vector<bool> read(f_.locals.size(), false);
            auto see = [&](const Operand& o) {
                if (o.kind != Operand::Kind::constant && !o.place.global) read[o.place.local] = true;
            };
            for (const Block& b : f_.blocks) {
                for (const Statement& st : b.statements) {
                    for (const Operand& o : st.value.operands) see(o);
                    for (LocalId l : st.value.reads) read[l] = true;
                    if (!st.place.global && !st.place.projections.empty()) read[st.place.local] = true;
                    if (st.kind != Statement::Kind::assign && !st.place.global) read[st.place.local] = true;
                    if (st.kind == Statement::Kind::drop || st.kind == Statement::Kind::storage_live) read[st.local] = true;
                    for (const auto& binding : st.bindings) read[binding.second] = true;
                    if (st.bound_this) read[st.bound_this] = true;
                }
                see(b.terminator.condition);
            }
            for (Block& b : f_.blocks) {
                std::erase_if(b.statements, [&](const Statement& st) {
                    if (st.kind != Statement::Kind::assign || st.place.global || !st.place.projections.empty()) return false;
                    LocalId l = st.place.local;
                    if (read[l] || l <= f_.param_count || l == f_.yield_local || l == f_.waker_local || f_.locals[l].symbol || f_.locals[l].owned) return false;
                    const Rvalue& r = st.value;
                    bool pure = (r.kind == Rvalue::Kind::binary && (negated(r.op) != TokenKind::error || r.unchecked)) ||
                                (r.kind == Rvalue::Kind::unary && r.unary_op == ast::UnaryOp::logical_not) ||
                                (r.kind == Rvalue::Kind::use && r.operands[0].kind != Operand::Kind::move);
                    if (!pure) return false;
                    changed = true;
                    return true;
                });
            }
        }
    }

    bool holds(const State& s, const Statement& st) {
        std::optional<Range> c = range(s, st.value.operands[0]);
        if (!c) return false;
        if (st.kind == Statement::Kind::check) return c->lo == 1 && c->hi == 1;
        if (st.assert_kind == Statement::AssertKind::shift_range) {
            const types::Type* t = st.value.operand_type;
            return t && c->lo >= 0 && c->hi < static_cast<i128>(t->bits);
        }
        return c->lo == 1 && c->hi == 1;
    }

    static std::string what(const Statement& st) {
        if (st.kind == Statement::Kind::check) return st.text.empty() ? "a check" : "the entry check of " + st.text;
        switch (st.assert_kind) {
        case Statement::AssertKind::overflow: return "overflow in " + st.text;
        case Statement::AssertKind::division_by_zero: return "division by zero in " + st.text;
        case Statement::AssertKind::shift_range: return "shift count in " + st.text;
        }
        return "?";
    }
};

// --- loops checked before they run ---------------------------------------------------------------

bool same_place(const Place& a, const Place& b) {
    if (a.local != b.local || a.global != b.global || a.projections.size() != b.projections.size()) return false;
    for (std::size_t i = 0; i < a.projections.size(); ++i) {
        const Projection& x = a.projections[i];
        const Projection& y = b.projections[i];
        if (x.kind != y.kind || x.field != y.field || x.index != y.index) return false;
    }
    return true;
}

// A loop whose bounds checks a test before it may make unnecessary: `for (usize i : 0..n) xs[i]`
// with `n` from outside. Its blocks are copied; the test `n <= (*xs).count` (one per container)
// chooses the copy, where range analysis then proves the checks, or the loop as written.
class Versioning {
public:
    Versioning(Function& f, types::TypeContext* tc) : f_(f), tc_(tc) {}

    // Every loop that qualifies is copied, then range analysis runs once over all the copies; a
    // copy that keeps every check is cut off again (the loop is entered as written).
    void run() {
        std::size_t original = f_.blocks.size();
        std::vector<Copied> copied;
        for (BlockId h = 0; h < original; ++h) {
            if (!f_.blocks[h].label.ends_with(".cond") || !version(h)) continue;
            copied.push_back(Copied{pre_, h, copies_, checks_in(copies_)});
        }
        if (copied.empty()) return;
        std::size_t before = f_.proven.size();
        Analysis(f_, tc_).run();
        bool cut = false;
        for (const Copied& c : copied) {
            if (checks_in(c.copies) != c.checks) continue;
            f_.blocks[c.pre].terminator.target = c.head;   // not worth it: its tests and copy are never reached
            cut = true;
        }
        // Removed from the copies only; the loops as written keep them.
        for (std::size_t i = before; i < f_.proven.size(); ++i) f_.hoisted.push_back(f_.proven[i]);
        f_.proven.resize(before);
        if (cut) drop_unreached();
    }

private:
    Function&            f_;
    types::TypeContext*  tc_ = nullptr;
    std::vector<BlockId> copies_;
    BlockId              pre_ = 0;   // the block version() made go to the tests

    struct Copied {
        BlockId              pre;
        BlockId              head;
        std::vector<BlockId> copies;
        std::size_t          checks;   // in the copy before the analysis
    };

    // Removes the blocks nothing reaches from block 0 (the copies cut off), renumbering the others.
    void drop_unreached() {
        std::vector<bool>    seen(f_.blocks.size(), false);
        std::vector<BlockId> work{0};
        seen[0] = true;
        while (!work.empty()) {
            BlockId b = work.back();
            work.pop_back();
            for (BlockId to : successors(f_.blocks[b].terminator)) {
                if (!seen[to]) {
                    seen[to] = true;
                    work.push_back(to);
                }
            }
        }
        std::vector<BlockId> renumber(f_.blocks.size(), 0);
        std::vector<Block>   kept;
        for (BlockId b = 0; b < f_.blocks.size(); ++b) {
            if (!seen[b]) continue;
            renumber[b] = static_cast<BlockId>(kept.size());
            kept.push_back(std::move(f_.blocks[b]));
        }
        for (Block& b : kept) {
            Terminator& t = b.terminator;
            if (t.kind == Terminator::Kind::goto_ || t.kind == Terminator::Kind::branch || t.kind == Terminator::Kind::yield_) t.target = renumber[t.target];
            if (t.kind == Terminator::Kind::branch || t.kind == Terminator::Kind::yield_) t.otherwise = renumber[t.otherwise];
        }
        f_.blocks = std::move(kept);
    }

    std::size_t checks_in(const std::vector<BlockId>& blocks) const {
        std::size_t n = 0;
        for (BlockId b : blocks) {
            for (const Statement& st : f_.blocks[b].statements) n += st.kind == Statement::Kind::check || st.kind == Statement::Kind::assert_;
        }
        return n;
    }

    std::vector<std::vector<BlockId>> predecessors() const {
        std::vector<std::vector<BlockId>> preds(f_.blocks.size());
        for (BlockId b = 0; b < f_.blocks.size(); ++b) {
            for (BlockId to : successors(f_.blocks[b].terminator)) preds[to].push_back(b);
        }
        return preds;
    }

    // The blocks of the loop at `head`: those that reach a jump back to it without passing it.
    std::vector<bool> loop_of(BlockId head, const std::vector<std::vector<BlockId>>& preds) const {
        std::vector<bool>    in(f_.blocks.size(), false);
        std::vector<BlockId> work;
        in[head] = true;
        for (BlockId p : preds[head]) {
            if (reaches(head, p)) work.push_back(p);
        }
        while (!work.empty()) {
            BlockId b = work.back();
            work.pop_back();
            if (in[b]) continue;
            in[b] = true;
            for (BlockId p : preds[b]) work.push_back(p);
        }
        return in;
    }

    bool reaches(BlockId from, BlockId to) const {
        std::vector<bool>    seen(f_.blocks.size(), false);
        std::vector<BlockId> work{from};
        while (!work.empty()) {
            BlockId b = work.back();
            work.pop_back();
            if (b == to) return true;
            if (seen[b]) continue;
            seen[b] = true;
            for (BlockId s : successors(f_.blocks[b].terminator)) work.push_back(s);
        }
        return false;
    }

    static bool assigns(const Block& b, LocalId l) {
        for (const Statement& st : b.statements) {
            if (st.kind == Statement::Kind::assign && !st.place.global && st.place.local == l) return true;
        }
        return false;
    }

    // The statement in `b` before index `before` that assigns the whole local `l`.
    static const Statement* assignment(const Block& b, LocalId l, std::size_t before) {
        for (std::size_t i = before; i-- > 0;) {
            const Statement& st = b.statements[i];
            if (st.kind == Statement::Kind::assign && !st.place.global && st.place.local == l) {
                return st.place.projections.empty() ? &st : nullptr;
            }
        }
        return nullptr;
    }

    // Copies the loop at `head` and puts the tests before it; false when it isn't such a loop.
    bool version(BlockId head) {
        const Block& h = f_.blocks[head];
        if (h.terminator.kind != Terminator::Kind::branch || h.terminator.condition.kind != Operand::Kind::copy) return false;
        const Operand& cond = h.terminator.condition;
        if (cond.place.global || !cond.place.projections.empty()) return false;
        const Statement* test = assignment(h, cond.place.local, h.statements.size());
        if (!test || test->value.kind != Rvalue::Kind::binary || test->value.op != TokenKind::less) return false;
        const Operand& bound = test->value.operands[1];   // `i < bound`
        auto preds = predecessors();
        std::vector<bool> in = loop_of(head, preds);
        std::vector<BlockId> blocks;
        for (BlockId b = 0; b < f_.blocks.size(); ++b) {
            if (!in[b]) continue;
            if (b != head && f_.blocks[b].label.ends_with(".cond")) return false;   // innermost loops only
            if (f_.blocks[b].terminator.kind == Terminator::Kind::yield_) return false;
            blocks.push_back(b);
        }
        if (blocks.size() > 64) return false;
        if (bound.kind == Operand::Kind::copy || bound.kind == Operand::Kind::move) {
            if (bound.place.global || !bound.place.projections.empty() || !trackable(bound.type())) return false;
            for (BlockId b : blocks) {
                if (assigns(f_.blocks[b], bound.place.local)) return false;
            }
        } else if (bound.kind != Operand::Kind::constant) {
            return false;
        }
        std::vector<BlockId> outside;
        for (BlockId p : preds[head]) {
            if (!in[p]) outside.push_back(p);
        }
        if (outside.size() != 1 || f_.blocks[outside[0]].terminator.kind != Terminator::Kind::goto_) return false;
        BlockId pre = outside[0];
        // The containers: the `count` each bounds check compares with, as a place outside the loop.
        std::vector<Place> limits;
        std::vector<bool>  strict;   // per limit: an index is `i + 1`, so the test is `bound < limit`
        for (BlockId b : blocks) {
            const Block& blk = f_.blocks[b];
            for (std::size_t i = 0; i < blk.statements.size(); ++i) {
                const Statement& st = blk.statements[i];
                if (st.kind != Statement::Kind::check || st.text.empty() || st.value.operands.size() != 1) continue;
                const Operand& c = st.value.operands[0];
                if (c.kind != Operand::Kind::copy || c.place.global || !c.place.projections.empty()) continue;
                const Statement* lt = assignment(blk, c.place.local, i);
                if (!lt || lt->value.kind != Rvalue::Kind::binary || lt->value.op != TokenKind::less) continue;
                const Operand& limit = lt->value.operands[1];
                if (limit.kind != Operand::Kind::copy || limit.place.global || limit.type() != bound.type()) continue;
                std::optional<Place> outer = outside_place(limit.place, blocks);
                if (!outer) continue;
                bool plus_one = is_plus_one(blk, lt->value.operands[0], i);
                bool known    = false;
                for (std::size_t k = 0; k < limits.size(); ++k) {
                    if (!same_place(limits[k], *outer)) continue;
                    known     = true;
                    strict[k] = strict[k] || plus_one;
                }
                if (!known) {
                    limits.push_back(*outer);
                    strict.push_back(plus_one);
                }
            }
        }
        if (limits.empty() || limits.size() > 4) return false;
        // The copy.
        pre_ = pre;
        std::vector<BlockId> copy_of(f_.blocks.size(), 0);
        copies_.clear();
        for (BlockId b : blocks) {
            copy_of[b] = static_cast<BlockId>(f_.blocks.size());
            Block c    = f_.blocks[b];
            c.label += ".checked_before";
            f_.blocks.push_back(std::move(c));
            copies_.push_back(copy_of[b]);
        }
        for (BlockId b : copies_) {
            Terminator& t = f_.blocks[b].terminator;
            if ((t.kind == Terminator::Kind::goto_ || t.kind == Terminator::Kind::branch) && in[t.target]) t.target = copy_of[t.target];
            if (t.kind == Terminator::Kind::branch && in[t.otherwise]) t.otherwise = copy_of[t.otherwise];
        }
        // The tests: `bound <= limit` for each container, else the loop as written.
        Span span = f_.blocks[head].terminator.span;
        BlockId next = copy_of[head];
        for (std::size_t i = limits.size(); i-- > 0;) {
            Block g;
            g.label = "loop.check_before";
            LocalId flag = static_cast<LocalId>(f_.locals.size());
            f_.locals.push_back(Local{test->value.type, {}, nullptr, span, false});
            Statement st;
            st.kind  = Statement::Kind::assign;
            st.place.local = flag;
            st.place.type  = test->value.type;
            st.value       = test->value;
            st.value.op    = strict[i] ? TokenKind::less : TokenKind::less_eq;
            st.value.operands = {bound, Operand{Operand::Kind::copy, limits[i], {}, nullptr}};
            st.span        = span;
            g.statements.push_back(std::move(st));
            g.terminator.kind      = Terminator::Kind::branch;
            g.terminator.condition = Operand{Operand::Kind::copy, Place{flag, nullptr, nullptr, {}, test->value.type}, {}, nullptr};
            g.terminator.target    = next;
            g.terminator.otherwise = head;
            g.terminator.span      = span;
            f_.blocks.push_back(std::move(g));
            next = static_cast<BlockId>(f_.blocks.size() - 1);
        }
        f_.blocks[pre].terminator.target = next;
        return true;
    }

    // Whether `index` (read in `b` before statement `before`) is `x + 1` of a checked add.
    static bool is_plus_one(const Block& b, const Operand& index, std::size_t before) {
        if (index.kind != Operand::Kind::copy || index.place.global || !index.place.projections.empty()) return false;
        const Statement* set = assignment(b, index.place.local, before);
        if (!set || set->value.kind != Rvalue::Kind::use) return false;
        const Place& from = set->value.operands[0].place;
        if (set->value.operands[0].kind != Operand::Kind::copy || from.global || from.projections.size() != 1 ||
            from.projections[0].kind != Projection::Kind::element || from.projections[0].index != 0) {
            return false;
        }
        for (std::size_t i = before; i-- > 0;) {
            const Statement& st = b.statements[i];
            if (st.kind != Statement::Kind::assign || st.place.global || st.place.local != from.local || !st.place.projections.empty()) continue;
            if (st.value.kind != Rvalue::Kind::checked || st.value.op != TokenKind::plus) return false;
            const Operand& one = st.value.operands[1];
            if (one.kind != Operand::Kind::constant) return false;
            std::optional<i128> v = constant_value(one.constant);
            return v && *v == 1;
        }
        return false;
    }

    // `place` (in the loop, through a reference local the loop sets to `&P`) as a place before the
    // loop: through P instead. Null when it can't be read there.
    std::optional<Place> outside_place(const Place& place, const std::vector<BlockId>& blocks) const {
        LocalId root = place.local;
        const Statement* set = nullptr;
        for (BlockId b : blocks) {
            for (const Statement& st : f_.blocks[b].statements) {
                if (st.kind != Statement::Kind::assign || st.place.global || st.place.local != root) continue;
                if (set || !st.place.projections.empty()) return std::nullopt;
                set = &st;
            }
        }
        if (!set) return place;   // the loop doesn't change it
        const Rvalue& r = set->value;
        if (r.kind != Rvalue::Kind::use || r.operands[0].kind != Operand::Kind::ref || place.projections.empty() ||
            place.projections[0].kind != Projection::Kind::deref) {
            return std::nullopt;
        }
        Place out = r.operands[0].place;
        if (out.global) return std::nullopt;
        for (BlockId b : blocks) {
            if (assigns(f_.blocks[b], out.local)) return std::nullopt;
        }
        for (std::size_t i = 1; i < place.projections.size(); ++i) out.projections.push_back(place.projections[i]);
        out.type = place.type;
        return out;
    }
};

}   // namespace

Effects summarize_effects(const Function& f, types::TypeContext* tc) {
    Effects e;
    e.params.resize(f.param_count + 1);
    auto root = [&](LocalId l) { return l >= 1 && l <= f.param_count && indirect(f.locals[l].type); };
    if (f.is_generator || f.is_resumable) {   // runs later, in steps: anything
        for (LocalId l = 1; l <= f.param_count; ++l) e.params[l].all = e.params[l].result_into = root(l);
        return e;
    }
    Origins origins(f, root, tc);
    auto add = [&](const Origin& x) {
        Effects::Param& p = e.params[x.root];
        if (p.all) return;
        if (!x.field) {
            p.all = true;
            p.fields.clear();
        } else if (std::find(p.fields.begin(), p.fields.end(), x.field) == p.fields.end()) {
            p.fields.push_back(x.field);
        }
    };
    bool returns_indirect = indirect(f.result());
    for (const Block& b : f.blocks) {
        for (const Statement& st : b.statements) {
            std::vector<Origin> written;
            origins.writes(st, written, nullptr);
            for (const Origin& x : written) add(x);
            if (returns_indirect && st.kind == Statement::Kind::assign && !st.place.global && st.place.local == 0 && st.place.projections.empty()) {
                for (const Origin& x : origins.value(st.value)) e.params[x.root].result_into = true;
            }
        }
    }
    return e;
}

const Effects* effects_of(const sema::Symbol* fn, types::TypeContext& tc) {
    using Id = std::pair<const types::TypeContext*, const sema::Symbol*>;
    thread_local std::map<Id, std::optional<Effects>> known;
    thread_local std::set<Id>                         busy;
    Id id{&tc, fn};
    if (auto it = known.find(id); it != known.end()) return it->second ? &*it->second : nullptr;
    if (!busy.insert(id).second) return nullptr;   // it calls itself: not known yet
    Lowered lowered = lower(fn, tc, Modes{false, false, false, false});
    std::optional<Effects> e;
    if (lowered.function) e = summarize_effects(*lowered.function, &tc);
    busy.erase(id);
    auto [it, added] = known.emplace(id, std::move(e));
    return it->second ? &*it->second : nullptr;
}

void prove_checks(Function& f, types::TypeContext* tc) {
    Analysis(f, tc).run();
    if (!f.is_generator && !f.is_resumable) Versioning(f, tc).run();
}

}   // namespace edax::eir
