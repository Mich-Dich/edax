// Many template instantiations: 40 struct types, each put through a generic holder, a vector,
// an unordered_map, a sort with a lambda and a function template.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <unordered_map>
#include <vector>

template<class T> struct holder {
    std::vector<T> items;
    void add(T item) { items.push_back(item); }
    uint64_t total() const { uint64_t sum = 0; for (const T& item : items) sum += item.value; return sum; }
};

template<class T> uint64_t weigh(const std::vector<T>& items) {
    std::vector<T> sorted = items;
    std::stable_sort(sorted.begin(), sorted.end(), [](const T& a, const T& b) { return a.value > b.value; });
    std::unordered_map<uint32_t, T> by_value; for (const T& item : sorted) by_value.insert_or_assign(item.value, item);
    holder<T> h; for (const T& item : sorted) h.add(item);
    return h.total() + by_value.size() + sorted[0].value;
}

struct s0 { uint32_t value = 0; uint32_t extra = 0; };
struct s1 { uint32_t value = 0; uint32_t extra = 1; };
struct s2 { uint32_t value = 0; uint32_t extra = 2; };
struct s3 { uint32_t value = 0; uint32_t extra = 3; };
struct s4 { uint32_t value = 0; uint32_t extra = 4; };
struct s5 { uint32_t value = 0; uint32_t extra = 5; };
struct s6 { uint32_t value = 0; uint32_t extra = 6; };
struct s7 { uint32_t value = 0; uint32_t extra = 7; };
struct s8 { uint32_t value = 0; uint32_t extra = 8; };
struct s9 { uint32_t value = 0; uint32_t extra = 9; };
struct s10 { uint32_t value = 0; uint32_t extra = 10; };
struct s11 { uint32_t value = 0; uint32_t extra = 11; };
struct s12 { uint32_t value = 0; uint32_t extra = 12; };
struct s13 { uint32_t value = 0; uint32_t extra = 13; };
struct s14 { uint32_t value = 0; uint32_t extra = 14; };
struct s15 { uint32_t value = 0; uint32_t extra = 15; };
struct s16 { uint32_t value = 0; uint32_t extra = 16; };
struct s17 { uint32_t value = 0; uint32_t extra = 17; };
struct s18 { uint32_t value = 0; uint32_t extra = 18; };
struct s19 { uint32_t value = 0; uint32_t extra = 19; };
struct s20 { uint32_t value = 0; uint32_t extra = 20; };
struct s21 { uint32_t value = 0; uint32_t extra = 21; };
struct s22 { uint32_t value = 0; uint32_t extra = 22; };
struct s23 { uint32_t value = 0; uint32_t extra = 23; };
struct s24 { uint32_t value = 0; uint32_t extra = 24; };
struct s25 { uint32_t value = 0; uint32_t extra = 25; };
struct s26 { uint32_t value = 0; uint32_t extra = 26; };
struct s27 { uint32_t value = 0; uint32_t extra = 27; };
struct s28 { uint32_t value = 0; uint32_t extra = 28; };
struct s29 { uint32_t value = 0; uint32_t extra = 29; };
struct s30 { uint32_t value = 0; uint32_t extra = 30; };
struct s31 { uint32_t value = 0; uint32_t extra = 31; };
struct s32 { uint32_t value = 0; uint32_t extra = 32; };
struct s33 { uint32_t value = 0; uint32_t extra = 33; };
struct s34 { uint32_t value = 0; uint32_t extra = 34; };
struct s35 { uint32_t value = 0; uint32_t extra = 35; };
struct s36 { uint32_t value = 0; uint32_t extra = 36; };
struct s37 { uint32_t value = 0; uint32_t extra = 37; };
struct s38 { uint32_t value = 0; uint32_t extra = 38; };
struct s39 { uint32_t value = 0; uint32_t extra = 39; };

