// The Edax runtime, written as LLVM IR (M8). It replaces the C runtime: output buffers, f-string
// formatting (spec 19), string output, panics (spec 11) and main's exit status (spec 04). Every
// generated module is linked with it, so a program needs no C compiler.
//
// Layouts (all as in the generated code):
//   edax_str   { ptr, i64 }              bytes and length of a string
//   edax_buf   { ptr, i64, i64 }         data, length, capacity of an output buffer
//   edax_spec  { i8, i1, i32, i32, i8 }  align, plus, width (-1: none), precision (-1: none), radix
//   edax_loc   { ptr, i32, i32, ptr }    file, line, column of a source location; the function (C string or null)

#include "edax/llvm_backend.hpp"

#include <cstdint>
#include <span>
#include <string>

namespace edax {
namespace {

// The powers of ten of edax_shortest (Schubfach): 10^-292 to 10^324, each as the high and then the
// low half of g = ceil(10^k / 2^r), 2^127 <= g < 2^128. Made by scripts/make_decimal_powers.py.
const std::uint64_t kDecimalPowers[1234] = {
#include "decimal_powers.inc"
};

// The runtime only declares the table: its 40 kB of text would be parsed for every build.
// link_runtime gives the parsed module the values; IR that leaves edaxc as text gets
// runtime_decimal_powers_ir in the declaration's place.
const char* kDecimalPowersDeclaration = "@edax_decimal_powers = external constant [1234 x i64]\n";

// A NUL-terminated private constant `@name` holding `text`.
std::string cstring_global(const std::string& name, const std::string& text) {
    std::string out = "@" + name + " = private constant [" + std::to_string(text.size() + 1) + " x i8] c\"";
    for (char c : text) {
        unsigned char u = static_cast<unsigned char>(c);
        if (u >= 0x20 && u < 0x7f && c != '"' && c != '\\') {
            out += c;
        } else {
            static const char* hex = "0123456789ABCDEF";
            out += '\\';
            out += hex[u >> 4];
            out += hex[u & 15];
        }
    }
    return out + "\\00\"\n";
}

// A constant of exactly `text.size()` bytes (no terminator), for lengths passed explicitly.
std::string bytes_global(const std::string& name, const std::string& text) {
    std::string out = "@" + name + " = private constant [" + std::to_string(text.size()) + " x i8] c\"";
    for (char c : text) {
        unsigned char u = static_cast<unsigned char>(c);
        if (u >= 0x20 && u < 0x7f && c != '"' && c != '\\') {
            out += c;
        } else {
            static const char* hex = "0123456789ABCDEF";
            out += '\\';
            out += hex[u >> 4];
            out += hex[u & 15];
        }
    }
    return out + "\"\n";
}

const char* kTypesAndDeclarations = R"IR(
%edax_str = type { ptr, i64 }
%edax_buf = type { ptr, i64, i64 }
%edax_spec = type { i8, i1, i32, i32, i8 }
%edax_loc = type { ptr, i32, i32, ptr }

@stdout = external global ptr
@stderr = external global ptr

declare ptr @malloc(i64)
declare ptr @realloc(ptr, i64)
declare void @free(ptr)
declare void @abort()
declare ptr @getenv(ptr)
declare i64 @fwrite(ptr, i64, i64, ptr)
declare i32 @fputc(i32, ptr)
declare i32 @fflush(ptr)
declare void @flockfile(ptr)
declare void @funlockfile(ptr)
declare i64 @syscall(i64, ...)
declare i32 @memcmp(ptr, ptr, i64)
declare i32 @open(ptr, i32, ...)
declare i64 @read(i32, ptr, i64)
declare i32 @close(i32)
declare ptr @strstr(ptr, ptr)
declare i64 @strtol(ptr, ptr, i32)
declare void @llvm.debugtrap()
declare i64 @strlen(ptr)
declare void @exit(i32) noreturn
declare void @_exit(i32) noreturn
declare i32 @snprintf(ptr, i64, ptr, ...)
declare double @strtod(ptr, ptr)
declare i32 @strfromf128(ptr, i64, ptr, fp128)
declare fp128 @strtof128(ptr, ptr)
declare i64 @llvm.umin.i64(i64, i64)
declare double @llvm.fabs.f64(double)
declare double @llvm.floor.f64(double)
declare i64 @llvm.ctlz.i64(i64, i1)
declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)

@edax_plain_spec = private constant %edax_spec { i8 0, i1 false, i32 -1, i32 -1, i8 0 }
@edax_digits_lower = private constant [16 x i8] c"0123456789abcdef"
@edax_digits_upper = private constant [16 x i8] c"0123456789ABCDEF"
)IR";

// Buffers and padding -------------------------------------------------------------------------

const char* kBuffers = R"IR(
; The buffer of an f-string can start in the function's frame: its first bytes follow the struct (a pointer to
; them is never one of the heap's).
define internal i1 @edax_buf_in_frame(ptr %b, ptr %data) alwaysinline {
entry:
  %first = getelementptr i8, ptr %b, i64 24
  %same = icmp eq ptr %data, %first
  ret i1 %same
}

define internal void @edax_buf_free(ptr %b) {
entry:
  %data = load ptr, ptr %b
  %in_frame = call i1 @edax_buf_in_frame(ptr %b, ptr %data)
  br i1 %in_frame, label %done, label %heap
heap:
  call void @free(ptr %data)
  br label %done
done:
  ret void
}

; Room for `need` bytes in the buffer (more than it has).
define internal void @edax_buf_grow(ptr %b, i64 %need) cold noinline {
entry:
  %datap = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 0
  %lenp = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 1
  %capp = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 2
  %cap = load i64, ptr %capp
  %dbl = mul i64 %cap, 2
  %small = icmp ult i64 %dbl, 128
  %floor = select i1 %small, i64 128, i64 %dbl
  %tooSmall = icmp ult i64 %floor, %need
  %newcap = select i1 %tooSmall, i64 %need, i64 %floor
  %old = load ptr, ptr %datap
  %in_frame = call i1 @edax_buf_in_frame(ptr %b, ptr %old)
  %from = select i1 %in_frame, ptr null, ptr %old
  %new = call ptr @realloc(ptr %from, i64 %newcap)
  %failed = icmp eq ptr %new, null
  br i1 %failed, label %oom, label %store
oom:
  %err = load ptr, ptr @stderr
  call i64 @fwrite(ptr @edax_oom, i64 20, i64 1, ptr %err)
  call void @edax_abort()
  unreachable
store:
  store ptr %new, ptr %datap
  store i64 %newcap, ptr %capp
  br i1 %in_frame, label %bring, label %done
bring:
  %len = load i64, ptr %lenp
  call void @llvm.memcpy.p0.p0.i64(ptr %new, ptr %old, i64 %len, i1 false)
  br label %done
done:
  ret void
}

define internal void @edax_buf_put(ptr %b, ptr %s, i64 %n) {
entry:
  %datap = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 0
  %lenp = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 1
  %capp = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 2
  %len = load i64, ptr %lenp
  %cap = load i64, ptr %capp
  %need = add i64 %len, %n
  %grow = icmp ugt i64 %need, %cap
  br i1 %grow, label %resize, label %copy
resize:
  call void @edax_buf_grow(ptr %b, i64 %need)
  br label %copy
copy:
  %data = load ptr, ptr %datap
  %dst = getelementptr i8, ptr %data, i64 %len
  call void @llvm.memcpy.p0.p0.i64(ptr %dst, ptr %s, i64 %n, i1 false)
  store i64 %need, ptr %lenp
  ret void
}

define internal void @edax_put_repeat(ptr %b, i8 %c, i64 %n) {
entry:
  %cell = alloca i8
  %i = alloca i64
  store i8 %c, ptr %cell
  store i64 0, ptr %i
  br label %cond
cond:
  %iv = load i64, ptr %i
  %more = icmp ult i64 %iv, %n
  br i1 %more, label %body, label %done
body:
  call void @edax_buf_put(ptr %b, ptr %cell, i64 1)
  %next = add i64 %iv, 1
  store i64 %next, ptr %i
  br label %cond
done:
  ret void
}

define internal i64 @edax_count_chars(ptr %s, i64 %n) {
entry:
  %i = alloca i64
  %count = alloca i64
  store i64 0, ptr %i
  store i64 0, ptr %count
  br label %cond
cond:
  %iv = load i64, ptr %i
  %more = icmp ult i64 %iv, %n
  br i1 %more, label %body, label %done
body:
  %p = getelementptr i8, ptr %s, i64 %iv
  %byte = load i8, ptr %p
  %top = and i8 %byte, -64
  %cont = icmp eq i8 %top, -128
  %inc = select i1 %cont, i64 0, i64 1
  %cv = load i64, ptr %count
  %cv2 = add i64 %cv, %inc
  store i64 %cv2, ptr %count
  %next = add i64 %iv, 1
  store i64 %next, ptr %i
  br label %cond
done:
  %r = load i64, ptr %count
  ret i64 %r
}

