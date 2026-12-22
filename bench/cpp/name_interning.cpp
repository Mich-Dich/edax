// The same interning with std::unordered_map<std::string, uint32_t> and a std::vector of the names.
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>
int main() {
    std::vector<std::string> wanted;
    for (uint32_t i = 0; i < 50000; ++i) wanted.push_back("content/models/harbour/crane_" + std::to_string(i * 7919u % 100003u) + ".mesh");
    std::unordered_map<std::string, uint32_t> ids; std::vector<std::string> names;
    uint32_t x = 2463534242u; uint64_t sum = 0, letters = 0;
    for (uint32_t i = 0; i < 3000000; ++i) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        const std::string& name = wanted[x % 50000];
        uint32_t id;
        auto found = ids.find(name);
        if (found != ids.end()) id = found->second;
        else { id = uint32_t(names.size()); ids.emplace(name, id); names.push_back(name); }
        sum += id; letters += names[id].size();
    }
    std::printf("%zu %llu %llu\n", names.size(), (unsigned long long)sum, (unsigned long long)letters);
}
