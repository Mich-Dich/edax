#include "project.hpp"
#include "edax/eir.hpp"
#include "edax/llvm_backend.hpp"
#include "edax_test.hpp"

using edax_test::Project;

namespace {

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

const char* const program_text = R"(
import std;
struct point {
    i32 x;
    i32 y = 7;
}

u32 sum_to(u32 n) {
    mut u32 total = 0;
    for (u32 i : 0..n) {
        total += i;
    }
    return total;
}

bool either(bool a, i32 b) {
    return a || b > 2;
}

point moved(point p, i32 d) {
    mut point q = p;
    q.x += d;
    return q;
}

u64 widen(u8 x) {
    return cast<u64>(x) * 3;
}

struct counter {
    u32 n;
    u32 get() { return this.n; }
    void bump(u32 by) mut { this.n += by; }
    u32 total(u32& extra) { return this.get() + extra; }
}

class shape {
    u32 sides;
    u32 count() move { return this.sides; }
}

class noisy {
    u32 id;
    ~noisy() {}
}

noisy make(u32 id) { return noisy{ .id = id }; }

u32 keep(noisy n) { return n.id; }

u32 owners(bool give) {
    noisy a = make(1);
    mut noisy b = make(2);
    mut u32 total = 0;
    if (give) {
        total += keep(move a);
    }
    b = make(3);
    make(4);
    return total + b.id;
}

static mut u32 calls = 0;

enum mode : u8 { slow, fast }

u32 checked_twice(u32 x, mode m, std::raw_ptr<mut u32> out) {
    run_time check (x < 100) else "too big";
    unsafe { calls += 1; }
    if (m == mode::fast && out) {
        unsafe { *out = x; }
    }
    return x * 2;
}

std::option<u32> half(u32 x) {
    if (x % 2 == 1) { return std::none; }
    return std::some(x / 2);
}

std::option<u32> quarter(u32 x) {
    u32 h = half(x)?;
    return half(h);
}

u32 sort_of(std::option<u32> v) {
    return match (v) {
        std::some(0) => 0,
        std::some(n) => n,
        std::none => half(3).value_or(7),
    };
}

i32 ratio(i32 a, i32 b) { return a / b; }

u32 second(mut std::darray<u32>& xs) {
    xs[1] += 1;
    return xs[1] << 2;
}

u32 next_index(u32 i, u32 n) {
    if (i < n) { return i + 1; }
    return 0;
}

u32 count_up(u32 n) {
    mut u32 c = 0;
    for (u32 i : 0..n) { c += 1; }
    return c;
}

i32 main() {
    return 0;
}
)";

const edax::sema::Symbol* function(Project& p, const std::string& name) {
    const edax::sema::Symbol* s = p.program.entry ? p.program.entry->item(name) : nullptr;
    REQUIRE(s != nullptr);
    return s;
}

} // namespace

TEST_CASE("eir: a for loop over a range lowers to blocks with a hidden counter") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    edax::eir::Lowered l = edax::eir::lower(function(p, "sum_to"), *p.program.types);
    REQUIRE(l.function.has_value());
    CHECK(edax::eir::verify(*l.function).empty());
    std::string text = edax::eir::print(*l.function, "sum_to");
    CHECK(contains(text, "fn sum_to(_1: u32) -> u32 {"));
    CHECK(contains(text, "_5 = Lt(copy _4, copy _3);"));
    CHECK(contains(text, "= CheckedAdd(copy _2, copy _6);"));   // the overflow check is written out
    CHECK(contains(text, "else overflow(+, copy _2, copy _6);"));
    CHECK(contains(text, "_4 = AddWrap(copy _4, const 1_u32);"));
    CHECK(contains(text, "_0 = copy _2;\n        return;"));
}

TEST_CASE("eir: '||' becomes a branch over a bool temporary") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    edax::eir::Lowered l = edax::eir::lower(function(p, "either"), *p.program.types);
    REQUIRE(l.function.has_value());
    CHECK(edax::eir::verify(*l.function).empty());
    std::string text = edax::eir::print(*l.function, "either");
    CHECK(contains(text, "_0 = copy _1;"));
    CHECK(contains(text, "branch copy _0 -> [true: bb"));
    CHECK(contains(text, "_0 = Gt(copy _2, const 2_i32);"));
}