; Writes `s` padded to the spec's width; `def` is the default alignment ('<' or '>').
define internal void @edax_pad(ptr %b, ptr %s, i64 %n, ptr %spec, i8 %def) {
entry:
  %wp = getelementptr inbounds %edax_spec, ptr %spec, i32 0, i32 2
  %w32 = load i32, ptr %wp
  ; no width (most texts): the text as it is, its characters not counted
  %bare = icmp sle i32 %w32, 0
  br i1 %bare, label %asis, label %padded
asis:
  call void @edax_buf_put(ptr %b, ptr %s, i64 %n)
  ret void
padded:
  %chars = call i64 @edax_count_chars(ptr %s, i64 %n)
  %wneg = icmp slt i32 %w32, 0
  %w32z = select i1 %wneg, i32 0, i32 %w32
  %width = zext i32 %w32z to i64
  %bigger = icmp ugt i64 %width, %chars
  %diff = sub i64 %width, %chars
  %fill = select i1 %bigger, i64 %diff, i64 0
  %ap = getelementptr inbounds %edax_spec, ptr %spec, i32 0, i32 0
  %al = load i8, ptr %ap
  %none = icmp eq i8 %al, 0
  %a = select i1 %none, i8 %def, i8 %al
  %isz = icmp eq i8 %a, 48
  br i1 %isz, label %zeros, label %spaces
zeros:
  ; '0': zeros between the sign (if any) and the digits
  %has = icmp ugt i64 %n, 0
  %c0p = select i1 %has, ptr %s, ptr @edax_digits_lower   ; an empty text reads a '0' instead
  %c0 = load i8, ptr %c0p
  %minus = icmp eq i8 %c0, 45
  %plus = icmp eq i8 %c0, 43
  %signed = or i1 %minus, %plus
  %lead = and i1 %has, %signed
  %sn = select i1 %lead, i64 1, i64 0
  call void @edax_buf_put(ptr %b, ptr %s, i64 %sn)
  call void @edax_put_repeat(ptr %b, i8 48, i64 %fill)
  %rest = getelementptr i8, ptr %s, i64 %sn
  %rn = sub i64 %n, %sn
  call void @edax_buf_put(ptr %b, ptr %rest, i64 %rn)
  ret void
spaces:
  %isr = icmp eq i8 %a, 62
  %isc = icmp eq i8 %a, 94
  %half = udiv i64 %fill, 2
  %lc = select i1 %isc, i64 %half, i64 0
  %left = select i1 %isr, i64 %fill, i64 %lc
  %right = sub i64 %fill, %left
  call void @edax_put_repeat(ptr %b, i8 32, i64 %left)
  call void @edax_buf_put(ptr %b, ptr %s, i64 %n)
  call void @edax_put_repeat(ptr %b, i8 32, i64 %right)
  ret void
}

define internal void @edax_fmt_str(ptr %b, ptr %s, i64 %n, ptr %spec) {
entry:
  call void @edax_pad(ptr %b, ptr %s, i64 %n, ptr %spec, i8 60)
  ret void
}

define internal void @edax_fmt_bool(ptr %b, i1 %v, ptr %spec) {
entry:
  %s = select i1 %v, ptr @edax_true, ptr @edax_false
  %n = select i1 %v, i64 4, i64 5
  call void @edax_pad(ptr %b, ptr %s, i64 %n, ptr %spec, i8 60)
  ret void
}

; How many decimal digits `v` has (1 for 0): from its bit length, one compare with a power of ten.
define internal i64 @edax_digit_count(i64 %v) alwaysinline {
entry:
  %v1 = or i64 %v, 1
  %lz = call i64 @llvm.ctlz.i64(i64 %v1, i1 true)
  %bits = sub i64 64, %lz
  %scaled = mul i64 %bits, 1233   ; bits * log10(2)
  %t = lshr i64 %scaled, 12
  %pp = getelementptr inbounds [20 x i64], ptr @edax_pow10, i64 0, i64 %t
  %pw = load i64, ptr %pp
  %less = icmp ult i64 %v1, %pw
  %lessw = zext i1 %less to i64
  %t1 = add i64 %t, 1
  %n = sub i64 %t1, %lessw
  ret i64 %n
}

; Writes `v` as exactly `n` decimal digits at %out (zeros in front when it has fewer), two digits
; at a time from the back.
@edax_digit_pairs = private constant [200 x i8] c"00010203040506070809101112131415161718192021222324252627282930313233343536373839404142434445464748495051525354555657585960616263646566676869707172737475767778798081828384858687888990919293949596979899"
define internal void @edax_put_digits(ptr %out, i64 %v, i64 %n) {
entry:
  br label %next
next:
  %cur = phi i64 [ %v, %entry ], [ %q, %pair ]
  %at = phi i64 [ %n, %entry ], [ %at2, %pair ]
  %two = icmp uge i64 %at, 2
  br i1 %two, label %pair, label %last
pair:
  %q = udiv i64 %cur, 100
  %qm = mul i64 %q, 100
  %rem = sub i64 %cur, %qm
  %rem2 = shl i64 %rem, 1
  %src = getelementptr inbounds [200 x i8], ptr @edax_digit_pairs, i64 0, i64 %rem2
  %both = load i16, ptr %src, align 1
  %at2 = sub i64 %at, 2
  %dst = getelementptr inbounds i8, ptr %out, i64 %at2
  store i16 %both, ptr %dst, align 1
  br label %next
last:
  %one = icmp eq i64 %at, 1
  br i1 %one, label %single, label %done
single:
  %low = urem i64 %cur, 10
  %low8 = trunc i64 %low to i8
  %ch = add i8 %low8, 48
  store i8 %ch, ptr %out
  br label %done
done:
  ret void
}

; `{x}` of an integer of at most 64 bits, without a format: the magnitude in decimal, with a '-' when `neg`,
; written where it stays. Never inlined: its digit loop would take registers from the loops of the code around it.
define internal void @edax_fmt_dec(ptr %b, i64 %v, i1 %neg) noinline {
entry:
  %datap = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 0
  %lenp = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 1
  %capp = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 2
  %n = call i64 @edax_digit_count(i64 %v)
  %sign = zext i1 %neg to i64
  %len = load i64, ptr %lenp
  %cap = load i64, ptr %capp
  %from = add i64 %len, %sign
  %need = add i64 %from, %n
  %grow = icmp ugt i64 %need, %cap
  br i1 %grow, label %resize, label %write
resize:
  call void @edax_buf_grow(ptr %b, i64 %need)
  br label %write
write:
  %data = load ptr, ptr %datap
  %at = getelementptr i8, ptr %data, i64 %len
  store i8 45, ptr %at   ; without a sign the first digit overwrites it
  %digits = getelementptr i8, ptr %data, i64 %from
  call void @edax_put_digits(ptr %digits, i64 %v, i64 %n)
  store i64 %need, ptr %lenp
  ret void
}

; Integers: the magnitude in `v`, with a '-' when `neg`, a '+' with the plus flag, in the radix.
define internal void @edax_fmt_u(ptr %b, i128 %v, i1 %neg, ptr %spec) {
entry:
  %tmp = alloca [160 x i8]
  %vv = alloca i128
  %idx = alloca i64
  %rp = getelementptr inbounds %edax_spec, ptr %spec, i32 0, i32 4
  %r = load i8, ptr %rp
  %isx = icmp eq i8 %r, 120
  %isX = icmp eq i8 %r, 88
  %isb = icmp eq i8 %r, 98
  %iso = icmp eq i8 %r, 111
  %hex = or i1 %isx, %isX
  %b1 = select i1 %isb, i128 2, i128 10
  %b2 = select i1 %iso, i128 8, i128 %b1
  %base = select i1 %hex, i128 16, i128 %b2
  %digits = select i1 %isX, ptr @edax_digits_upper, ptr @edax_digits_lower
  store i128 %v, ptr %vv
  store i64 160, ptr %idx
  ; Decimal digits of a value that fits 64 bits: counted, then written two at a time with 64-bit
  ; divisions by the constant 100 (multiplies), not a 128-bit division call per digit.
  %fits = icmp ult i128 %v, 18446744073709551616
  %ten = icmp eq i128 %base, 10
  %fast = and i1 %fits, %ten
  %v64 = trunc i128 %v to i64
  br i1 %fast, label %decimal, label %others
decimal:
  %n10 = call i64 @edax_digit_count(i64 %v64)
  %j1 = sub i64 160, %n10
  %tp10 = getelementptr inbounds [160 x i8], ptr %tmp, i64 0, i64 %j1
  call void @edax_put_digits(ptr %tp10, i64 %v64, i64 %n10)
  store i64 %j1, ptr %idx
  br label %sign
others:
  ; Radix 16, 8 or 2: a digit is the low bits, the next a shift away (no division at all).
  %sh1 = select i1 %isb, i128 1, i128 0
  %sh2 = select i1 %iso, i128 3, i128 %sh1
  %shift = select i1 %hex, i128 4, i128 %sh2
  %binary = icmp ne i128 %shift, 0
  %mask = sub i128 %base, 1
  br i1 %binary, label %loop2, label %loop
loop2:
  %c2 = phi i128 [ %v, %others ], [ %q2, %loop2 ]
  %k2 = phi i64 [ 160, %others ], [ %k21, %loop2 ]
  %d2 = and i128 %c2, %mask
  %q2 = lshr i128 %c2, %shift
  %di2 = trunc i128 %d2 to i64
  %dp2 = getelementptr inbounds [16 x i8], ptr %digits, i64 0, i64 %di2
  %ch2 = load i8, ptr %dp2
  %k21 = sub i64 %k2, 1
  %tp2 = getelementptr inbounds [160 x i8], ptr %tmp, i64 0, i64 %k21
  store i8 %ch2, ptr %tp2
  %more2 = icmp ne i128 %q2, 0
  br i1 %more2, label %loop2, label %done2
done2:
  store i64 %k21, ptr %idx
  br label %sign
loop:
  %cur = load i128, ptr %vv
  %d = urem i128 %cur, %base
  %q = udiv i128 %cur, %base
  %di = trunc i128 %d to i64
  %dp = getelementptr inbounds [16 x i8], ptr %digits, i64 0, i64 %di
  %ch = load i8, ptr %dp
  %i0 = load i64, ptr %idx
  %i1 = sub i64 %i0, 1
  %tp = getelementptr inbounds [160 x i8], ptr %tmp, i64 0, i64 %i1
  store i8 %ch, ptr %tp
  store i64 %i1, ptr %idx
  store i128 %q, ptr %vv
  %more = icmp ne i128 %q, 0
  br i1 %more, label %loop, label %sign
sign:
  %pl = getelementptr inbounds %edax_spec, ptr %spec, i32 0, i32 1
  %plus = load i1, ptr %pl
  %hasSign = or i1 %neg, %plus
  br i1 %hasSign, label %putsign, label %digitsOut
putsign:
  %si = load i64, ptr %idx
  %s1 = sub i64 %si, 1
  %sp = getelementptr inbounds [160 x i8], ptr %tmp, i64 0, i64 %s1
  %signch = select i1 %neg, i8 45, i8 43
  store i8 %signch, ptr %sp
  store i64 %s1, ptr %idx
  br label %digitsOut
digitsOut:
  %start = load i64, ptr %idx
  %len = sub i64 160, %start
  %startp = getelementptr inbounds [160 x i8], ptr %tmp, i64 0, i64 %start
  call void @edax_pad(ptr %b, ptr %startp, i64 %len, ptr %spec, i8 62)
  ret void
}

