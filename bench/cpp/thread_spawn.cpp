// std::thread started and joined, the result through a captured variable.
#include <cstdint>
#include <cstdio>
#include <thread>
int main() { uint64_t sum = 0; for (uint64_t i = 0; i < 20000; ++i) { uint64_t r = 0; std::thread t([&r, i] { r = i * 2; }); t.join(); sum += r; } std::printf("%llu\n", (unsigned long long)sum); }
