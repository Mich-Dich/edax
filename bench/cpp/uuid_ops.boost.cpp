// Boost.Uuid: name_generator_sha1, to_string, string_generator and random_generator.
#include <boost/uuid/name_generator_sha1.hpp>
#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/string_generator.hpp>
#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <cstdint>
#include <cstdio>
#include <string>
int main() {
    boost::uuids::name_generator_sha1 named(boost::uuids::ns::dns()); boost::uuids::string_generator parse; boost::uuids::random_generator random;
    uint64_t h = 0, same = 0, versions = 0;
    for (uint32_t i = 0; i < 500000; ++i) {
        boost::uuids::uuid id = named("host-" + std::to_string(i) + ".example.com");
        std::string text = boost::uuids::to_string(id); boost::uuids::uuid back = parse(text); if (back == id) ++same;
        uint64_t high = 0, low = 0; for (int k = 0; k < 8; ++k) { high = high << 8 | id.data[k]; low = low << 8 | id.data[8 + k]; }
        h = ((h ^ high) * 1099511628211ull) ^ low;
        versions += random().version();
    }
    std::printf("%llu %llu %llu\n", (unsigned long long)h, (unsigned long long)same, (unsigned long long)versions);
}
