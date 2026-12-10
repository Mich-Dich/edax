// Boost.Random: mt19937 with uniform_01<float>.
#include <boost/random/mersenne_twister.hpp>
#include <boost/random/uniform_01.hpp>
#include <cstdio>
int main() {
    boost::random::mt19937 rng(42);
    boost::random::uniform_01<float> unit;
    double sum = 0.0;
    for (unsigned i = 0; i < 50000000; ++i) sum += unit(rng);
    std::printf("%.3f\n", sum / 50000000.0);
}