define internal void @edax_fmt_i(ptr %b, i128 %v, ptr %spec) {
entry:
  %neg = icmp slt i128 %v, 0
  %nv = sub i128 0, %v
  %mag = select i1 %neg, i128 %nv, i128 %v
  call void @edax_fmt_u(ptr %b, i128 %mag, i1 %neg, ptr %spec)
  ret void
}

define internal i64 @edax_utf8(i32 %cp, ptr %out) {
entry:
  %c1 = icmp ult i32 %cp, 128
  br i1 %c1, label %one, label %not1
one:
  %b0 = trunc i32 %cp to i8
  store i8 %b0, ptr %out
  ret i64 1
not1:
  %c2 = icmp ult i32 %cp, 2048
  br i1 %c2, label %two, label %not2
two:
  %h = lshr i32 %cp, 6
  %t0 = or i32 %h, 192
  %t0b = trunc i32 %t0 to i8
  store i8 %t0b, ptr %out
  %l = and i32 %cp, 63
  %t1 = or i32 %l, 128
  %t1b = trunc i32 %t1 to i8
  %p1 = getelementptr i8, ptr %out, i64 1
  store i8 %t1b, ptr %p1
  ret i64 2
not2:
  %c3 = icmp ult i32 %cp, 65536
  br i1 %c3, label %three, label %four
three:
  %a = lshr i32 %cp, 12
  %u0 = or i32 %a, 224
  %u0b = trunc i32 %u0 to i8
  store i8 %u0b, ptr %out
  %m = lshr i32 %cp, 6
  %m2 = and i32 %m, 63
  %u1 = or i32 %m2, 128
  %u1b = trunc i32 %u1 to i8
  %p3 = getelementptr i8, ptr %out, i64 1
  store i8 %u1b, ptr %p3
  %l3 = and i32 %cp, 63
  %u2 = or i32 %l3, 128
  %u2b = trunc i32 %u2 to i8
  %p4 = getelementptr i8, ptr %out, i64 2
  store i8 %u2b, ptr %p4
  ret i64 3
four:
  %f = lshr i32 %cp, 18
  %v0 = or i32 %f, 240
  %v0b = trunc i32 %v0 to i8
  store i8 %v0b, ptr %out
  %g = lshr i32 %cp, 12
  %g2 = and i32 %g, 63
  %v1 = or i32 %g2, 128
  %v1b = trunc i32 %v1 to i8
  %p5 = getelementptr i8, ptr %out, i64 1
  store i8 %v1b, ptr %p5
  %k = lshr i32 %cp, 6
  %k2 = and i32 %k, 63
  %v2 = or i32 %k2, 128
  %v2b = trunc i32 %v2 to i8
  %p6 = getelementptr i8, ptr %out, i64 2
  store i8 %v2b, ptr %p6
  %j = and i32 %cp, 63
  %v3 = or i32 %j, 128
  %v3b = trunc i32 %v3 to i8
  %p7 = getelementptr i8, ptr %out, i64 3
  store i8 %v3b, ptr %p7
  ret i64 4
}

define internal void @edax_fmt_char(ptr %b, i32 %cp, ptr %spec) {
entry:
  %rp = getelementptr inbounds %edax_spec, ptr %spec, i32 0, i32 4
  %r = load i8, ptr %rp
  %numeric = icmp ne i8 %r, 0
  br i1 %numeric, label %num, label %chr
num:
  %wide = zext i32 %cp to i128
  call void @edax_fmt_u(ptr %b, i128 %wide, i1 false, ptr %spec)
  ret void
chr:
  %tmp = alloca [4 x i8]
  %n = call i64 @edax_utf8(i32 %cp, ptr %tmp)
  call void @edax_pad(ptr %b, ptr %tmp, i64 %n, ptr %spec, i8 60)
  ret void
}

; True when the text has none of '.', 'e' and 'n' (so "%g" output needs ".0" appended).
define internal i1 @edax_needs_point(ptr %s, i64 %n) {
entry:
  %i = alloca i64
  %found = alloca i1
  store i64 0, ptr %i
  store i1 false, ptr %found
  br label %cond
cond:
  %iv = load i64, ptr %i
  %more = icmp ult i64 %iv, %n
  br i1 %more, label %body, label %done
body:
  %p = getelementptr i8, ptr %s, i64 %iv
  %ch = load i8, ptr %p
  %isd = icmp eq i8 %ch, 46
  %ise = icmp eq i8 %ch, 101
  %isn = icmp eq i8 %ch, 110
  %a1 = or i1 %isd, %ise
  %any = or i1 %a1, %isn
  %f = load i1, ptr %found
  %nf = or i1 %f, %any
  store i1 %nf, ptr %found
  %next = add i64 %iv, 1
  store i64 %next, ptr %i
  br label %cond
done:
  %fv = load i1, ptr %found
  %r = xor i1 %fv, true
  ret i1 %r
}

