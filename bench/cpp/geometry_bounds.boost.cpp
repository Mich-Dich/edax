// Boost.Geometry: envelope of a multi_point.
#include <boost/geometry.hpp>
#include <cstdint>
#include <cstdio>
namespace bg = boost::geometry;
using point = bg::model::point<float, 3, bg::cs::cartesian>;
int main() {
    bg::model::multi_point<point> points;
    uint32_t x = 2463534242u;
    for (uint32_t i = 0; i < 10000000; ++i) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        points.push_back(point(float(x % 2000) - 1000.0f, float((x >> 11) % 500), float((x >> 3) % 300) - 7.0f));
    }
    float check = 0;
    for (int round = 0; round < 5; ++round) {
        bg::model::box<point> box;
        bg::envelope(points, box);
        check += bg::get<0>(box.min_corner()) + bg::get<1>(box.min_corner()) + bg::get<2>(box.min_corner()) +
                 bg::get<0>(box.max_corner()) + bg::get<1>(box.max_corner()) + bg::get<2>(box.max_corner());
    }
    std::printf("%lld\n", (long long)check);
}
