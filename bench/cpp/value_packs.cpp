// A template over size_t... with a fold expression.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>
template<class T, size_t... N> struct tensor {
    std::vector<T> data; explicit tensor(T v) : data((N * ...), v) {}
    size_t offset(const std::array<size_t, 3>& at) const { size_t out = 0, k = 0; ((out = out * N + at[k++]), ...); return out; }
};
int main() {
    tensor<float, 16, 24, 32> a(0.0f), b(0.0f);
    for (size_t i = 0; i < a.data.size(); ++i) a.data[i] = float(uint32_t(i * 7919 % 1000));
    double total = 0.0;
    for (int round = 0; round < 6000; ++round) {
        for (size_t z = 1; z < 15; ++z) for (size_t y = 1; y < 23; ++y) for (size_t x = 1; x < 31; ++x) {
            float sum = a.data[a.offset({z, y, x})] * 0.4f + (a.data[a.offset({z - 1, y, x})] + a.data[a.offset({z + 1, y, x})] + a.data[a.offset({z, y - 1, x})]
                + a.data[a.offset({z, y + 1, x})] + a.data[a.offset({z, y, x - 1})] + a.data[a.offset({z, y, x + 1})]) * 0.1f;
            b.data[b.offset({z, y, x})] = sum;
        }
        std::swap(a, b); total += a.data[a.offset({7, 11, 13})];
    }
    std::printf("%lld\n", (long long)(total * 1000.0));
}