;
; `v` (finite) with `p` decimals, as printf's "%.*f" writes it, into %out; the length, or -1 when
; it doesn't apply (p > 17, or |v| >= 2^52: then snprintf does it). Exact: v is m * 2^e, so
; v * 10^p is m * 10^p / 2^-e, rounded to the nearest integer, ties to even like glibc; that
; integer's digits are the text.
@edax_pow10 = private constant [20 x i64] [i64 1, i64 10, i64 100, i64 1000, i64 10000, i64 100000, i64 1000000, i64 10000000, i64 100000000, i64 1000000000, i64 10000000000, i64 100000000000, i64 1000000000000, i64 10000000000000, i64 100000000000000, i64 1000000000000000, i64 10000000000000000, i64 100000000000000000, i64 1000000000000000000, i64 10000000000000000000]
define internal i32 @edax_fixed(ptr %out, double %v, i32 %p, i1 %plus) {
entry:
  %digits = alloca [24 x i8]
  %pok = icmp ule i32 %p, 17
  br i1 %pok, label %decode, label %no
decode:
  %bits = bitcast double %v to i64
  %expf = lshr i64 %bits, 52
  %exp = and i64 %expf, 2047
  %frac = and i64 %bits, 4503599627370495
  %sub = icmp eq i64 %exp, 0
  %mn = or i64 %frac, 4503599627370496
  %m = select i1 %sub, i64 %frac, i64 %mn
  %e0 = sub i64 %exp, 1075
  %e = select i1 %sub, i64 -1074, i64 %e0
  %big = icmp sge i64 %e, 0
  br i1 %big, label %no, label %scale
scale:
  %pz = zext i32 %p to i64
  %powp = getelementptr inbounds [20 x i64], ptr @edax_pow10, i64 0, i64 %pz
  %pow = load i64, ptr %powp
  %m128 = zext i64 %m to i128
  %pow128 = zext i64 %pow to i128
  %prod = mul i128 %m128, %pow128
  %sh = sub i64 0, %e
  %tiny = icmp uge i64 %sh, 112
  br i1 %tiny, label %zero, label %divide
zero:
  br label %rounded
divide:
  %sh128 = zext i64 %sh to i128
  %q0 = lshr i128 %prod, %sh128
  %one = shl i128 1, %sh128
  %mask = sub i128 %one, 1
  %rem = and i128 %prod, %mask
  %shm1 = sub i128 %sh128, 1
  %half = shl i128 1, %shm1
  %above = icmp ugt i128 %rem, %half
  %tie = icmp eq i128 %rem, %half
  %odd128 = and i128 %q0, 1
  %odd = icmp ne i128 %odd128, 0
  %tieup = and i1 %tie, %odd
  %up = or i1 %above, %tieup
  %upz = zext i1 %up to i128
  %q1 = add i128 %q0, %upz
  br label %rounded
rounded:
  %q = phi i128 [ 0, %zero ], [ %q1, %divide ]
  %ip128 = udiv i128 %q, %pow128
  %fp128v = urem i128 %q, %pow128
  %ip = trunc i128 %ip128 to i64
  %fp = trunc i128 %fp128v to i64
  %neg = icmp slt i64 %bits, 0
  %posplus = and i1 %plus, true
  br i1 %neg, label %minus, label %maybeplus
minus:
  store i8 45, ptr %out
  br label %intpart
maybeplus:
  br i1 %posplus, label %plusb, label %intpart
plusb:
  store i8 43, ptr %out
  br label %intpart
intpart:
  %at0 = phi i64 [ 1, %minus ], [ 1, %plusb ], [ 0, %maybeplus ]
  br label %iloop
iloop:
  %iv = phi i64 [ %ip, %intpart ], [ %iq, %iloop ]
  %ic = phi i64 [ 0, %intpart ], [ %ic1, %iloop ]
  %iq = udiv i64 %iv, 10
  %ir = urem i64 %iv, 10
  %ich = trunc i64 %ir to i8
  %ich48 = add i8 %ich, 48
  %islot = getelementptr inbounds [24 x i8], ptr %digits, i64 0, i64 %ic
  store i8 %ich48, ptr %islot
  %ic1 = add i64 %ic, 1
  %imore = icmp ne i64 %iq, 0
  br i1 %imore, label %iloop, label %icopy
icopy:
  br label %cloop
cloop:
  %ck = phi i64 [ 0, %icopy ], [ %ck1, %cloop ]
  %src = sub i64 %ic1, 1
  %srci = sub i64 %src, %ck
  %sp = getelementptr inbounds [24 x i8], ptr %digits, i64 0, i64 %srci
  %ch = load i8, ptr %sp
  %dsti = add i64 %at0, %ck
  %dp = getelementptr inbounds i8, ptr %out, i64 %dsti
  store i8 %ch, ptr %dp
  %ck1 = add i64 %ck, 1
  %cmore = icmp ult i64 %ck1, %ic1
  br i1 %cmore, label %cloop, label %afterint
afterint:
  %at1 = add i64 %at0, %ic1
  %nofrac = icmp eq i32 %p, 0
  br i1 %nofrac, label %done0, label %point
done0:
  %len0 = trunc i64 %at1 to i32
  ret i32 %len0
point:
  %dotp = getelementptr inbounds i8, ptr %out, i64 %at1
  store i8 46, ptr %dotp
  %at2 = add i64 %at1, 1
  br label %floop
floop:
  %fk = phi i64 [ 0, %point ], [ %fk1, %floop ]
  %fv = phi i64 [ %fp, %point ], [ %fq, %floop ]
  %fq = udiv i64 %fv, 10
  %fr = urem i64 %fv, 10
  %fch = trunc i64 %fr to i8
  %fch48 = add i8 %fch, 48
  %fpos0 = sub i64 %pz, 1
  %fpos1 = sub i64 %fpos0, %fk
  %fposa = add i64 %at2, %fpos1
  %fdp = getelementptr inbounds i8, ptr %out, i64 %fposa
  store i8 %fch48, ptr %fdp
  %fk1 = add i64 %fk, 1
  %fmore = icmp ult i64 %fk1, %pz
  br i1 %fmore, label %floop, label %fdone
fdone:
  %at3 = add i64 %at2, %pz
  %len = trunc i64 %at3 to i32
  ret i32 %len
no:
  ret i32 -1
}

; (ghi * 2^64 + glo) * cp / 2^128, every bit below that kept as one sticky bit (rounded to odd).
define internal i64 @edax_round_to_odd(i64 %ghi, i64 %glo, i64 %cp) alwaysinline {
entry:
  %gh = zext i64 %ghi to i128
  %gl = zext i64 %glo to i128
  %cw = zext i64 %cp to i128
  %x = mul i128 %gl, %cw
  %xh = lshr i128 %x, 64
  %y = mul i128 %gh, %cw
  %sum = add i128 %y, %xh
  %top = lshr i128 %sum, 64
  %y1 = trunc i128 %top to i64
  %y0 = trunc i128 %sum to i64
  %sticky = icmp ugt i64 %y0, 1
  %bit = zext i1 %sticky to i64
  %r = or i64 %y1, %bit
  ret i64 %r
}

