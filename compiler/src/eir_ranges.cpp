// EIR: check removal (docs/compiler/eir.md, "Check removal"). A forward dataflow analysis gives
// each integer and bool local an interval at every point: assignments compute it, the branches
// refine it on each side (`i < n` makes `i` at most n's upper bound minus one), loop heads widen
// it after a few rounds so the analysis ends. An assert whose condition is true for every value
// left is removed.

#include "edax/compile_time.hpp"
#include "edax/eir.hpp"

#include <algorithm>
#include <optional>

namespace edax::eir {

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

struct State {
    bool                                   reached = false;
    std::vector<Range>                     value;      // per local (tracked ones)
    std::vector<Range>                     wrapped;    // per pair local: `.0` of a CheckedAdd
    std::vector<Range>                     overflow;   // per pair local: `.1`
    std::vector<std::optional<Comparison>> comparison;   // per bool local: what it was computed from
    bool operator==(const State&) const = default;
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
    explicit Analysis(Function& f) : f_(f) {}

    void run() {
        find_tracked();
        if (f_.blocks.empty()) return;
        solve();
        remove();
    }

private:
    Function&           f_;
    std::vector<bool>   tracked_;   // an integer or bool local whose address is never taken
    std::vector<bool>   pair_;      // a CheckedAdd pair whose elements are only read
    std::vector<State>  in_;
    std::vector<int>    visits_;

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
        auto see_place = [&](const Place& p, bool address) {
            if (p.global) return;
            bool element = p.projections.size() == 1 && p.projections[0].kind == Projection::Kind::element;
            if (address || !p.projections.empty()) tracked_[p.local] = false;
            if (address || (!p.projections.empty() && !element)) pair_[p.local] = false;
        };
        auto see_operand = [&](const Operand& o) {
            if (o.kind != Operand::Kind::constant) see_place(o.place, o.kind == Operand::Kind::ref);
        };
        for (const Block& b : f_.blocks) {
            for (const Statement& s : b.statements) {
                for (const Operand& o : s.value.operands) see_operand(o);
                bool drop = s.kind == Statement::Kind::drop;
                if (s.kind == Statement::Kind::assign || drop) see_place(s.place, drop);
            }
            if (b.terminator.kind == Terminator::Kind::branch) see_operand(b.terminator.condition);
        }
    }

