// C++20 <chrono>: std::chrono::zoned_time with locate_zone, and year_month_day for the fields.
#include <chrono>
#include <cstdint>
#include <cstdio>
int main() {
    using namespace std::chrono;
    const time_zone* oslo = locate_zone("Europe/Oslo"); const time_zone* ny = locate_zone("America/New_York");
    uint64_t sum = 0, dst = 0; int64_t t = 946684800;
    for (uint32_t i = 0; i < 2000000; ++i) {
        t += 431 + int64_t(i % 100); sys_seconds w{seconds{t}};
        auto la = oslo->to_local(w); auto lb = ny->to_local(w);
        auto da = floor<days>(la); auto db = floor<days>(lb); auto dc = floor<days>(w);
        year_month_day ya{da}, yb{db}, yc{dc};
        hh_mm_ss ha{la - da}, hb{lb - db}, hc{w - dc};
        sum += uint64_t(ha.hours().count()) + uint64_t(unsigned(ya.day())) * 3 + uint64_t(hb.hours().count()) * 5 + uint64_t(unsigned(yb.month())) + uint64_t(hc.minutes().count()) + uint64_t(int(yc.year())) % 100;
        if (oslo->get_info(w).save != minutes{0}) ++dst;
    }
    std::printf("%llu %llu %lld\n", (unsigned long long)sum, (unsigned long long)dst, (long long)t);
}
