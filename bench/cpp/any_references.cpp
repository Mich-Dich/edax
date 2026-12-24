// A void* with a std::type_info const*, compared by hand.
#include <cstdint>
#include <cstdio>
#include <typeinfo>
struct health { uint32_t points = 100; }; struct armour { uint64_t plates = 3; }; struct speed { float now = 1; }; struct tag { uint8_t letter = 65; };
struct any_mut { void* at; const std::type_info* type; template<class T> static any_mut of(T& v) { return {&v, &typeid(T)}; } template<class T> T* get() const { return *type == typeid(T) ? static_cast<T*>(at) : nullptr; } };
static void hurt(any_mut v) { if (auto* h = v.get<health>()) h->points = h->points * 5 + 1; }
static void plate(any_mut v) { if (auto* a = v.get<armour>()) a->plates += 2; }
static uint64_t look(any_mut v) { if (auto* h = v.get<health>()) return h->points & 7; if (auto* a = v.get<armour>()) return a->plates & 3; if (v.get<speed>()) return 1; return 2; }
int main() {
    void (*handlers[2])(any_mut) = {hurt, plate}; health h; armour a; speed s; tag t; uint32_t seed = 12345; uint64_t total = 0;
    for (uint32_t i = 0; i < 60000000; ++i) {
        seed = seed * 1664525u + 1013904223u; size_t which = (seed >> 9) & 1; any_mut v;
        switch ((seed >> 16) % 4) { case 0: v = any_mut::of(h); break; case 1: v = any_mut::of(a); break; case 2: v = any_mut::of(s); break; default: v = any_mut::of(t); }
        handlers[which](v); total += look(v);
    }
    std::printf("%llu %u %llu\n", (unsigned long long)total, h.points, (unsigned long long)a.plates);
}