    State entry() {
        State s;
        s.reached = true;
        std::size_t n = f_.locals.size();
        s.value.resize(n);
        s.wrapped.resize(n);
        s.overflow.resize(n);
        s.comparison.resize(n);
        for (LocalId l = 0; l < n; ++l) {
            if (tracked_[l]) s.value[l] = full(f_.locals[l].type);
            if (pair_[l]) {
                s.wrapped[l]  = full(f_.locals[l].type->args[0]);
                s.overflow[l] = {0, 1};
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
        if (o.place.projections.empty() && tracked_[l]) return s.value[l];
        if (pair_[l] && o.place.projections.size() == 1 && o.place.projections[0].kind == Projection::Kind::element) {
            return o.place.projections[0].index == 0 ? s.wrapped[l] : s.overflow[l];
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

    // --- transfer -------------------------------------------------------------------------------

    void forget_comparisons(State& s, LocalId changed) {
        for (std::optional<Comparison>& c : s.comparison) {
            if (c && ((c->a.local && c->a.id == changed) || (c->b.local && c->b.id == changed))) c.reset();
        }
    }

    void transfer(State& s, const Statement& st) {
        if (st.kind != Statement::Kind::assign || st.place.global || !st.place.projections.empty()) return;
        LocalId l = st.place.local;
        forget_comparisons(s, l);
        if (l < s.comparison.size()) s.comparison[l].reset();
        if (pair_[l]) {
            const types::Type* t = f_.locals[l].type->args[0];
            s.wrapped[l]         = full(t);
            s.overflow[l]        = {0, 1};
            if (st.value.kind == Rvalue::Kind::checked) {
                std::optional<Range> a = range(s, st.value.operands[0]), b = range(s, st.value.operands[1]);
                if (a && b) {
                    Range exact = st.value.op == TokenKind::plus    ? Range{a->lo + b->lo, a->hi + b->hi}
                                : st.value.op == TokenKind::minus   ? Range{a->lo - b->hi, a->hi - b->lo}
                                                                    : product(*a, *b);
                    if (within(exact, full(t))) {   // it can't overflow: the flag is false, the value exact
                        s.wrapped[l]  = exact;
                        s.overflow[l] = {0, 0};
                    }
                }
            }
            return;
        }
        if (!tracked_[l]) return;
        const types::Type* t = f_.locals[l].type;
        s.value[l]           = evaluate(s, st.value, t);
        const Rvalue& r      = st.value;
        if (r.kind == Rvalue::Kind::binary && negated(r.op) != TokenKind::error) {
            std::optional<Simple> a = simple(r.operands[0]), b = simple(r.operands[1]);
            if (a && b && !(a->local && a->id == l) && !(b->local && b->id == l)) s.comparison[l] = Comparison{r.op, *a, *b};
        }
    }

    // What taking the branch `condition == taken` says about the locals.
    void refine(State& s, const Operand& condition, bool taken) {
        std::optional<Simple> c = simple(condition);
        if (!c || !c->local) return;
        Range& cv = s.value[c->id];
        Range  want{taken ? 1 : 0, taken ? 1 : 0};
        if (want.lo < cv.lo || want.hi > cv.hi) {   // this side can't be taken
            s.reached = false;
            return;
        }
        cv = want;
        if (!s.comparison[c->id]) return;
        Comparison cmp = *s.comparison[c->id];
        TokenKind  op  = taken ? cmp.op : negated(cmp.op);
        auto get = [&](const Simple& x) { return x.local ? s.value[x.id] : Range{x.value, x.value}; };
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
        if (cmp.a.local) s.value[cmp.a.id] = na;
        if (cmp.b.local) s.value[cmp.b.id] = nb;
    }

    // --- the fixed point ----------------------------------------------------------------------

    static Range hull(Range a, Range b) { return {std::min(a.lo, b.lo), std::max(a.hi, b.hi)}; }

    // Joins `incoming` into block `b`'s state; true when it changed. From the third change on, a
    // bound that moves goes to the type's limit (widening), so loops end.
    bool merge(BlockId b, const State& incoming) {
        if (!incoming.reached) return false;
        State& cur = in_[b];
        if (!cur.reached) {
            cur = incoming;
            ++visits_[b];
            return true;
        }
        State next = cur;
        bool  widen = visits_[b] >= 3;
        auto  join  = [&](Range& into, Range from, const types::Type* t) {
            Range h = hull(into, from);
            if (widen) {
                Range limit = full(t);
                if (h.lo < into.lo) h.lo = limit.lo;
                if (h.hi > into.hi) h.hi = limit.hi;
            }
            into = h;
        };
        for (LocalId l = 0; l < f_.locals.size(); ++l) {
            if (tracked_[l]) join(next.value[l], incoming.value[l], f_.locals[l].type);
            if (pair_[l]) {
                join(next.wrapped[l], incoming.wrapped[l], f_.locals[l].type->args[0]);
                next.overflow[l] = hull(next.overflow[l], incoming.overflow[l]);
            }
            if (next.comparison[l] != incoming.comparison[l]) next.comparison[l].reset();
        }
        if (next == cur) return false;
        cur = std::move(next);
        ++visits_[b];
        return true;
    }

    void solve() {
        in_.assign(f_.blocks.size(), State{});
        visits_.assign(f_.blocks.size(), 0);
        in_[0] = entry();
        visits_[0] = 1;
        std::vector<BlockId> work{0};
        while (!work.empty()) {
            BlockId b = work.back();
            work.pop_back();
            State s = in_[b];
            for (const Statement& st : f_.blocks[b].statements) transfer(s, st);
            const Terminator& t = f_.blocks[b].terminator;
            if (t.kind == Terminator::Kind::goto_) {
                if (merge(t.target, s)) work.push_back(t.target);
            } else if (t.kind == Terminator::Kind::branch) {
                State yes = s, no = s;
                refine(yes, t.condition, true);
                refine(no, t.condition, false);
                if (merge(t.otherwise, no)) work.push_back(t.otherwise);
                if (merge(t.target, yes)) work.push_back(t.target);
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
                if (st.kind == Statement::Kind::assert_ && holds(s, st)) {
                    f_.proven.push_back(ProvenCheck{st.value.span, what(st)});
                    continue;
                }
                transfer(s, st);
                kept.push_back(std::move(st));
            }
            f_.blocks[b].statements = std::move(kept);
        }
    }

    bool holds(const State& s, const Statement& st) {
        std::optional<Range> c = range(s, st.value.operands[0]);
        if (!c) return false;
        if (st.assert_kind == Statement::AssertKind::shift_range) {
            const types::Type* t = st.value.operand_type;
            return t && c->lo >= 0 && c->hi < static_cast<i128>(t->bits);
        }
        return c->lo == 1 && c->hi == 1;
    }

    static std::string what(const Statement& st) {
        switch (st.assert_kind) {
        case Statement::AssertKind::overflow: return "overflow in " + st.text;
        case Statement::AssertKind::division_by_zero: return "division by zero in " + st.text;
        case Statement::AssertKind::shift_range: return "shift count in " + st.text;
        }
        return "?";
    }
};

}   // namespace

void prove_checks(Function& f) { Analysis(f).run(); }

}   // namespace edax::eir
