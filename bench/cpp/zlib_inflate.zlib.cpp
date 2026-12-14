// zlib's inflate.
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
#include <zlib.h>
int main() {
    std::ifstream in("bench/data/text.z", std::ios::binary);
    std::vector<unsigned char> file((std::istreambuf_iterator<char>(in)), {});
    uint64_t h = 1469598103934665603ull, bytes = 0; std::vector<unsigned char> out;
    for (int round = 0; round < 5; ++round) {
        z_stream z{}; inflateInit(&z); z.next_in = file.data(); z.avail_in = uInt(file.size()); out.clear(); unsigned char buf[1 << 16];
        int r;
        do { z.next_out = buf; z.avail_out = sizeof buf; r = inflate(&z, Z_NO_FLUSH); out.insert(out.end(), buf, buf + (sizeof buf - z.avail_out)); } while (r == Z_OK);
        inflateEnd(&z);
        bytes += out.size();
        for (size_t i = 0; i < out.size() / 4096; ++i) h = (h ^ out[i * 4096]) * 1099511628211ull;
    }
    std::printf("%llu %llu\n", (unsigned long long)bytes, (unsigned long long)h);
}
