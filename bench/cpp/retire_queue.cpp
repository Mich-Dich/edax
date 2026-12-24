// A std::deque of (number, value).
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <memory>
static std::atomic<uint64_t> freed{0};
struct buffer { uint64_t id; std::unique_ptr<uint64_t> memory; buffer(uint64_t i, uint64_t v) : id(i), memory(std::make_unique<uint64_t>(v)) {} buffer(buffer&&) = default; ~buffer() { if (memory) freed.fetch_add(*memory & 1, std::memory_order_relaxed); } };
int main() {
    std::deque<std::pair<uint64_t, buffer>> queue; uint64_t released = 0, most = 0;
    for (uint64_t frame = 0; frame < 5000; ++frame) {
        for (uint64_t i = 0; i < 2000; ++i) queue.emplace_back(frame + 3, buffer(i, frame + i));
        most = std::max<uint64_t>(most, queue.size());
        while (!queue.empty() && queue.front().first <= frame) { queue.pop_front(); ++released; }
    }
    released += queue.size(); queue.clear();
    std::printf("%llu %llu %llu\n", (unsigned long long)released, (unsigned long long)most, (unsigned long long)freed.load());
}