TEST_CASE("eir: fields are places, struct values are aggregates, casts are values") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    edax::eir::Lowered m = edax::eir::lower(function(p, "moved"), *p.program.types);
    REQUIRE(m.function.has_value());
    CHECK(edax::eir::verify(*m.function).empty());
    CHECK(contains(edax::eir::print(*m.function, "moved"), "= CheckedAdd(copy _3.x, copy _2);"));
    edax::eir::Lowered w = edax::eir::lower(function(p, "widen"), *p.program.types);
    REQUIRE(w.function.has_value());
    CHECK(contains(edax::eir::print(*w.function, "widen"), "= cast<u64>(copy _1);"));
}

TEST_CASE("eir: methods take `this` as a reference, places go through references") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    const edax::sema::Symbol* counter = function(p, "counter");
    edax::eir::Lowered bump = edax::eir::lower(counter->members.at("bump").front(), *p.program.types);
    REQUIRE(bump.function.has_value());
    CHECK(edax::eir::verify(*bump.function).empty());
    std::string text = edax::eir::print(*bump.function, "counter::bump");
    CHECK(contains(text, "fn counter::bump(_1: mut counter&, _2: u32) {"));
    CHECK(contains(text, "= CheckedAdd(copy (*_1).n, copy _2);"));
    edax::eir::Lowered total = edax::eir::lower(counter->members.at("total").front(), *p.program.types);
    REQUIRE(total.function.has_value());
    text = edax::eir::print(*total.function, "counter::total");
    CHECK(contains(text, "= counter::get(&(*_1));"));
    CHECK(contains(text, ", copy (*_2));"));
}

TEST_CASE("eir: checks, globals, enums and raw pointers") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    edax::eir::Lowered l = edax::eir::lower(function(p, "checked_twice"), *p.program.types);
    REQUIRE(l.function.has_value());
    CHECK(edax::eir::verify(*l.function).empty());
    std::string text = edax::eir::print(*l.function, "checked_twice");
    CHECK(contains(text, "check copy _4 at entry;"));
    CHECK(contains(text, "= CheckedAdd(copy @calls, const 1_u32);"));
    CHECK(contains(text, "Eq(copy _2, const mode::fast)"));
    CHECK(contains(text, "Ne(copy _3, const nullptr)"));
    CHECK(contains(text, "(*_3) = copy _1;"));
}

TEST_CASE("eir: owned values are moved and dropped; drop elaboration adds a flag only where needed") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    edax::eir::Lowered l = edax::eir::lower(function(p, "owners"), *p.program.types);
    REQUIRE(l.function.has_value());
    CHECK(edax::eir::verify(*l.function).empty());
    std::string text = edax::eir::print(*l.function, "owners");
    CHECK(contains(text, "keep(move _2)"));                 // `a` moves into the call
    CHECK(contains(text, "// drop.a"));                    // moved on one path only: a flag
    CHECK(contains(text, "drop _2 if _"));
    CHECK(contains(text, "drop _3;\n        _3 = move _"));  // the old `b` goes before the new one comes
    CHECK(!contains(text, "// drop.b"));                   // always holding a value: no flag
}

TEST_CASE("eir: enums: alternatives, tag tests, payload places, match, try and value_or") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    edax::eir::Lowered q = edax::eir::lower(function(p, "quarter"), *p.program.types);
    REQUIRE(q.function.has_value());
    CHECK(edax::eir::verify(*q.function).empty());
    std::string text = edax::eir::print(*q.function, "quarter");
    CHECK(contains(text, "= Is(&_"));                         // the `?` tests the tag
    CHECK(contains(text, "_0 = std::option::none;"));   // and returns `none`
    edax::eir::Lowered s = edax::eir::lower(function(p, "sort_of"), *p.program.types);
    REQUIRE(s.function.has_value());
    CHECK(edax::eir::verify(*s.function).empty());
    text = edax::eir::print(*s.function, "sort_of");
    CHECK(contains(text, "Eq(copy (_1 as some), const 0_u32)"));   // a literal inside the payload
    CHECK(contains(text, "= copy (_1 as some);"));                 // the binding copies the payload
    CHECK(contains(text, "(arm.next)"));
}

