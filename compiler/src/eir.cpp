// EIR: the printer and the verifier (docs/compiler/eir.md). The lowering is in eir_lower.cpp.

#include "edax/eir.hpp"

#include "edax/compile_time.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <set>

namespace edax::eir {

const types::Type* Operand::type() const {
    switch (kind) {
    case Kind::copy:
    case Kind::move: return place.type;
    case Kind::constant: return constant.type;
    case Kind::ref: return ref_type;
    }
    return nullptr;
}

bool Function::returns_value() const {
    const types::Type* r = result();
    return r && !r->is(types::Kind::void_) && !r->is(types::Kind::never);
}

namespace {

std::string type_text(const types::Type* t) { return t ? types::to_string(t) : "?"; }

// Whether an object of type `t` can be referred to as a `base`.
bool derives(const types::Type* t, const types::Type* base) {
    if (t == base) return true;
    if (!t || !base || !(t->is(types::Kind::user) || t->is(types::Kind::generator)) || !base->is(types::Kind::user)) return false;
    if (base->symbol && base->symbol->kind == sema::SymbolKind::interface) return true;   // an interface reference: the checker saw it implemented
    if (!t->is(types::Kind::user)) return false;
    for (const sema::Symbol* s = t->symbol; s; s = s->base_class()) {
        if (s == base->symbol) return true;
    }
    return false;
}

std::string place_text(const Place& p) {
    std::string out = p.global ? "@" + p.global->key() : std::format("_{}", p.local);
    for (const Projection& pr : p.projections) {
        if (pr.kind == Projection::Kind::deref) out = "(*" + out + ")";
        else if (pr.kind == Projection::Kind::payload) out = "(" + out + " as " + (pr.field ? pr.field->name : std::string("?")) + ")";
        else if (pr.kind == Projection::Kind::element) out += "." + std::to_string(pr.index);
        else out += "." + (pr.field ? pr.field->name : std::string("?"));
    }
    return out;
}

std::string constant_text(const Constant& c) {
    std::string text;
    if (c.expr && c.expr->constant) {
        text = ct::to_string(*c.expr->constant);
    } else if (c.expr && c.expr->kind == ast::ExprKind::unary) {   // `-128i8`
        const auto& u = c.expr->as<ast::UnaryExpr>();
        text = "-" + u.operand->as<ast::LiteralExpr>().text;
    } else if (c.expr && c.expr->kind == ast::ExprKind::path) {   // an enum alternative
        const sema::Symbol* s = c.expr->as<ast::PathExpr>().symbol;
        text = s ? (s->parent ? s->parent->key() + "::" : "") + s->name : "?";
    } else if (c.expr) {
        text = c.expr->as<ast::LiteralExpr>().text;
    } else if (c.type && (c.type->is(types::Kind::pointer) || c.type->is(types::Kind::nullptr_))) {
        text = "nullptr";
    } else if (c.type && c.type->is(types::Kind::bool_)) {
        text = c.bits ? "true" : "false";
    } else if (c.type && c.type->is_integer() && c.type->is_signed && c.type->bits < 128 && ((c.bits >> (c.type->bits - 1)) & 1)) {
        u128 magnitude = (~c.bits + 1) & ((u128{1} << c.type->bits) - 1);   // two's complement of the low bits
        text           = std::format("-{}", static_cast<std::uint64_t>(magnitude));
    } else {
        text = std::format("{}", static_cast<std::uint64_t>(c.bits));
    }
    if (c.type && c.type->is_numeric() && !text.ends_with(c.type->name)) text += "_" + c.type->name;
    return "const " + text;
}

std::string operand_text(const Operand& o) {
    switch (o.kind) {
    case Operand::Kind::copy: return "copy " + place_text(o.place);
    case Operand::Kind::move: return "move " + place_text(o.place);
    case Operand::Kind::constant: return constant_text(o.constant);
    case Operand::Kind::ref: return (o.ref_type && o.ref_type->is_mut ? "&mut " : "&") + place_text(o.place);
    }
    return "?";
}

// MIR's names for the operators: `Add(copy _1, const 1_u32)`.
std::string binary_name(TokenKind op) {
    switch (op) {
    case TokenKind::plus: return "Add";
    case TokenKind::minus: return "Sub";
    case TokenKind::star: return "Mul";
    case TokenKind::slash: return "Div";
    case TokenKind::percent: return "Rem";
    case TokenKind::plus_percent: return "AddWrap";
    case TokenKind::minus_percent: return "SubWrap";
    case TokenKind::star_percent: return "MulWrap";
    case TokenKind::amp: return "BitAnd";
    case TokenKind::pipe: return "BitOr";
    case TokenKind::caret: return "BitXor";
    case TokenKind::shl: return "Shl";
    case TokenKind::shr: return "Shr";
    case TokenKind::eq_eq: return "Eq";
    case TokenKind::bang_eq: return "Ne";
    case TokenKind::less: return "Lt";
    case TokenKind::less_eq: return "Le";
    case TokenKind::greater: return "Gt";
    case TokenKind::greater_eq: return "Ge";
    default: return std::string(token_kind_spelling(op));
    }
}

// Whether the operation panics when it overflows or divides by zero (spec 16).
bool is_checked(TokenKind op, const types::Type* t) {
    if (!t || !t->is_integer()) return false;
    switch (op) {
    case TokenKind::plus:
    case TokenKind::minus:
    case TokenKind::star:
    case TokenKind::slash:
    case TokenKind::percent:
    case TokenKind::shl:
    case TokenKind::shr: return true;
    default: return false;
    }
}

std::string rvalue_text(const Rvalue& r) {
    std::string args;
    for (const Operand& o : r.operands) args += (args.empty() ? "" : ", ") + operand_text(o);
    switch (r.kind) {
    case Rvalue::Kind::use: return args;
    case Rvalue::Kind::binary:
        return std::format("{}({}){}", binary_name(r.op), args, !r.unchecked && is_checked(r.op, r.operand_type) ? " checked" : "");
    case Rvalue::Kind::checked: return std::format("Checked{}({})", binary_name(r.op), args);
    case Rvalue::Kind::unary:
        switch (r.unary_op) {
        case ast::UnaryOp::negate:
            return std::format("Neg({}){}", args, !r.unchecked && r.operand_type && r.operand_type->is_integer() ? " checked" : "");
        case ast::UnaryOp::logical_not: return std::format("Not({})", args);
        case ast::UnaryOp::bit_not: return std::format("BitNot({})", args);
        default: return std::format("Unary({})", args);
        }
    case Rvalue::Kind::aggregate: {
        std::string fields;
        for (std::size_t i = 0; i < r.fields.size() && i < r.operands.size(); ++i) {
            fields += std::format("{}.{} = {}", fields.empty() ? "" : ", ", r.fields[i]->name, operand_text(r.operands[i]));
        }
        return std::format("{} {{ {} }}", type_text(r.type), fields);
    }
    case Rvalue::Kind::default_: return std::format("default {}", type_text(r.type));
    case Rvalue::Kind::cast: return std::format("cast{}<{}>({})", r.cast.empty() ? "" : "::" + r.cast, type_text(r.type), args);
    case Rvalue::Kind::tag_is: return std::format("Is({}, {})", args, r.alternative ? r.alternative->name : "?");
    case Rvalue::Kind::alternative: {
        std::string alt = r.alternative ? (r.alternative->parent ? r.alternative->parent->key() + "::" : "") + r.alternative->name : "?";
        return args.empty() ? alt : std::format("{}({})", alt, args);
    }
    case Rvalue::Kind::builtin: {
        if (r.builtin_expr) return std::format("Computed({})", args);
        std::string name = "?";
        if (r.builtin_call && r.builtin_call->callee->kind == ast::ExprKind::path) {
            name.clear();
            for (const ast::PathSegment& seg : r.builtin_call->callee->as<ast::PathExpr>().path.segments) {
                name += (name.empty() ? "" : "::") + seg.name;
            }
        } else if (r.builtin_call && r.builtin_call->callee->kind == ast::ExprKind::member) {
            name = "." + r.builtin_call->callee->as<ast::MemberExpr>().name.segments.back().name;
        }
        return std::format("builtin {}({})", name, args);
    }
    case Rvalue::Kind::call: {
        if (r.lambda) return std::format("CallLambda({})", args);
        if (!r.callee) return std::format("CallValue({})", args);
        std::string callee = r.callee->parent ? r.callee->parent->key() + "::" + r.callee->name : r.callee->key();
        const char* how = r.dispatch == Rvalue::Dispatch::virtual_ ? " virtual" : r.dispatch == Rvalue::Dispatch::interface ? " through the table" : "";
        std::string hint = r.hint ? " hinted " + r.hint->key() : "";
        return std::format("{}({}){}{}{}", callee, args, r.unchecked ? " checked before" : "", how, hint);
    }
    case Rvalue::Kind::resume: return std::format("Resume({})", args);
    case Rvalue::Kind::closure: return std::format("Closure({})", args);
    case Rvalue::Kind::callable: return std::format("cast<{}>({})", type_text(r.type), args);
    case Rvalue::Kind::list: return std::format("{} [{}]", type_text(r.type), args);
    case Rvalue::Kind::clone: return std::format("Clone({})", args);
    case Rvalue::Kind::tuple: return std::format("({})", args);
    case Rvalue::Kind::equal: return std::format("Equal({})", args);
    case Rvalue::Kind::format_args: return "FormatArgs(the f-string)";
    case Rvalue::Kind::convert: return std::format("convert<{}>({})", type_text(r.type), args);
    }
    return "?";
}

}   // namespace

std::vector<BlockId> successors(const Terminator& t) {
    switch (t.kind) {
    case Terminator::Kind::goto_: return {t.target};
    case Terminator::Kind::branch:
    case Terminator::Kind::yield_: return {t.target, t.otherwise};
    default: return {};
    }
}

namespace {

// Per block, the locals some path from its start reads before writing them whole; `address_taken`
// receives the locals whose address an operand takes.
std::vector<std::vector<bool>> live_in(const Function& f, std::vector<bool>& address_taken) {
    const std::size_t n = f.locals.size();
    address_taken.assign(n, false);
    // Per block: what it reads before writing it (use) and what it writes whole (def), backwards.
    std::vector<std::vector<bool>> use(f.blocks.size(), std::vector<bool>(n, false));
    std::vector<std::vector<bool>> def(f.blocks.size(), std::vector<bool>(n, false));
    auto read = [&](std::size_t b, LocalId l) {
        if (!def[b][l]) use[b][l] = true;
    };
    auto read_place = [&](std::size_t b, const Place& p) {
        if (!p.global) read(b, p.local);
    };
    for (std::size_t b = 0; b < f.blocks.size(); ++b) {
        // Forwards: a read counts as a use unless a whole write came before it in the block.
        for (const Statement& s : f.blocks[b].statements) {
            for (const Operand& o : s.value.operands) {
                if (o.kind == Operand::Kind::constant) continue;
                if (o.kind == Operand::Kind::ref && !o.place.global) {
                    bool through = std::any_of(o.place.projections.begin(), o.place.projections.end(),
                                               [](const Projection& j) { return j.kind == Projection::Kind::deref; });
                    if (!through) address_taken[o.place.local] = true;
                }
                read_place(b, o.place);
            }
            switch (s.kind) {
            case Statement::Kind::assign:
                if (!s.place.global && s.place.projections.empty()) {
                    def[b][s.place.local] = true;
                } else {
                    read_place(b, s.place);
                }
                break;
            case Statement::Kind::drop:
                read_place(b, s.place);
                if (s.if_flag) read(b, s.local);
                break;
            default: break;
            }
        }
        const Terminator& t = f.blocks[b].terminator;
        if (t.kind == Terminator::Kind::branch && t.condition.kind != Operand::Kind::constant) read_place(b, t.condition.place);
        if (t.kind == Terminator::Kind::yield_ && b != 0) read(b, f.yield_local);
    }
    // Live-in per block, to a fixed point: live_in = use | (live_out & ~def).
    std::vector<std::vector<bool>> live(f.blocks.size(), std::vector<bool>(n, false));
    for (bool changed = true; changed;) {
        changed = false;
        for (std::size_t b = f.blocks.size(); b-- > 0;) {
            std::vector<bool> out(n, false);
            for (BlockId next : successors(f.blocks[b].terminator)) {
                for (std::size_t i = 0; i < n; ++i) out[i] = out[i] || live[next][i];
            }
            for (std::size_t i = 0; i < n; ++i) {
                bool in = use[b][i] || (out[i] && !def[b][i]);
                if (in && !live[b][i]) {
                    live[b][i] = true;
                    changed    = true;
                }
            }
        }
    }
    return live;
}

bool scalar(const types::Type* t) {
    return t && (t->is_integer() || t->is_float() || t->is(types::Kind::bool_) || t->is(types::Kind::char_));
}

}   // namespace

std::vector<bool> frame_locals(const Function& f) {
    const std::size_t n = f.locals.size();
    std::vector<bool> frame;
    std::vector<std::vector<bool>> live = live_in(f, frame);   // an address taken may outlive the resume
    for (std::size_t i = 1; i < n; ++i) frame[i] = frame[i] || f.locals[i].is_param || f.locals[i].symbol;
    for (std::size_t b = 0; b < f.blocks.size(); ++b) {
        const Terminator& t = f.blocks[b].terminator;
        if (t.kind != Terminator::Kind::yield_) continue;
        for (BlockId next : successors(t)) {
            for (std::size_t i = 1; i < n; ++i) frame[i] = frame[i] || live[next][i];
        }
    }
    frame[0] = false;
    if (f.is_resumable) frame[f.waker_local] = false;   // each poll brings its own
    return frame;
}

bool holds_own_addresses(const Function& f) {
    const std::size_t n = f.locals.size();
    // Which locals may hold an address of the frame, to a fixed point: an operand that takes a
    // local's address, or reads a value that may hold one, taints what it goes into.
    std::vector<bool> tainted(n, false);
    auto carries = [&](const Operand& o) {
        if (o.kind == Operand::Kind::constant || o.place.global) return false;
        bool through = std::any_of(o.place.projections.begin(), o.place.projections.end(),
                                   [](const Projection& j) { return j.kind == Projection::Kind::deref; });
        if (o.kind == Operand::Kind::ref) return !through || tainted[o.place.local];
        return tainted[o.place.local] && !scalar(o.place.type);
    };
    for (bool changed = true; changed;) {
        changed = false;
        for (const Block& block : f.blocks) {
            for (const Statement& s : block.statements) {
                if (s.kind != Statement::Kind::assign || s.place.global || tainted[s.place.local] || scalar(s.value.type)) continue;
                if (std::any_of(s.value.operands.begin(), s.value.operands.end(), carries)) {
                    tainted[s.place.local] = true;
                    changed                = true;
                }
            }
        }
    }
    std::vector<bool>              ignored;
    std::vector<std::vector<bool>> live = live_in(f, ignored);
    for (std::size_t b = 1; b < f.blocks.size(); ++b) {
        const Terminator& t = f.blocks[b].terminator;
        if (t.kind != Terminator::Kind::yield_) continue;
        for (BlockId next : successors(t)) {
            for (std::size_t i = 1; i < n; ++i) {
                if (live[next][i] && tainted[i]) return true;
            }
        }
    }
    return false;
}

std::string print(const Function& f, const std::string& name) {
    std::string params;
    for (std::size_t i = 1; i <= f.param_count; ++i) params += std::format("{}_{}: {}", i == 1 ? "" : ", ", i, type_text(f.locals[i].type));
    std::string out = std::format("{}fn {}({})", f.is_resumable ? "resumable " : "", name, params);
    if (f.returns_value()) out += " -> " + type_text(f.result());
    out += " {\n";
    for (std::size_t i = 0; i < f.locals.size(); ++i) {
        if (i == 0 && !f.returns_value()) continue;
        const Local& l = f.locals[i];
        std::string  decl = std::format("    let _{}: {};", i, type_text(l.type));
        std::string  note = i == 0 ? "the result" : l.name;
        if (!note.empty()) decl += std::string(decl.size() < 32 ? 32 - decl.size() : 1, ' ') + "// " + note;
        out += decl + "\n";
    }
    for (std::size_t b = 0; b < f.blocks.size(); ++b) {
        const std::string& label = f.blocks[b].label;
        out += std::format("\n    bb{}{}: {{\n", b, label.empty() ? "" : " (" + label + ")");
        for (const Statement& s : f.blocks[b].statements) {
            switch (s.kind) {
            case Statement::Kind::assign: out += std::format("        {} = {};\n", place_text(s.place), rvalue_text(s.value)); break;
            case Statement::Kind::storage_live: out += std::format("        storage_live _{};\n", s.local); break;
            case Statement::Kind::eval: out += std::format("        {};\n", rvalue_text(s.value)); break;
            case Statement::Kind::assert_: {
                std::vector<std::string> ops;
                for (const Operand& o : s.value.operands) ops.push_back(operand_text(o));
                std::string rest;
                for (std::size_t i = 1; i < ops.size(); ++i) rest += ", " + ops[i];
                switch (s.assert_kind) {
                case Statement::AssertKind::overflow:
                    out += std::format("        assert {} else overflow({}{});\n", ops[0], s.text, rest);
                    break;
                case Statement::AssertKind::division_by_zero:
                    out += std::format("        assert {} else division_by_zero({});\n", ops[0], s.text);
                    break;
                case Statement::AssertKind::shift_range:
                    out += std::format("        assert shift_count_in_range({}, {});\n", s.text, ops[0]);
                    break;
                }
                break;
            }
            case Statement::Kind::panic:
                out += std::format("        panic {};\n", s.message ? "(the message)" : "\"" + s.text + "\"");
                break;
            case Statement::Kind::drop:
                out += std::format("        drop {}{};\n", place_text(s.place), s.if_flag ? std::format(" if _{}", s.local) : "");
                break;
            case Statement::Kind::note: {
                static const char* names[] = {"cond_enter", "cond_leave", "loop_enter", "loop_leave", "owned", "call", "move",
                                              "moved", "implicit_move", "copy", "conversion", "condition", "format", "drops"};
                out += std::format("        note {};\n", names[static_cast<int>(s.note)]);
                break;
            }
            case Statement::Kind::check:
                if (!s.text.empty()) out += std::format("        check {} at the call of {};\n", rvalue_text(s.value), s.text);
                else out += std::format("        check {}{};\n", rvalue_text(s.value), s.check && s.check->is_entry ? " at entry" : "");
                break;
            }
        }
        const Terminator& t = f.blocks[b].terminator;
        switch (t.kind) {
        case Terminator::Kind::none: out += "        <no terminator>;\n"; break;
        case Terminator::Kind::goto_: out += std::format("        goto -> bb{};\n", t.target); break;
        case Terminator::Kind::branch:
            out += std::format("        branch {} -> [true: bb{}, false: bb{}];\n", operand_text(t.condition), t.target, t.otherwise);
            break;
        case Terminator::Kind::return_: out += "        return;\n"; break;
        case Terminator::Kind::unreachable: out += "        unreachable;\n"; break;
        case Terminator::Kind::yield_:
            out += std::format("        {} -> [resume: bb{}, drop: bb{}];\n", b == 0 ? std::string("start") : f.is_resumable ? std::string("await") : std::format("yield _{}", f.yield_local),
                               t.target, t.otherwise);
            break;
        }
        out += "    }\n";
    }
    if (!f.proven.empty()) {
        std::string list;
        for (const ProvenCheck& c : f.proven) list += (list.empty() ? "" : ", ") + c.what;
        out += std::format("\n    // proven, so removed: {}\n", list);
    }
    if (!f.hoisted.empty()) {
        std::string list;
        for (const ProvenCheck& c : f.hoisted) list += (list.empty() ? "" : ", ") + c.what;
        out += std::format("{}    // checked before the loop, so not in its copy: {}\n", f.proven.empty() ? "\n" : "", list);
    }
    return out + "}\n";
}

std::vector<std::string> verify(const Function& f) {
    std::vector<std::string> problems;
    auto problem = [&](std::string text) { problems.push_back(std::move(text)); };
    if (f.locals.empty()) {
        problem("no local 0 (the result)");
        return problems;
    }
    if (f.blocks.empty()) problem("no entry block");
    if (f.param_count + 1 > f.locals.size()) problem("fewer locals than parameters");
    for (std::size_t i = 1; i <= f.param_count && i < f.locals.size(); ++i) {
        if (!f.locals[i].is_param) problem(std::format("_{} is not a parameter", i));
    }
    auto check_place = [&](const Place& p, const std::string& where) {
        if (!p.global && p.local >= f.locals.size()) {
            problem(std::format("{}: _{} does not exist", where, p.local));
            return;
        }
        const types::Type* t = p.global ? p.global_type : f.locals[p.local].type;
        for (const Projection& pr : p.projections) {
            if (pr.kind == Projection::Kind::element) {
                if (t && t->is(types::Kind::closure)) {   // a lambda's capture (the verifier doesn't know the lambda)
                    t = pr.type;
                    continue;
                }
                if (!t || !t->is(types::Kind::tuple) || pr.index >= t->args.size() || t->args[pr.index] != pr.type) {
                    problem(std::format("{}: .{} is not an element of {}", where, pr.index, type_text(t)));
                    return;
                }
                t = pr.type;
                continue;
            }
            if (pr.kind == Projection::Kind::payload) {
                if (!t || !t->is(types::Kind::user) || !pr.field || pr.field->parent != t->symbol) {
                    problem(std::format("{}: {} is not an alternative of {}", where, pr.field ? pr.field->name : "?", type_text(t)));
                    return;
                }
                t = pr.type;
                continue;
            }
            if (pr.kind == Projection::Kind::deref) {
                if (!t || !(t->is(types::Kind::reference) || t->is(types::Kind::pointer)) || t->inner != pr.type) {
                    problem(std::format("{}: {} can't be dereferenced", where, type_text(t)));
                    return;
                }
                t = pr.type;
                continue;
            }
            bool owned = false;   // a field of the type or of one of its bases
            for (const sema::Symbol* s = t && t->is(types::Kind::user) ? t->symbol : nullptr; s && pr.field; s = s->base_class()) {
                owned |= pr.field->parent == s;
            }
            if (!owned) {
                problem(std::format("{}: .{} is not a field of {}", where, pr.field ? pr.field->name : "?", type_text(t)));
                return;
            }
            t = pr.type;
        }
        if (t != p.type) problem(std::format("{}: {} has type {}, not {}", where, place_text(p), type_text(t), type_text(p.type)));
    };
    auto operand_type = [&](const Operand& o, const std::string& where) -> const types::Type* {
        if (o.kind == Operand::Kind::constant) return o.constant.type;
        check_place(o.place, where);
        bool address = o.ref_type && (o.ref_type->is(types::Kind::reference) || o.ref_type->is(types::Kind::pointer));
        if (o.kind == Operand::Kind::ref && (!address || !derives(o.place.type, o.ref_type->inner))) {
            problem(std::format("{}: {} is not a reference to {}", where, type_text(o.ref_type), place_text(o.place)));
        }
        return o.type();
    };
    // A value of type `from` can go where `to` is expected: `nullptr` or any raw pointer into a raw
    // pointer (all are addresses), a reference into a reference to a base or with less `mut`, a
    // string literal into a `std::str`.
    auto fits = [](const types::Type* from, const types::Type* to) {
        if (from == to) return true;
        if (!from || !to) return false;
        if (from->is(types::Kind::static_str)) return to->is(types::Kind::external) && to->name == "std::str";   // a literal is a str
        if (to->is(types::Kind::pointer)) return from->is(types::Kind::nullptr_) || from->is(types::Kind::pointer);
        if (to->is(types::Kind::reference) && from->is(types::Kind::reference)) {
            return derives(from->inner, to->inner) && (from->is_mut || !to->is_mut);
        }
        if (to->is(types::Kind::reference) && from->is(types::Kind::pointer) && from->inner == to->inner) {   // `*p` of an interface pointer: the same pair
            return to->inner && to->inner->symbol && to->inner->symbol->kind == sema::SymbolKind::interface;
        }
        return false;
    };
    auto check_target = [&](BlockId b, const std::string& where) {
        if (b >= f.blocks.size()) problem(std::format("{}: bb{} does not exist", where, b));
    };
    for (std::size_t b = 0; b < f.blocks.size(); ++b) {
        const Block& block = f.blocks[b];
        for (std::size_t i = 0; i < block.statements.size(); ++i) {
            const Statement& s     = block.statements[i];
            std::string      where = std::format("bb{}[{}]", b, i);
            if (s.kind == Statement::Kind::storage_live) {
                if (s.local >= f.locals.size()) problem(where + ": storage_live of a local that does not exist");
                continue;
            }
            if (s.kind == Statement::Kind::note) continue;   // nothing runs
            if (s.kind == Statement::Kind::assert_) {
                std::vector<const types::Type*> ops;
                for (const Operand& o : s.value.operands) ops.push_back(operand_type(o, where));
                bool shift = s.assert_kind == Statement::AssertKind::shift_range;
                if (ops.empty() || (!shift && (!ops[0] || !ops[0]->is(types::Kind::bool_)))) {
                    problem(where + ": an assert needs its condition");
                }
                continue;
            }
            if (s.kind == Statement::Kind::panic) {
                if (!s.message && s.text.empty()) problem(where + ": a panic without a message");
                continue;
            }
            if (s.kind == Statement::Kind::drop) {
                check_place(s.place, where);
                if (s.if_flag && (s.local >= f.locals.size() || !f.locals[s.local].type->is(types::Kind::bool_))) {
                    problem(where + ": the drop flag is not a bool local");
                }
                continue;
            }
            const Rvalue& r = s.value;
            std::vector<const types::Type*> ops;
            for (const Operand& o : r.operands) ops.push_back(operand_type(o, where));
            switch (r.kind) {
            case Rvalue::Kind::use:
                if (ops.size() != 1) problem(where + ": a use takes one operand");
                else if (!fits(ops[0], r.type)) {
                    problem(std::format("{}: the operand has type {}, the value {}", where, type_text(ops[0]), type_text(r.type)));
                }
                break;
            case Rvalue::Kind::binary:
                if (ops.size() != 2) problem(where + ": a binary operation takes two operands");
                else if (!fits(ops[0], r.operand_type)) {
                    problem(std::format("{}: the left operand has type {}, not {}", where, type_text(ops[0]), type_text(r.operand_type)));
                }
                break;
            case Rvalue::Kind::unary:
                if (ops.size() != 1) problem(where + ": a unary operation takes one operand");
                break;
            case Rvalue::Kind::aggregate:
                if (ops.size() != r.fields.size()) problem(where + ": an aggregate needs one operand per field it sets");
                break;
            case Rvalue::Kind::default_:
                if (!ops.empty()) problem(where + ": 'default' takes no operands");
                break;
            case Rvalue::Kind::cast:
                if (ops.size() != 1) problem(where + ": a cast takes one operand");
                else if (!fits(ops[0], r.operand_type)) {
                    problem(std::format("{}: the operand has type {}, not {}", where, type_text(ops[0]), type_text(r.operand_type)));
                }
                break;
            case Rvalue::Kind::call:
                if (!r.callee && r.operands.empty()) problem(where + ": a call without a function");
                break;
            case Rvalue::Kind::closure:
                if (!r.lambda || r.lambda->captures.size() != r.operands.size()) problem(where + ": a closure takes one operand per capture");
                break;
            case Rvalue::Kind::callable:
                if (ops.size() != 1) problem(where + ": a callable is made from one closure");
                break;
            case Rvalue::Kind::list:
                if (!r.list || r.list->elements.size() != ops.size()) problem(where + ": a list takes one operand per element");
                break;
            case Rvalue::Kind::format_args:
                if (!r.format) problem(where + ": format arguments without their f-string");
                break;
            case Rvalue::Kind::convert:
                if (ops.size() != 1) problem(where + ": a conversion takes one operand");
                break;
            case Rvalue::Kind::equal:
                if (ops.size() != 2 || r.operands[0].kind != Operand::Kind::ref || r.operands[1].kind != Operand::Kind::ref) {
                    problem(where + ": an equality takes refs to the two objects");
                }
                break;
            case Rvalue::Kind::tuple:
                if (!r.type || !r.type->is(types::Kind::tuple) || r.type->args.size() != ops.size()) problem(where + ": a tuple takes one operand per element");
                break;
            case Rvalue::Kind::clone:
                if (ops.size() != 1 || r.operands[0].kind != Operand::Kind::ref) problem(where + ": a clone takes a ref to the object");
                break;
            case Rvalue::Kind::resume: {
                bool resumable = !r.operands.empty() && r.operands[0].ref_type && types::strip_ref(r.operands[0].ref_type)->is_resumable();
                if (r.operands.size() != (resumable ? 2u : 1u) || r.operands[0].kind != Operand::Kind::ref) {
                    problem(where + (resumable ? ": a poll takes a reference to the resumable and the waker"
                                               : ": a resume takes a reference to the generator"));
                }
                break;
            }
            case Rvalue::Kind::builtin:
                if (!r.builtin_call && !r.builtin_expr) problem(where + ": a builtin without its call");
                break;
            case Rvalue::Kind::checked:
                if (ops.size() != 2 || !r.type || !r.type->is(types::Kind::tuple)) problem(where + ": a checked operation gives a pair");
                break;
            case Rvalue::Kind::tag_is:
                if (ops.size() != 1 || r.operands[0].kind != Operand::Kind::ref || !r.alternative) {
                    problem(where + ": a tag test takes a ref and an alternative");
                }
                break;
            case Rvalue::Kind::alternative:
                if (!r.alternative || ops.size() > 1) problem(where + ": an alternative takes at most its payload");
                break;
            }
            if (s.kind == Statement::Kind::assign) {
                check_place(s.place, where);
                if (!fits(r.type, s.place.type)) {
                    problem(std::format("{}: a value of type {} goes into {} of type {}", where, type_text(r.type), place_text(s.place),
                                        type_text(s.place.type)));
                }
            }
        }
        const Terminator& t     = block.terminator;
        std::string       where = std::format("bb{}", b);
        switch (t.kind) {
        case Terminator::Kind::none: problem(where + ": no terminator"); break;
        case Terminator::Kind::goto_: check_target(t.target, where); break;
        case Terminator::Kind::branch: {
            const types::Type* ct = operand_type(t.condition, where);
            if (!ct || !ct->is(types::Kind::bool_)) problem(std::format("{}: the condition has type {}, not bool", where, type_text(ct)));
            check_target(t.target, where);
            check_target(t.otherwise, where);
            break;
        }
        case Terminator::Kind::yield_:
            if (!f.is_generator && !f.is_resumable) problem(where + ": a yield outside a generator or resumable function");
            if (b != 0 && f.is_generator && (f.yield_local == 0 || f.yield_local >= f.locals.size())) problem(where + ": a yield without its local");
            check_target(t.target, where);
            check_target(t.otherwise, where);
            break;
        case Terminator::Kind::return_:
        case Terminator::Kind::unreachable: break;
        }
    }
    // Every block is reachable from the entry (the lowering removes the others).
    std::vector<bool> seen(f.blocks.size(), false);
    std::vector<BlockId> work{0};
    while (!work.empty() && !f.blocks.empty()) {
        BlockId b = work.back();
        work.pop_back();
        if (b >= f.blocks.size() || seen[b]) continue;
        seen[b] = true;
        for (BlockId n : successors(f.blocks[b].terminator)) work.push_back(n);
    }
    for (std::size_t b = 0; b < f.blocks.size(); ++b) {
        if (!seen[b]) problem(std::format("bb{} cannot be reached", b));
    }
    return problems;
}

namespace {

// What a local that needs dropping may hold at a point: a value, nothing, or either (a bit each).
enum : std::uint8_t { holds = 1, empty = 2 };

constexpr std::size_t untracked = static_cast<std::size_t>(-1);

bool is_whole(const Place& p) { return !p.global && p.projections.empty(); }

// The effect of `s` on the tracked locals: a move empties, an assignment fills, a drop empties.
void transfer(const Statement& s, const std::vector<std::size_t>& index, std::vector<std::uint8_t>& state) {
    for (const Operand& o : s.value.operands) {
        if (o.kind == Operand::Kind::move && is_whole(o.place) && index[o.place.local] != untracked) state[index[o.place.local]] = empty;
    }
    bool whole = is_whole(s.place) && s.place.local < index.size() && index[s.place.local] != untracked;
    if (s.kind == Statement::Kind::assign && whole) state[index[s.place.local]] = holds;
    if (s.kind == Statement::Kind::drop && whole) state[index[s.place.local]] = empty;
}

Statement set_flag(LocalId flag, const types::Type* bool_type, bool value, Span span) {
    Statement s;
    s.kind  = Statement::Kind::assign;
    s.place = Place{};
    s.place.local = flag;
    s.place.type  = bool_type;
    s.value.kind  = Rvalue::Kind::use;
    s.value.type  = bool_type;
    Operand o;
    o.kind     = Operand::Kind::constant;
    o.constant = Constant{bool_type, nullptr, value ? 1u : 0u};
    s.value.operands.push_back(o);
    s.span = span;
    return s;
}

}   // namespace

void elaborate_drops(Function& f, const types::Type* bool_type) {
    std::vector<std::size_t> index(f.locals.size(), untracked);   // the tracked locals' numbers
    std::vector<LocalId> tracked;
    for (LocalId l = 1; l < f.locals.size(); ++l) {
        if (!f.locals[l].owned) continue;
        index[l] = tracked.size();
        tracked.push_back(l);
    }
    if (tracked.empty() || f.blocks.empty()) return;
    std::vector<std::uint8_t> start(tracked.size());
    for (std::size_t i = 0; i < tracked.size(); ++i) start[i] = f.locals[tracked[i]].is_param ? holds : empty;

    // Forward dataflow to a fixed point: what each block starts with is what its predecessors end with, joined.
    std::vector<std::vector<std::uint8_t>> in(f.blocks.size());
    in[0] = start;
    std::vector<BlockId> work{0};
    while (!work.empty()) {
        BlockId b = work.back();
        work.pop_back();
        std::vector<std::uint8_t> state = in[b];
        for (const Statement& s : f.blocks[b].statements) transfer(s, index, state);
        for (BlockId n : successors(f.blocks[b].terminator)) {
            bool changed = in[n].empty();
            if (changed) {
                in[n] = state;
            } else {
                for (std::size_t i = 0; i < state.size(); ++i) {
                    std::uint8_t joined = in[n][i] | state[i];
                    changed |= joined != in[n][i];
                    in[n][i] = joined;
                }
            }
            if (changed) work.push_back(n);
        }
    }

    // The locals some drop finds maybe holding a value get a flag.
    std::vector<LocalId> flag(tracked.size(), 0);
    for (std::size_t b = 0; b < f.blocks.size(); ++b) {
        if (in[b].empty()) continue;
        std::vector<std::uint8_t> state = in[b];
        for (const Statement& s : f.blocks[b].statements) {
            if (s.kind == Statement::Kind::drop && is_whole(s.place) && index[s.place.local] != untracked) {
                std::size_t i = index[s.place.local];
                if (state[i] == (holds | empty) && !flag[i]) {
                    const Local& l = f.locals[tracked[i]];
                    f.locals.push_back(Local{bool_type, "drop." + (l.name.empty() ? std::to_string(tracked[i]) : l.name), nullptr, l.span});
                    flag[i] = static_cast<LocalId>(f.locals.size() - 1);
                }
            }
            transfer(s, index, state);
        }
    }

    // Rewrite: keep, remove or flag each drop; keep the flags up to date.
    for (std::size_t b = 0; b < f.blocks.size(); ++b) {
        if (in[b].empty()) continue;
        std::vector<std::uint8_t> state = in[b];
        std::vector<Statement>    out;
        if (b == 0) {
            for (std::size_t i = 0; i < tracked.size(); ++i) {
                if (flag[i]) out.push_back(set_flag(flag[i], bool_type, start[i] == holds, f.locals[tracked[i]].span));
            }
        }
        for (Statement& s : f.blocks[b].statements) {
            bool tracked_drop = s.kind == Statement::Kind::drop && is_whole(s.place) && index[s.place.local] != untracked;
            std::vector<std::uint8_t> before = state;
            transfer(s, index, state);
            if (tracked_drop) {
                std::size_t i = index[s.place.local];
                if (before[i] == empty) continue;   // nothing to drop on any path
                if (before[i] == (holds | empty)) {
                    s.if_flag = true;
                    s.local   = flag[i];
                    out.push_back(std::move(s));
                    continue;
                }
                Span span = s.span;
                out.push_back(std::move(s));
                if (flag[i]) out.push_back(set_flag(flag[i], bool_type, false, span));
                continue;
            }
            Span span = s.span;
            out.push_back(std::move(s));
            for (std::size_t i = 0; i < tracked.size(); ++i) {
                if (flag[i] && before[i] != state[i]) out.push_back(set_flag(flag[i], bool_type, state[i] == holds, span));
            }
        }
        f.blocks[b].statements = std::move(out);
    }
}

void place_result(Function& f, const types::Type* void_type) {
    if (f.is_generator || f.is_resumable || !f.returns_value()) return;
    const types::Type* rt = f.result();   // a number stays in a register anyway
    if (!rt->is(types::Kind::user) && !rt->is(types::Kind::array) && !rt->is(types::Kind::tuple)) return;
    // The local every `_0 = copy|move _t` names, and that local 0 appears nowhere else.
    std::optional<LocalId> chosen;
    bool                   other = false;
    auto names_result = [](const Place& p) { return !p.global && p.local == 0; };
    for (const Block& b : f.blocks) {
        for (const Statement& st : b.statements) {
            bool whole = st.kind == Statement::Kind::assign && names_result(st.place) && st.place.projections.empty();
            if (whole && st.value.kind == Rvalue::Kind::use && st.value.operands.size() == 1) {
                const Operand& o = st.value.operands[0];
                if ((o.kind == Operand::Kind::copy || o.kind == Operand::Kind::move) && !o.place.global && o.place.projections.empty() &&
                    o.place.local != 0) {
                    if (chosen && *chosen != o.place.local) return;
                    chosen = o.place.local;
                    continue;
                }
            }
            bool by_local = st.kind == Statement::Kind::storage_live || st.kind == Statement::Kind::drop;
            bool by_place = st.kind == Statement::Kind::assign || st.kind == Statement::Kind::drop;
            if ((by_place && names_result(st.place)) || (by_local && st.local == 0)) other = true;
            for (const Operand& o : st.value.operands) other = other || ((o.kind != Operand::Kind::constant) && names_result(o.place));
        }
        const Operand& c = b.terminator.condition;
        if (b.terminator.kind == Terminator::Kind::branch && c.kind != Operand::Kind::constant && names_result(c.place)) other = true;
    }
    if (!chosen || other) return;
    LocalId t = *chosen;
    if (t <= f.param_count || t == f.yield_local || f.locals[t].type != f.locals[0].type) return;
    for (const Block& b : f.blocks) {
        for (const Statement& st : b.statements) {
            if (st.kind == Statement::Kind::drop && (st.local == t || (!st.place.global && st.place.local == t))) return;   // may be dropped
            if (std::find(st.value.reads.begin(), st.value.reads.end(), t) != st.value.reads.end()) return;   // the AST's code reads its slot
            if (st.bound_this == t) return;
            for (const auto& binding : st.bindings) {
                if (binding.second == t) return;
            }
        }
    }
    // Rename: every use of `t` is the result's.
    auto rename = [&](Place& p) {
        if (!p.global && p.local == t) p.local = 0;
    };
    for (Block& b : f.blocks) {
        std::vector<Statement> kept;
        for (Statement& st : b.statements) {
            bool self = st.kind == Statement::Kind::assign && names_result(st.place) && st.place.projections.empty() &&
                        st.value.kind == Rvalue::Kind::use && st.value.operands.size() == 1 && !st.value.operands[0].place.global &&
                        st.value.operands[0].kind != Operand::Kind::constant && st.value.operands[0].place.local == t;
            if (self) continue;
            bool names_local = st.kind == Statement::Kind::storage_live ||
                               (st.kind == Statement::Kind::note && (st.note == Statement::NoteKind::owned || st.note == Statement::NoteKind::moved));
            if (names_local && st.local == t) st.local = 0;
            if (st.kind == Statement::Kind::assign || st.kind == Statement::Kind::drop) rename(st.place);
            for (Operand& o : st.value.operands) {
                if (o.kind != Operand::Kind::constant) rename(o.place);
            }
            for (LocalId& d : st.dropped) {
                if (d == t) d = 0;
            }
            kept.push_back(std::move(st));
        }
        b.statements = std::move(kept);
        if (b.terminator.kind == Terminator::Kind::branch && b.terminator.condition.kind != Operand::Kind::constant) rename(b.terminator.condition.place);
    }
    // The debugger shows the result under the variable's name.
    f.locals[0].name = f.locals[t].name;
    f.locals[0].span = f.locals[t].span;
    f.locals[t].name.clear();
    f.locals[t].symbol = nullptr;
    if (void_type) f.locals[t].type = void_type;   // unused now: no slot
}

}   // namespace edax::eir