; The shortest decimal digits that read back as v = c * 2^q (c > 0), and of those the closest to
; v: digits * 10^k (the digits may end in zeros). %closer: v is a power of two whose neighbour
; below is half as far away as the one above. The Schubfach algorithm (R. Giulietti, "The
; Schubfach way to render doubles"): v and the two halfway points to its neighbours are scaled by
; a power of ten from @edax_decimal_powers (g with 2^127 <= g < 2^128, compiler/src/
; decimal_powers.inc) so that the digits are the integer part; one 128-bit multiply each, no
; division. The same for every width: f64, f32 and f16 differ in c, q and %closer only.
define internal { i64, i32 } @edax_shortest(i64 %c, i32 %q, i1 %closer) {
entry:
  %cb = shl i64 %c, 2
  %cl = sub i64 %cb, 2
  %closerw = zext i1 %closer to i64
  %cbl = add i64 %cl, %closerw
  %cbr = add i64 %cb, 2
  ; k = floor(log10(2^q)), or floor(log10(3/4 * 2^q)) when the lower neighbour is closer
  %lg = mul nsw i32 %q, 1262611
  %lg34 = sub nsw i32 %lg, 524031
  %lgs = select i1 %closer, i32 %lg34, i32 %lg
  %k = ashr i32 %lgs, 22
  %nk = sub nsw i32 0, %k
  ; h = q + floor(log2(10^-k)) + 1, from 1 to 4
  %l2 = mul nsw i32 %nk, 1741647
  %l2s = ashr i32 %l2, 19
  %h0 = add nsw i32 %q, %l2s
  %h1 = add nsw i32 %h0, 1
  %h = zext i32 %h1 to i64
  %at = add nsw i32 %nk, 292
  %atw = sext i32 %at to i64
  %athi = shl nsw i64 %atw, 1
  %atlo = or i64 %athi, 1
  %ghp = getelementptr inbounds [1234 x i64], ptr @edax_decimal_powers, i64 0, i64 %athi
  %glp = getelementptr inbounds [1234 x i64], ptr @edax_decimal_powers, i64 0, i64 %atlo
  %ghi = load i64, ptr %ghp
  %glo = load i64, ptr %glp
  %sl = shl i64 %cbl, %h
  %sb = shl i64 %cb, %h
  %sr = shl i64 %cbr, %h
  %vbl = call i64 @edax_round_to_odd(i64 %ghi, i64 %glo, i64 %sl)
  %vb = call i64 @edax_round_to_odd(i64 %ghi, i64 %glo, i64 %sb)
  %vbr = call i64 @edax_round_to_odd(i64 %ghi, i64 %glo, i64 %sr)
  ; the halfway points count as reading back only when c is even (ties round to even)
  %odd = and i64 %c, 1
  %lower = add i64 %vbl, %odd
  %upper = sub i64 %vbr, %odd
  %s = lshr i64 %vb, 2
  ; one digit fewer: exactly one of the two multiples of 10 around s lies in the interval
  %sp = udiv i64 %s, 10
  %sp40 = mul i64 %sp, 40
  %up_in = icmp ule i64 %lower, %sp40
  %wp40 = add i64 %sp40, 40
  %wp_in = icmp ule i64 %wp40, %upper
  %one10 = xor i1 %up_in, %wp_in
  %big = icmp uge i64 %s, 10
  %fewer = and i1 %big, %one10
  br i1 %fewer, label %shorter, label %full
shorter:
  %wpw = zext i1 %wp_in to i64
  %d1 = add i64 %sp, %wpw
  %k1 = add nsw i32 %k, 1
  %r1 = insertvalue { i64, i32 } undef, i64 %d1, 0
  %r1k = insertvalue { i64, i32 } %r1, i32 %k1, 1
  ret { i64, i32 } %r1k
full:
  ; s or s + 1: the one in the interval when only one is, else the one closer to v (a tie: even)
  %s4 = shl i64 %s, 2
  %u_in = icmp ule i64 %lower, %s4
  %w4 = add i64 %s4, 4
  %w_in = icmp ule i64 %w4, %upper
  %one = xor i1 %u_in, %w_in
  %mid = add i64 %s4, 2
  %above = icmp ugt i64 %vb, %mid
  %tie = icmp eq i64 %vb, %mid
  %slow = and i64 %s, 1
  %sodd = icmp ne i64 %slow, 0
  %tieup = and i1 %tie, %sodd
  %up = or i1 %above, %tieup
  %pick = select i1 %one, i1 %w_in, i1 %up
  %pickw = zext i1 %pick to i64
  %d2 = add i64 %s, %pickw
  %r2 = insertvalue { i64, i32 } undef, i64 %d2, 0
  %r2k = insertvalue { i64, i32 } %r2, i32 %k, 1
  ret { i64, i32 } %r2k
}

; Floats: NaN, infinities, a fixed precision, or the shortest text that reads back exactly
; (with ".0" for whole numbers).
; %width: 16, 32 or 64 (the shortest text must read back as the same value of that width).
define internal void @edax_fmt_f(ptr %b, double %v, i8 %width, ptr %spec) {
entry:
  %tmp = alloca [512 x i8]
  %n = alloca i32
  %prec = getelementptr inbounds %edax_spec, ptr %spec, i32 0, i32 3
  %precv = load i32, ptr %prec
  %plp = getelementptr inbounds %edax_spec, ptr %spec, i32 0, i32 1
  %plus = load i1, ptr %plp
  %isnan = fcmp uno double %v, %v
  br i1 %isnan, label %nanb, label %notnan
nanb:
  call void @edax_pad(ptr %b, ptr @edax_nan, i64 3, ptr %spec, i8 62)
  ret void
notnan:
  %abs = call double @llvm.fabs.f64(double %v)
  %isinf = fcmp oeq double %abs, 0x7FF0000000000000
  br i1 %isinf, label %infb, label %notinf
infb:
  %neg = fcmp olt double %v, 0.0
  %pinf = select i1 %plus, ptr @edax_pinf, ptr @edax_inf
  %pinfl = select i1 %plus, i64 4, i64 3
  %ip = select i1 %neg, ptr @edax_ninf, ptr %pinf
  %il = select i1 %neg, i64 4, i64 %pinfl
  call void @edax_pad(ptr %b, ptr %ip, i64 %il, ptr %spec, i8 62)
  ret void
notinf:
  %hasprec = icmp sge i32 %precv, 0
  br i1 %hasprec, label %precb, label %shortb
precb:
  %kf = call i32 @edax_fixed(ptr %tmp, double %v, i32 %precv, i1 %plus)
  %fast = icmp sge i32 %kf, 0
  br i1 %fast, label %fastb, label %slowb
fastb:
  store i32 %kf, ptr %n
  br label %emit
slowb:
  %pfmt = select i1 %plus, ptr @edax_cfmt_plus_f, ptr @edax_cfmt_f
  %kp = call i32 (ptr, i64, ptr, ...) @snprintf(ptr %tmp, i64 512, ptr %pfmt, i32 %precv, double %v)
  store i32 %kp, ptr %n
  br label %emit
shortb:
  ; The sign, then the digits: a whole number below 1e16 all of them and ".0" ("50.0", not
  ; "5e+01"), anything else its shortest digits (edax_shortest) laid out as C's "%g" does with
  ; that many digits: d.ddde+XX when the first digit's exponent is below -4 or the digits end
  ; before the point, else plain with the point where it belongs.
  %vbits = bitcast double %v to i64
  %negative = icmp slt i64 %vbits, 0
  %signed = or i1 %negative, %plus
  %signch = select i1 %negative, i8 45, i8 43
  store i8 %signch, ptr %tmp   ; (written over when there is no sign)
  %start = zext i1 %signed to i64
  %text = getelementptr inbounds i8, ptr %tmp, i64 %start
  %fl = call double @llvm.floor.f64(double %abs)
  %whole = fcmp oeq double %fl, %abs
  %small = fcmp olt double %abs, 1.0e16
  %plain = and i1 %whole, %small
  br i1 %plain, label %wholeb, label %partsb
wholeb:
  %wi = fptoui double %abs to i64
  %wn = call i64 @edax_digit_count(i64 %wi)
  call void @edax_put_digits(ptr %text, i64 %wi, i64 %wn)
  br label %pointzero
partsb:
  ; v = c * 2^q from the bits of its own width (the shortest digits depend on how far away the
  ; neighbours of that width are)
  %s16 = icmp eq i8 %width, 16
  %s32 = icmp eq i8 %width, 32
  br i1 %s16, label %halfb, label %widerb
halfb:
  %vh = fptrunc double %v to half
  %hb = bitcast half %vh to i16
  %hraw = zext i16 %hb to i64
  br label %split
widerb:
  %vf = fptrunc double %v to float
  %fb = bitcast float %vf to i32
  %fraw = zext i32 %fb to i64
  %wraw = select i1 %s32, i64 %fraw, i64 %vbits
  br label %split
split:
  %raw = phi i64 [ %hraw, %halfb ], [ %wraw, %widerb ]
  %m0 = select i1 %s32, i64 23, i64 52
  %mbits = select i1 %s16, i64 10, i64 %m0
  %x0 = select i1 %s32, i64 255, i64 2047
  %emask = select i1 %s16, i64 31, i64 %x0
  %o0 = select i1 %s32, i64 150, i64 1075
  %qoff = select i1 %s16, i64 25, i64 %o0
  %hidden = shl i64 1, %mbits
  %fmask = sub i64 %hidden, 1
  %frac = and i64 %raw, %fmask
  %eraw = lshr i64 %raw, %mbits
  %expo = and i64 %eraw, %emask
  %normal = icmp ne i64 %expo, 0
  %cn = or i64 %frac, %hidden
  %c = select i1 %normal, i64 %cn, i64 %frac
  %e1 = select i1 %normal, i64 %expo, i64 1
  %qw = sub i64 %e1, %qoff
  %q = trunc i64 %qw to i32
  %fzero = icmp eq i64 %frac, 0
  %above1 = icmp ugt i64 %expo, 1
  %closer = and i1 %fzero, %above1
  %sd = call { i64, i32 } @edax_shortest(i64 %c, i32 %q, i1 %closer)
  %d0 = extractvalue { i64, i32 } %sd, 0
  %k0 = extractvalue { i64, i32 } %sd, 1
  br label %strip
strip:
  ; zeros at the end go into the exponent
  %d = phi i64 [ %d0, %split ], [ %dq, %stripmore ]
  %k = phi i32 [ %k0, %split ], [ %kn, %stripmore ]
  %dq = udiv i64 %d, 10
  %dm = mul i64 %dq, 10
  %endzero = icmp eq i64 %dm, %d
  br i1 %endzero, label %stripmore, label %stripped
stripmore:
  %kn = add nsw i32 %k, 1
  br label %strip
stripped:
  %dn = call i64 @edax_digit_count(i64 %d)
  %dn32 = trunc i64 %dn to i32
  %xk = add nsw i32 %k, %dn32
  %x = sub nsw i32 %xk, 1   ; the first digit's decimal exponent
  %tiny = icmp slt i32 %x, -4
  %past = icmp sge i32 %x, %dn32
  %sci = or i1 %tiny, %past
  br i1 %sci, label %scib, label %fixedb
fixedb:
  %below = icmp slt i32 %x, 0
  br i1 %below, label %fractionb, label %mixedb
fractionb:
  ; 0.000ddd: "0.", up to three zeros, the digits
  store i8 48, ptr %text
  %f1 = getelementptr inbounds i8, ptr %text, i64 1
  store i8 46, ptr %f1
  %f2 = getelementptr inbounds i8, ptr %text, i64 2
  store i8 48, ptr %f2
  %f3 = getelementptr inbounds i8, ptr %text, i64 3
  store i8 48, ptr %f3
  %f4 = getelementptr inbounds i8, ptr %text, i64 4
  store i8 48, ptr %f4
  %lead32 = sub nsw i32 1, %x
  %lead = sext i32 %lead32 to i64
  %fd = getelementptr inbounds i8, ptr %text, i64 %lead
  call void @edax_put_digits(ptr %fd, i64 %d, i64 %dn)
  %fl0 = add i64 %start, %lead
  %flen = add i64 %fl0, %dn
  %flen32 = trunc i64 %flen to i32
  store i32 %flen32, ptr %n
  br label %emit
mixedb:
  %xw = sext i32 %x to i64
  %before = add i64 %xw, 1   ; the digits before the point
  %all = icmp eq i64 %before, %dn
  br i1 %all, label %allb, label %pointb
allb:
  ; a whole number from 1e16 that needs every digit
  call void @edax_put_digits(ptr %text, i64 %d, i64 %dn)
  br label %pointzero
pointb:
  ; the digits one byte in, then those before the point moved down and the point put after them
  %pd = getelementptr inbounds i8, ptr %text, i64 1
  call void @edax_put_digits(ptr %pd, i64 %d, i64 %dn)
  br label %shift
shift:
  %si = phi i64 [ 0, %pointb ], [ %si1, %shift ]
  %si1 = add i64 %si, 1
  %fromp = getelementptr inbounds i8, ptr %text, i64 %si1
  %moved = load i8, ptr %fromp
  %top = getelementptr inbounds i8, ptr %text, i64 %si
  store i8 %moved, ptr %top
  %moremove = icmp ult i64 %si1, %before
  br i1 %moremove, label %shift, label %shifted
shifted:
  %dotp = getelementptr inbounds i8, ptr %text, i64 %before
  store i8 46, ptr %dotp
  %pl0 = add i64 %start, %dn
  %plen = add i64 %pl0, 1
  %plen32 = trunc i64 %plen to i32
  store i32 %plen32, ptr %n
  br label %emit
pointzero:
  ; ".0" after the digits of a whole number
  %zn = phi i64 [ %wn, %wholeb ], [ %dn, %allb ]
  %zp = getelementptr inbounds i8, ptr %text, i64 %zn
  store i8 46, ptr %zp
  %zn1 = add i64 %zn, 1
  %zp1 = getelementptr inbounds i8, ptr %text, i64 %zn1
  store i8 48, ptr %zp1
  %zl0 = add i64 %start, %zn
  %zlen = add i64 %zl0, 2
  %zlen32 = trunc i64 %zlen to i32
  store i32 %zlen32, ptr %n
  br label %emit
scib:
  ; d.ddd: the digits one byte in, the first moved down and the point put in its place (one
  ; digit alone has no point); then e, the exponent's sign and at least two digits of it
  %sdp = getelementptr inbounds i8, ptr %text, i64 1
  call void @edax_put_digits(ptr %sdp, i64 %d, i64 %dn)
  %first = load i8, ptr %sdp
  store i8 %first, ptr %text
  %many = icmp ugt i64 %dn, 1
  br i1 %many, label %scipoint, label %sciexp
scipoint:
  store i8 46, ptr %sdp
  %dn1 = add i64 %dn, 1
  br label %sciexp
sciexp:
  %mant = phi i64 [ 1, %scib ], [ %dn1, %scipoint ]
  %ep = getelementptr inbounds i8, ptr %text, i64 %mant
  store i8 101, ptr %ep
  %xneg = icmp slt i32 %x, 0
  %esign = select i1 %xneg, i8 45, i8 43
  %mant1 = add i64 %mant, 1
  %esp = getelementptr inbounds i8, ptr %text, i64 %mant1
  store i8 %esign, ptr %esp
  %xn = sub nsw i32 0, %x
  %xa = select i1 %xneg, i32 %xn, i32 %x
  %xabs = zext i32 %xa to i64
  %three = icmp uge i64 %xabs, 100
  %en = select i1 %three, i64 3, i64 2
  %mant2 = add i64 %mant, 2
  %edp = getelementptr inbounds i8, ptr %text, i64 %mant2
  call void @edax_put_digits(ptr %edp, i64 %xabs, i64 %en)
  %sl0 = add i64 %start, %mant2
  %slen = add i64 %sl0, %en
  %slen32 = trunc i64 %slen to i32
  store i32 %slen32, ptr %n
  br label %emit
emit:
  %nn = load i32, ptr %n
  %nl = sext i32 %nn to i64
  call void @edax_pad(ptr %b, ptr %tmp, i64 %nl, ptr %spec, i8 62)
  ret void
}

; f128 (binary128): like edax_fmt_f, with glibc's strfromf128/strtof128. The shortest text that
; reads back exactly needs at most 36 significant digits. NaN and infinities print like f64's.
define internal void @edax_fmt_q(ptr %b, fp128 %v, ptr %spec) {
entry:
  %tmp = alloca [512 x i8]
  %fmt = alloca [16 x i8]
  %pv = alloca i32
  %n = alloca i64
  %prec = getelementptr inbounds %edax_spec, ptr %spec, i32 0, i32 3
  %precv = load i32, ptr %prec
  %plp = getelementptr inbounds %edax_spec, ptr %spec, i32 0, i32 1
  %plus = load i1, ptr %plp
  %bits = bitcast fp128 %v to i128
  %expo = lshr i128 %bits, 112
  %expm = and i128 %expo, 32767
  %special = icmp eq i128 %expm, 32767
  br i1 %special, label %specb, label %finite
specb:
  %d = fptrunc fp128 %v to double
  call void @edax_fmt_f(ptr %b, double %d, i8 64, ptr %spec)
  ret void
finite:
  %sgn = lshr i128 %bits, 127
  %neg = trunc i128 %sgn to i1
  %pos = xor i1 %neg, true
  %addplus = and i1 %plus, %pos
  %off = zext i1 %addplus to i64
  store i8 43, ptr %tmp
  %out = getelementptr i8, ptr %tmp, i64 %off
  %room = sub i64 511, %off
  %hasprec = icmp sge i32 %precv, 0
  br i1 %hasprec, label %precb, label %shortb
precb:
  %pf0 = call i32 (ptr, i64, ptr, ...) @snprintf(ptr %fmt, i64 16, ptr @edax_qfmt_f, i32 %precv)
  %kp = call i32 @strfromf128(ptr %out, i64 %room, ptr %fmt, fp128 %v)
  %kpw = sext i32 %kp to i64
  %kpt = add i64 %kpw, %off
  %kpc = call i64 @llvm.umin.i64(i64 %kpt, i64 511)
  store i64 %kpc, ptr %n
  br label %emit
shortb:
  ; Whole numbers below 2^112 print all their digits ("50.0", not "5e+01").
  %e = sub i128 %expm, 16383
  %big = icmp sge i128 %e, 112
  %neg_e = icmp slt i128 %e, 0
  %zero_bits = and i128 %bits, 170141183460469231731687303715884105727
  %is_zero = icmp eq i128 %zero_bits, 0
  %sh = sub i128 112, %e
  %shc = select i1 %neg_e, i128 0, i128 %sh
  %shm = select i1 %big, i128 0, i128 %shc
  %one = shl i128 1, %shm
  %low = sub i128 %one, 1
  %frac = and i128 %bits, %low
  %nofrac = icmp eq i128 %frac, 0
  %mid = and i1 %nofrac, true
  %w1 = select i1 %neg_e, i1 %is_zero, i1 %mid
  %small = icmp slt i128 %e, 112
  %plain = and i1 %w1, %small
  %p0 = select i1 %plain, i32 36, i32 1
  store i32 %p0, ptr %pv
  br i1 %plain, label %found, label %search
search:
  %p = load i32, ptr %pv
  %atEnd = icmp sge i32 %p, 36
  br i1 %atEnd, label %found, label %try
try:
  %pf1 = call i32 (ptr, i64, ptr, ...) @snprintf(ptr %fmt, i64 16, ptr @edax_qfmt_g, i32 %p)
  %k = call i32 @strfromf128(ptr %out, i64 %room, ptr %fmt, fp128 %v)
  %back = call fp128 @strtof128(ptr %out, ptr null)
  %backbits = bitcast fp128 %back to i128
  %same = icmp eq i128 %backbits, %bits
  br i1 %same, label %found, label %next
next:
  %p1 = add i32 %p, 1
  store i32 %p1, ptr %pv
  br label %search
found:
  %pf = load i32, ptr %pv
  %pf2 = call i32 (ptr, i64, ptr, ...) @snprintf(ptr %fmt, i64 16, ptr @edax_qfmt_g, i32 %pf)
  %k2 = call i32 @strfromf128(ptr %out, i64 %room, ptr %fmt, fp128 %v)
  %k2w0 = sext i32 %k2 to i64
  %k2t = add i64 %k2w0, %off
  %k2w = call i64 @llvm.umin.i64(i64 %k2t, i64 509)
  %needs = call i1 @edax_needs_point(ptr %tmp, i64 %k2w)
  br i1 %needs, label %addpoint, label %keep
addpoint:
  %dotp = getelementptr i8, ptr %tmp, i64 %k2w
  store i8 46, ptr %dotp
  %k3 = add i64 %k2w, 1
  %zerop = getelementptr i8, ptr %tmp, i64 %k3
  store i8 48, ptr %zerop
  %k4 = add i64 %k2w, 2
  store i64 %k4, ptr %n
  br label %emit
keep:
  store i64 %k2w, ptr %n
  br label %emit
emit:
  %nl = load i64, ptr %n
  call void @edax_pad(ptr %b, ptr %tmp, i64 %nl, ptr %spec, i8 62)
  ret void
}

define internal void @edax_flush(ptr %f, ptr %b, i1 %newline) {
entry:
  br i1 %newline, label %nl, label %write
nl:
  call void @edax_buf_put(ptr %b, ptr @edax_newline, i64 1)
  br label %write
write:
  %datap = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 0
  %lenp = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 1
  %capp = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 2
  %len = load i64, ptr %lenp
  %data = load ptr, ptr %datap
  %any = icmp ne i64 %len, 0
  br i1 %any, label %out, label %release
out:
  call i64 @fwrite(ptr %data, i64 1, i64 %len, ptr %f)
  br label %release
release:
  call void @edax_buf_free(ptr %b)
  store ptr null, ptr %datap
  store i64 0, ptr %lenp
  store i64 0, ptr %capp
  ret void
}

; The text and its newline under one lock of the stream, so lines of different threads don't mix.
define internal void @edax_write_str(ptr %f, ptr %s, i64 %n, i1 %newline) {
entry:
  call void @flockfile(ptr %f)
  call i64 @fwrite(ptr %s, i64 1, i64 %n, ptr %f)
  br i1 %newline, label %nl, label %done
nl:
  call i32 @fputc(i32 10, ptr %f)
  br label %done
done:
  call void @funlockfile(ptr %f)
  ret void
}

; Sleeps while the u32 at %p still holds %expected (FUTEX_WAIT_PRIVATE), and wakes up to %count
; sleepers (FUTEX_WAKE_PRIVATE). Spurious wake-ups are fine: callers check their condition again.
define internal void @edax_futex_wait(ptr %p, i32 %expected) {
entry:
  %r = call i64 (i64, ...) @syscall(i64 @@SYS_FUTEX@@, ptr %p, i32 128, i32 %expected, ptr null, ptr null, i32 0)
  ret void
}

; The same with a longest wait of %ns nanoseconds (a relative timeout).
define internal void @edax_futex_wait_for(ptr %p, i32 %expected, i64 %ns) {
entry:
  %ts = alloca { i64, i64 }, align 8
  %sec = udiv i64 %ns, 1000000000
  %rest = urem i64 %ns, 1000000000
  %sp = getelementptr inbounds { i64, i64 }, ptr %ts, i32 0, i32 0
  store i64 %sec, ptr %sp
  %np = getelementptr inbounds { i64, i64 }, ptr %ts, i32 0, i32 1
  store i64 %rest, ptr %np
  %r = call i64 (i64, ...) @syscall(i64 @@SYS_FUTEX@@, ptr %p, i32 128, i32 %expected, ptr %ts, ptr null, i32 0)
  ret void
}

define internal void @edax_futex_wake(ptr %p, i32 %count) {
entry:
  %r = call i64 (i64, ...) @syscall(i64 @@SYS_FUTEX@@, ptr %p, i32 129, i32 %count, ptr null, ptr null, i32 0)
  ret void
}

; Equal lengths first: different lengths never reach memcmp.
define internal i1 @edax_str_eq(ptr %a, i64 %an, ptr %b, i64 %bn) alwaysinline {
entry:
  %same = icmp eq i64 %an, %bn
  br i1 %same, label %bytes, label %no
bytes:
  %cmp = call i32 @memcmp(ptr %a, ptr %b, i64 %an)
  %zero = icmp eq i32 %cmp, 0
  ret i1 %zero
no:
  ret i1 false
}

; The stream a message goes to: stdout, or stderr when `err` is true.
define ptr @edax_stream(i1 %err) {
entry:
  %out = load ptr, ptr @stdout
  %er = load ptr, ptr @stderr
  %r = select i1 %err, ptr %er, ptr %out
  ret ptr %r
}

; Panics (spec 11): flush stdout, run the hook, print `file:line:col: panic in function: message`
; on stderr. Then the process ends - unless a debugger is attached: then this returns, and the
; generated code stops the debugger at the line that panicked (a debug trap right after the
; call) and calls @edax_panic_end.
define internal void @edax_panic_buf(ptr %loc, ptr %msg) cold {
entry:
  %b = alloca %edax_buf
  store %edax_buf zeroinitializer, ptr %b
  %out = load ptr, ptr @stdout
  call i32 @fflush(ptr %out)
  %filep = getelementptr inbounds %edax_loc, ptr %loc, i32 0, i32 0
  %file = load ptr, ptr %filep
  %flen = call i64 @strlen(ptr %file)
  call void @edax_buf_put(ptr %b, ptr %file, i64 %flen)
  call void @edax_buf_put(ptr %b, ptr @edax_colon, i64 1)
  %linep = getelementptr inbounds %edax_loc, ptr %loc, i32 0, i32 1
  %line = load i32, ptr %linep
  %line128 = zext i32 %line to i128
  call void @edax_fmt_u(ptr %b, i128 %line128, i1 false, ptr @edax_plain_spec)
  call void @edax_buf_put(ptr %b, ptr @edax_colon, i64 1)
  %colp = getelementptr inbounds %edax_loc, ptr %loc, i32 0, i32 2
  %col = load i32, ptr %colp
  %col128 = zext i32 %col to i128
  call void @edax_fmt_u(ptr %b, i128 %col128, i1 false, ptr @edax_plain_spec)
  call void @edax_buf_put(ptr %b, ptr @edax_panic_prefix, i64 7)
  %fnp = getelementptr inbounds %edax_loc, ptr %loc, i32 0, i32 3
  %fn = load ptr, ptr %fnp
  %has_fn = icmp ne ptr %fn, null
  br i1 %has_fn, label %named, label %message
named:
  %fnlen = call i64 @strlen(ptr %fn)
  call void @edax_buf_put(ptr %b, ptr @edax_panic_in, i64 4)
  call void @edax_buf_put(ptr %b, ptr %fn, i64 %fnlen)
  br label %message
message:
  call void @edax_buf_put(ptr %b, ptr @edax_colon_space, i64 2)
  %mdatap = getelementptr inbounds %edax_buf, ptr %msg, i32 0, i32 0
  %mlenp = getelementptr inbounds %edax_buf, ptr %msg, i32 0, i32 1
  %mdata = load ptr, ptr %mdatap
  %mlen = load i64, ptr %mlenp
  %hasmsg = icmp ne i64 %mlen, 0
  %safe = select i1 %hasmsg, ptr %mdata, ptr @edax_colon
  %slen = select i1 %hasmsg, i64 %mlen, i64 0
  call void @edax_buf_put(ptr %b, ptr %safe, i64 %slen)
  call void @edax_buf_put(ptr %b, ptr @edax_newline, i64 1)
  %datap = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 0
  %lenp = getelementptr inbounds %edax_buf, ptr %b, i32 0, i32 1
  %data = load ptr, ptr %datap
  %blen = load i64, ptr %lenp
  ; std::log's hook (spec 31): log the panic and write and flush every queued record first, so
  ; the panic is the last line. Taken once, so a panic inside the hook doesn't run it again.
  %hook = atomicrmw xchg ptr @edax_panic_hook, ptr null seq_cst
  %has_hook = icmp ne ptr %hook, null
  br i1 %has_hook, label %run_hook, label %print
run_hook:
  call void %hook(ptr %safe, i64 %slen, ptr %loc)
  %out2 = load ptr, ptr @stdout
  call i32 @fflush(ptr %out2)
  br label %print
print:
  %err = load ptr, ptr @stderr
  call i64 @fwrite(ptr %data, i64 1, i64 %blen, ptr %err)
  call i32 @fflush(ptr %err)
  %stop = call i1 @edax_debugger_attached()
  br i1 %stop, label %back, label %end
back:
  ret void
end:
  call void @edax_abort()
  unreachable
}

; Every abort of the runtime. With EDAX_PANIC_EXIT set (the test runner sets it), the process
; exits with abort's status (134) without raising SIGABRT: no core dump, no crash report from
; the desktop for panics a test expects.
define internal void @edax_abort() noreturn cold {
entry:
  %v = call ptr @getenv(ptr @edax_panic_exit_env)
  %set = icmp ne ptr %v, null
  br i1 %set, label %quiet, label %loud
quiet:
  call void @_exit(i32 134)
  unreachable
loud:
  call void @abort()
  unreachable
}

; The end of every panic. `%stopped`: the generated code has just stopped the debugger at the
; line that panicked; then the process exits with abort's status (134) instead of raising
; SIGABRT, so continuing doesn't stop the debugger a second time, inside abort.
define void @edax_panic_end(i1 %stopped) noreturn cold {
entry:
  br i1 %stopped, label %quiet, label %loud
quiet:
  call void @_exit(i32 134)
  unreachable
loud:
  call void @edax_abort()
  unreachable
}

; Whether a debugger traces this process: `TracerPid` in /proc/self/status is not 0. Read when a
; panic happens, so a debugger attached later counts.
define internal i1 @edax_debugger_attached() cold {
entry:
  %text = alloca [4096 x i8]
  %fd = call i32 (ptr, i32, ...) @open(ptr @edax_proc_status, i32 0)
  %bad = icmp slt i32 %fd, 0
  br i1 %bad, label %no, label %read
read:
  %n = call i64 @read(i32 %fd, ptr %text, i64 4095)
  call i32 @close(i32 %fd)
  %empty = icmp slt i64 %n, 1
  br i1 %empty, label %no, label %scan
scan:
  %endp = getelementptr inbounds i8, ptr %text, i64 %n
  store i8 0, ptr %endp
  %at = call ptr @strstr(ptr %text, ptr @edax_tracer_pid)
  %missing = icmp eq ptr %at, null
  br i1 %missing, label %no, label %number
number:
  %digits = getelementptr inbounds i8, ptr %at, i64 10
  %pid = call i64 @strtol(ptr %digits, ptr null, i32 10)
  %traced = icmp ne i64 %pid, 0
  ret i1 %traced
no:
  ret i1 false
}

@edax_panic_hook = internal global ptr null

; Sets the function a panic calls before printing its message: (message, length, location), see
; std::set_panic_hook.
define void @edax_set_panic_hook(ptr %hook) {
entry:
  store atomic ptr %hook, ptr @edax_panic_hook seq_cst, align 8
  ret void
}

; As edax_panic_buf, with a message made from a template: its bytes, where \01 stands for the next
; value as a signed integer and \02 for it as an unsigned one (at most two values: %a, then %b).
; One call keeps a check's failure path small in the code that has it.
define void @edax_panic_values(ptr %loc, ptr %t, i64 %n, i128 %a, i128 %b) cold {
entry:
  %buf = alloca %edax_buf
  store %edax_buf zeroinitializer, ptr %buf
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %step ]
  %k = phi i32 [ 0, %entry ], [ %k2, %step ]
  %more = icmp ult i64 %i, %n
  br i1 %more, label %body, label %done
body:
  %cp = getelementptr inbounds i8, ptr %t, i64 %i
  %c = load i8, ptr %cp
  %is_signed = icmp eq i8 %c, 1
  %is_unsigned = icmp eq i8 %c, 2
  %is_value = or i1 %is_signed, %is_unsigned
  br i1 %is_value, label %value, label %text
value:
  %first = icmp eq i32 %k, 0
  %v = select i1 %first, i128 %a, i128 %b
  br i1 %is_signed, label %signed, label %unsigned
signed:
  call void @edax_fmt_i(ptr %buf, i128 %v, ptr @edax_plain_spec)
  br label %counted
unsigned:
  call void @edax_fmt_u(ptr %buf, i128 %v, i1 false, ptr @edax_plain_spec)
  br label %counted
counted:
  %k1 = add i32 %k, 1
  br label %step
text:
  call void @edax_buf_put(ptr %buf, ptr %cp, i64 1)
  br label %step
step:
  %k2 = phi i32 [ %k1, %counted ], [ %k, %text ]
  %next = add i64 %i, 1
  br label %loop
done:
  call void @edax_panic_buf(ptr %loc, ptr %buf)
  ret void
}

