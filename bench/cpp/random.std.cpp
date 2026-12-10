// std::mt19937 with uniform_real_distribution<float>.
#include <cstdio>
#include <random>
int main() {
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    double sum = 0.0;
    for (unsigned i = 0; i < 50000000; ++i) sum += unit(rng);
    std::printf("%.3f\n", sum / 50000000.0);
}
