// std::pmr::monotonic_buffer_resource on a 1 MB buffer, released every frame.
#include <cstdint>
#include <cstdio>
#include <memory_resource>
#include <vector>
struct particle { float x, y; uint32_t id; };
int main() {
    std::vector<std::byte> buffer(1 << 20);
    uint64_t sum = 0;
    for (uint32_t f = 0; f < 2000; ++f) {
        std::pmr::monotonic_buffer_resource frame(buffer.data(), buffer.size());
        std::pmr::polymorphic_allocator<particle> alloc(&frame);
        std::vector<particle*> live; live.reserve(10000);
        for (uint32_t i = 0; i < 10000; ++i) { particle* p = alloc.allocate(1); *p = {1.0f, 2.0f, i ^ f}; live.push_back(p); }
        for (particle* p : live) sum += p->id;
    }
    std::printf("%llu\n", (unsigned long long)sum);
}