; As edax_panic_buf, with the message as bytes: returns only when a debugger is attached.
define void @edax_panic_str(ptr %loc, ptr %s, i64 %n) cold {
entry:
  %b = alloca %edax_buf
  store %edax_buf zeroinitializer, ptr %b
  call void @edax_buf_put(ptr %b, ptr %s, i64 %n)
  call void @edax_panic_buf(ptr %loc, ptr %b)
  ret void
}

; main's result must be a valid exit status (spec 04).
define i32 @edax_exit_status(i128 %v, ptr %loc) {
entry:
  %low = icmp slt i128 %v, 0
  %high = icmp sgt i128 %v, 255
  %bad = or i1 %low, %high
  br i1 %bad, label %badb, label %good
badb:
  %b = alloca %edax_buf
  store %edax_buf zeroinitializer, ptr %b
  call void @edax_buf_put(ptr %b, ptr @edax_main_returned, i64 14)
  call void @edax_fmt_i(ptr %b, i128 %v, ptr @edax_plain_spec)
  call void @edax_buf_put(ptr %b, ptr @edax_not_valid, i64 __NOT_VALID_LEN__)
  call void @edax_panic_buf(ptr %loc, ptr %b)
  call void @llvm.debugtrap()
  call void @edax_panic_end(i1 true)
  unreachable
good:
  %r = trunc i128 %v to i32
  ret i32 %r
}

