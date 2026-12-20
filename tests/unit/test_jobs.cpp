#include "edax/jobs.hpp"
#include "edax_test.hpp"

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

using namespace edax;

namespace {
// Sets the number of slots for one test and puts the old number back.
struct Limit {
    unsigned before = jobs::limit();
    explicit Limit(unsigned n) { jobs::set_limit(n); }
    ~Limit() { jobs::set_limit(before); }
};
} // namespace

TEST_CASE("jobs: parallel_for calls every index once") {
    Limit                          limit(4);
    jobs::Slot                     slot;
    std::vector<std::atomic<int>>  calls(500);
    jobs::parallel_for(calls.size(), [&](std::size_t i) { ++calls[i]; });
    for (const std::atomic<int>& c : calls) CHECK_EQ(c.load(), 1);
}

TEST_CASE("jobs: no more work at once than slots") {
    Limit            limit(3);
    jobs::Slot       slot;
    std::atomic<int> now{0}, most{0};
    jobs::parallel_for(40, [&](std::size_t) {
        int n = ++now;
        for (int m = most.load(); n > m && !most.compare_exchange_weak(m, n);) {
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        --now;
    });
    CHECK(most.load() <= 3);
    CHECK(most.load() >= 1);
}

TEST_CASE("jobs: parallel_for finishes on the caller's slot when no other is free") {
    Limit      limit(1);
    jobs::Slot slot;   // the only one
    int        sum = 0;
    jobs::parallel_for(10, [&](std::size_t i) { sum += static_cast<int>(i); });
    CHECK_EQ(sum, 45);
}

TEST_CASE("jobs: two targets' loops share the slots") {
    Limit                    limit(2);
    std::atomic<int>         now{0}, most{0}, done{0};
    auto target = [&] {
        jobs::Slot slot;
        jobs::parallel_for(20, [&](std::size_t) {
            int n = ++now;
            for (int m = most.load(); n > m && !most.compare_exchange_weak(m, n);) {
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            --now;
            ++done;
        });
    };
    std::thread a(target), b(target);
    a.join();
    b.join();
    CHECK_EQ(done.load(), 40);
    CHECK(most.load() <= 2);
}

TEST_CASE("jobs: a paused slot lets another thread work") {
    Limit            limit(1);
    jobs::Slot       slot;
    std::atomic<bool> ran{false};
    {
        jobs::Pause pause;
        std::thread other([&] {
            jobs::Slot theirs;
            ran = true;
        });
        other.join();
    }
    CHECK(ran.load());
}