TEST_CASE("eir: checks are asserts, indexing calls operator[]") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    edax::eir::Lowered r = edax::eir::lower(function(p, "ratio"), *p.program.types);
    REQUIRE(r.function.has_value());
    CHECK(edax::eir::verify(*r.function).empty());
    std::string text = edax::eir::print(*r.function, "ratio");
    CHECK(contains(text, "else division_by_zero(/);"));
    CHECK(contains(text, "Eq(copy _1, const -2147483648_i32)"));
    CHECK(contains(text, "else overflow(/, copy _1, copy _2);"));
    CHECK(contains(text, "_0 = Div(copy _1, copy _2);"));      // no longer checked itself
    edax::eir::Lowered s = edax::eir::lower(function(p, "second"), *p.program.types);
    REQUIRE(s.function.has_value());
    CHECK(edax::eir::verify(*s.function).empty());
    text = edax::eir::print(*s.function, "second");
    CHECK(contains(text, "std::darray::[]("));
    CHECK(contains(text, "// proven, so removed: shift count in <<"));   // a constant count: always in range
}

TEST_CASE("eir: the range analysis removes the checks it proves, and only those") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    edax::eir::Lowered n = edax::eir::lower(function(p, "next_index"), *p.program.types);
    REQUIRE(n.function.has_value());
    CHECK(edax::eir::verify(*n.function).empty());
    REQUIRE_EQ(n.function->proven.size(), std::size_t{1});   // i < n, so i + 1 fits
    CHECK_EQ(n.function->proven[0].what, std::string("overflow in +"));
    CHECK(!contains(edax::eir::print(*n.function, "next_index"), "assert"));
    edax::eir::Lowered c = edax::eir::lower(function(p, "count_up"), *p.program.types);
    REQUIRE(c.function.has_value());
    CHECK(c.function->proven.empty());   // c counts the rounds: intervals alone don't bound it
    CHECK(contains(edax::eir::print(*c.function, "count_up"), "else overflow(+"));
    edax::eir::Lowered kept = edax::eir::lower(function(p, "next_index"), *p.program.types, edax::eir::Modes{false, false, false});
    REQUIRE(kept.function.has_value());
    CHECK(contains(edax::eir::print(*kept.function, "next_index"), "else overflow(+"));   // EDAX_EIR_PROVE=off
}

TEST_CASE("eir: what isn't covered yet is named, with where it is") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    const edax::sema::Symbol* count = function(p, "shape")->members.at("count").front();
    edax::eir::Lowered l = edax::eir::lower(count, *p.program.types);
    CHECK(!l.function.has_value());
    CHECK_EQ(l.reason, std::string("methods that consume 'this'"));
}

TEST_CASE("eir: the verifier finds broken functions") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    edax::eir::Lowered l = edax::eir::lower(function(p, "sum_to"), *p.program.types);
    REQUIRE(l.function.has_value());
    edax::eir::Function broken = *l.function;
    broken.blocks[1].terminator.target = 99;                                   // a block that doesn't exist
    broken.blocks[0].terminator.kind   = edax::eir::Terminator::Kind::none;    // no terminator
    std::vector<std::string> problems = edax::eir::verify(broken);
    bool missing_block = false, no_terminator = false;
    for (const std::string& problem : problems) {
        missing_block |= contains(problem, "bb99 does not exist");
        no_terminator |= contains(problem, "bb0: no terminator");
    }
    CHECK(missing_block);
    CHECK(no_terminator);
}

TEST_CASE("eir: the backend generates the functions EIR covers from it") {
    Project p({{"main.ed", program_text}});
    REQUIRE(!p.diags.has_errors());
    std::string ir = edax::generate_llvm_ir(p.program, p.sources, p.diags);
    CHECK(!p.diags.has_errors());
    if (const char* mode = std::getenv("EDAX_EIR"); mode && std::string(mode) == "off") return;
    CHECK(contains(ir, "bb0:"));   // EIR's blocks keep their names
}