; The program's arguments (spec 04): raw for std::env::raw_args, and as std::str for main(args).
@edax_argc = internal global i32 0
@edax_argv = internal global ptr null

define i32 @edax_arg_count() {
entry:
  %c = load i32, ptr @edax_argc
  ret i32 %c
}

define ptr @edax_arg_values() {
entry:
  %v = load ptr, ptr @edax_argv
  ret ptr %v
}

; The C library's environment, for std::process (a child gets the parent's environment).
@environ = external global ptr

define ptr @edax_environ() {
entry:
  %e = load ptr, ptr @environ
  ret ptr %e
}

; Whether the n bytes at s are well-formed UTF-8.
define internal i1 @edax_utf8_valid(ptr %s, i64 %n) {
entry:
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %advance ]
  %more = icmp ult i64 %i, %n
  br i1 %more, label %lead, label %yes
lead:
  %bp = getelementptr i8, ptr %s, i64 %i
  %b = load i8, ptr %bp
  %ascii = icmp ult i8 %b, 128
  br i1 %ascii, label %one, label %multi
one:
  br label %advance
multi:
  %m2 = and i8 %b, 224
  %is2 = icmp eq i8 %m2, 192
  %ge2 = icmp uge i8 %b, 194
  %two = and i1 %is2, %ge2
  %m3 = and i8 %b, 240
  %three = icmp eq i8 %m3, 224
  %m4 = and i8 %b, 248
  %is4 = icmp eq i8 %m4, 240
  %le4 = icmp ule i8 %b, 244
  %four = and i1 %is4, %le4
  %l3 = select i1 %three, i64 3, i64 4
  %l2 = select i1 %two, i64 2, i64 %l3
  %known = or i1 %two, %three
  %known2 = or i1 %known, %four
  br i1 %known2, label %fits, label %no