int main() {
    uint64_t sum = 0;
    { std::vector<s0> v; for (uint32_t k = 0; k < 10; ++k) v.push_back(s0{(k * 3) % 17}); sum += weigh(v); }
    { std::vector<s1> v; for (uint32_t k = 0; k < 11; ++k) v.push_back(s1{(k * 4) % 17}); sum += weigh(v); }
    { std::vector<s2> v; for (uint32_t k = 0; k < 12; ++k) v.push_back(s2{(k * 5) % 17}); sum += weigh(v); }
    { std::vector<s3> v; for (uint32_t k = 0; k < 13; ++k) v.push_back(s3{(k * 6) % 17}); sum += weigh(v); }
    { std::vector<s4> v; for (uint32_t k = 0; k < 14; ++k) v.push_back(s4{(k * 7) % 17}); sum += weigh(v); }
    { std::vector<s5> v; for (uint32_t k = 0; k < 15; ++k) v.push_back(s5{(k * 8) % 17}); sum += weigh(v); }
    { std::vector<s6> v; for (uint32_t k = 0; k < 16; ++k) v.push_back(s6{(k * 9) % 17}); sum += weigh(v); }
    { std::vector<s7> v; for (uint32_t k = 0; k < 17; ++k) v.push_back(s7{(k * 10) % 17}); sum += weigh(v); }
    { std::vector<s8> v; for (uint32_t k = 0; k < 18; ++k) v.push_back(s8{(k * 11) % 17}); sum += weigh(v); }
    { std::vector<s9> v; for (uint32_t k = 0; k < 19; ++k) v.push_back(s9{(k * 12) % 17}); sum += weigh(v); }
    { std::vector<s10> v; for (uint32_t k = 0; k < 20; ++k) v.push_back(s10{(k * 13) % 17}); sum += weigh(v); }
    { std::vector<s11> v; for (uint32_t k = 0; k < 21; ++k) v.push_back(s11{(k * 14) % 17}); sum += weigh(v); }
    { std::vector<s12> v; for (uint32_t k = 0; k < 22; ++k) v.push_back(s12{(k * 15) % 17}); sum += weigh(v); }
    { std::vector<s13> v; for (uint32_t k = 0; k < 23; ++k) v.push_back(s13{(k * 16) % 17}); sum += weigh(v); }
    { std::vector<s14> v; for (uint32_t k = 0; k < 24; ++k) v.push_back(s14{(k * 17) % 17}); sum += weigh(v); }
    { std::vector<s15> v; for (uint32_t k = 0; k < 25; ++k) v.push_back(s15{(k * 18) % 17}); sum += weigh(v); }
    { std::vector<s16> v; for (uint32_t k = 0; k < 26; ++k) v.push_back(s16{(k * 19) % 17}); sum += weigh(v); }
    { std::vector<s17> v; for (uint32_t k = 0; k < 27; ++k) v.push_back(s17{(k * 20) % 17}); sum += weigh(v); }
    { std::vector<s18> v; for (uint32_t k = 0; k < 28; ++k) v.push_back(s18{(k * 21) % 17}); sum += weigh(v); }
    { std::vector<s19> v; for (uint32_t k = 0; k < 29; ++k) v.push_back(s19{(k * 22) % 17}); sum += weigh(v); }
    { std::vector<s20> v; for (uint32_t k = 0; k < 30; ++k) v.push_back(s20{(k * 23) % 17}); sum += weigh(v); }
    { std::vector<s21> v; for (uint32_t k = 0; k < 31; ++k) v.push_back(s21{(k * 24) % 17}); sum += weigh(v); }
    { std::vector<s22> v; for (uint32_t k = 0; k < 32; ++k) v.push_back(s22{(k * 25) % 17}); sum += weigh(v); }
    { std::vector<s23> v; for (uint32_t k = 0; k < 33; ++k) v.push_back(s23{(k * 26) % 17}); sum += weigh(v); }
    { std::vector<s24> v; for (uint32_t k = 0; k < 34; ++k) v.push_back(s24{(k * 27) % 17}); sum += weigh(v); }
    { std::vector<s25> v; for (uint32_t k = 0; k < 35; ++k) v.push_back(s25{(k * 28) % 17}); sum += weigh(v); }
    { std::vector<s26> v; for (uint32_t k = 0; k < 36; ++k) v.push_back(s26{(k * 29) % 17}); sum += weigh(v); }
    { std::vector<s27> v; for (uint32_t k = 0; k < 37; ++k) v.push_back(s27{(k * 30) % 17}); sum += weigh(v); }
    { std::vector<s28> v; for (uint32_t k = 0; k < 38; ++k) v.push_back(s28{(k * 31) % 17}); sum += weigh(v); }
    { std::vector<s29> v; for (uint32_t k = 0; k < 39; ++k) v.push_back(s29{(k * 32) % 17}); sum += weigh(v); }
    { std::vector<s30> v; for (uint32_t k = 0; k < 40; ++k) v.push_back(s30{(k * 33) % 17}); sum += weigh(v); }
    { std::vector<s31> v; for (uint32_t k = 0; k < 41; ++k) v.push_back(s31{(k * 34) % 17}); sum += weigh(v); }
    { std::vector<s32> v; for (uint32_t k = 0; k < 42; ++k) v.push_back(s32{(k * 35) % 17}); sum += weigh(v); }
    { std::vector<s33> v; for (uint32_t k = 0; k < 43; ++k) v.push_back(s33{(k * 36) % 17}); sum += weigh(v); }
    { std::vector<s34> v; for (uint32_t k = 0; k < 44; ++k) v.push_back(s34{(k * 37) % 17}); sum += weigh(v); }
    { std::vector<s35> v; for (uint32_t k = 0; k < 45; ++k) v.push_back(s35{(k * 38) % 17}); sum += weigh(v); }
    { std::vector<s36> v; for (uint32_t k = 0; k < 46; ++k) v.push_back(s36{(k * 39) % 17}); sum += weigh(v); }
    { std::vector<s37> v; for (uint32_t k = 0; k < 47; ++k) v.push_back(s37{(k * 40) % 17}); sum += weigh(v); }
    { std::vector<s38> v; for (uint32_t k = 0; k < 48; ++k) v.push_back(s38{(k * 41) % 17}); sum += weigh(v); }
    { std::vector<s39> v; for (uint32_t k = 0; k < 49; ++k) v.push_back(s39{(k * 42) % 17}); sum += weigh(v); }
    std::printf("%llu\n", (unsigned long long)sum);
    return 0;
}
