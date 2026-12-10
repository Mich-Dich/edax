// Boost.Serialization: a binary archive in memory (not self-describing: no field names).
#include <boost/archive/binary_iarchive.hpp>
#include <boost/archive/binary_oarchive.hpp>
#include <boost/serialization/string.hpp>
#include <boost/serialization/vector.hpp>
#include <cstdint>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>
struct record {
    uint32_t id = 0; float x = 0, y = 0, z = 0; std::string name;
    template <class A> void serialize(A& a, unsigned) { a & id & x & y & z & name; }
};
int main() {
    std::vector<record> list;
    for (uint32_t i = 0; i < 200000; ++i) list.push_back({i, float(i % 100), 1.5f, -2.0f, "node" + std::to_string(i % 1000)});
    uint64_t check = 0;
    for (int round = 0; round < 5; ++round) {
        std::stringstream bytes;
        { boost::archive::binary_oarchive out(bytes); out << list; }
        std::vector<record> back;
        { boost::archive::binary_iarchive in(bytes); in >> back; }
        for (auto& r : back) check += uint64_t(r.id) + r.name.size() + uint64_t(r.x);
    }
    std::printf("%llu\n", (unsigned long long)check);
}