fits:
  %end = add i64 %i, %l2
  %inside = icmp ule i64 %end, %n
  br i1 %inside, label %cont, label %no
cont:
  %j = phi i64 [ 1, %fits ], [ %j1, %contnext ]
  %done = icmp eq i64 %j, %l2
  br i1 %done, label %multidone, label %contbyte
contbyte:
  %k = add i64 %i, %j
  %cp = getelementptr i8, ptr %s, i64 %k
  %c = load i8, ptr %cp
  %cm = and i8 %c, 192
  %isc = icmp eq i8 %cm, 128
  br i1 %isc, label %contnext, label %no
contnext:
  %j1 = add i64 %j, 1
  br label %cont
multidone:
  br label %advance
advance:
  %step = phi i64 [ 1, %one ], [ %l2, %multidone ]
  %next = add i64 %i, %step
  br label %loop
yes:
  ret i1 true
no:
  ret i1 false
}

; Called by the entry point: keeps argc/argv and returns argv as an array of std::str.
define ptr @edax_main_args(i32 %argc, ptr %argv) {
entry:
  store i32 %argc, ptr @edax_argc
  store ptr %argv, ptr @edax_argv
  %n = sext i32 %argc to i64
  %bytes = mul i64 %n, 16
  %size = add i64 %bytes, 16
  %arr = call ptr @malloc(i64 %size)
  br label %loop
loop:
  %i = phi i64 [ 0, %entry ], [ %next, %store ]
  %more = icmp slt i64 %i, %n
  br i1 %more, label %body, label %done
body:
  %pp = getelementptr ptr, ptr %argv, i64 %i
  %p = load ptr, ptr %pp
  %len = call i64 @strlen(ptr %p)
  %ok = call i1 @edax_utf8_valid(ptr %p, i64 %len)
  br i1 %ok, label %store, label %bad
store:
  %slot = getelementptr { ptr, i64 }, ptr %arr, i64 %i
  %f0 = getelementptr { ptr, i64 }, ptr %slot, i32 0, i32 0
  store ptr %p, ptr %f0
  %f1 = getelementptr { ptr, i64 }, ptr %slot, i32 0, i32 1
  store i64 %len, ptr %f1
  %next = add i64 %i, 1
  br label %loop
bad:
  %err = load ptr, ptr @stderr
  %w = call i64 @fwrite(ptr @edax_bad_arg, i64 1, i64 __BAD_ARG_LEN__, ptr %err)
  call void @exit(i32 1)
  unreachable
done:
  ret ptr %arr
}
)IR";

} // namespace

std::span<const std::uint64_t> runtime_decimal_powers() { return kDecimalPowers; }

std::string runtime_decimal_powers_ir(std::string runtime_text) {
    std::string table = "@edax_decimal_powers = private unnamed_addr constant [1234 x i64] [";
    table.reserve(1234 * 26);
    for (std::size_t i = 0; i < 1234; ++i) {
        if (i) table += ", ";
        table += "i64 " + std::to_string(kDecimalPowers[i]);
    }
    table += "]\n";
    const std::string declaration = kDecimalPowersDeclaration;
    if (std::size_t at = runtime_text.find(declaration); at != std::string::npos) runtime_text.replace(at, declaration.size(), table);
    return runtime_text;
}

std::string llvm_runtime_ir() {
    const std::string bad_arg = "error: a command-line argument is not valid UTF-8 (read it with std::env::raw_args())\n";
    std::string out = kTypesAndDeclarations;
    out += bytes_global("edax_oom", "edax: out of memory\n");
    out += cstring_global("edax_true", "true");
    out += cstring_global("edax_false", "false");
    out += cstring_global("edax_nan", "NaN");
    out += cstring_global("edax_inf", "inf");
    out += cstring_global("edax_ninf", "-inf");
    out += cstring_global("edax_pinf", "+inf");
    out += kDecimalPowersDeclaration;
    out += cstring_global("edax_cfmt_f", "%.*f");
    out += cstring_global("edax_cfmt_plus_f", "%+.*f");
    out += cstring_global("edax_qfmt_g", "%%.%dg");   // a strfromf128 format: no '*', no flags
    out += cstring_global("edax_qfmt_f", "%%.%df");
    out += bytes_global("edax_newline", "\n");
    out += bytes_global("edax_colon", ":");
    out += bytes_global("edax_panic_prefix", ": panic");
    out += bytes_global("edax_panic_in", " in ");
    out += bytes_global("edax_colon_space", ": ");
    out += cstring_global("edax_proc_status", "/proc/self/status");
    out += cstring_global("edax_tracer_pid", "TracerPid:");
    out += cstring_global("edax_panic_exit_env", "EDAX_PANIC_EXIT");
    out += bytes_global("edax_main_returned", "main returned ");
    out += bytes_global("edax_not_valid", ", which is not a valid exit status (0 to 255)");
    std::string body = kBuffers;
    // The length of the exit-status suffix, written in the IR below.
    out += bytes_global("edax_bad_arg", bad_arg);
    std::string placeholder = "__NOT_VALID_LEN__";
    std::string len = std::to_string(std::string(", which is not a valid exit status (0 to 255)").size());
    for (std::size_t at = body.find(placeholder); at != std::string::npos; at = body.find(placeholder)) {
        body.replace(at, placeholder.size(), len);
    }
    for (std::size_t at = body.find("__BAD_ARG_LEN__"); at != std::string::npos; at = body.find("__BAD_ARG_LEN__")) {
        body.replace(at, 15, std::to_string(bad_arg.size()));
    }
    return out + body;
}

} // namespace edax
