// Without Boost: a min/max loop.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>
struct vec3 { float x, y, z; };
int main() {
    std::vector<vec3> points;
    uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 10000000; ++i) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        points.push_back({float(x % 2000) - 1000.0f, float((x >> 11) % 500), float((x >> 3) % 300) - 7.0f});
    }
    float check = 0;
    for (int round = 0; round < 5; ++round) {
        vec3 lo = points[0], hi = points[0];
        for (auto& p : points) {
            lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); lo.z = std::min(lo.z, p.z);
            hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); hi.z = std::max(hi.z, p.z);
        }
        check += lo.x + lo.y + lo.z + hi.x + hi.y + hi.z;
    }
    std::printf("%lld\n", (long long)check);
}
