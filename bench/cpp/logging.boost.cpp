// Boost.Log: a synchronous text file sink on /dev/null with a severity filter, the same records.
#include <boost/log/expressions.hpp>
#include <boost/log/trivial.hpp>
#include <boost/log/utility/setup/file.hpp>
#include <cstdio>
namespace logging = boost::log;
int main() {
    logging::add_file_log(logging::keywords::file_name = "/dev/null", logging::keywords::format = "%Severity% %Message%",
                          logging::keywords::auto_flush = false);
    logging::core::get()->set_filter(logging::trivial::severity >= logging::trivial::info);
    for (unsigned i = 0; i < 1000000; ++i) {
        BOOST_LOG_TRIVIAL(info) << "loaded " << i << " meshes in " << i % 97 << " ms";
        BOOST_LOG_TRIVIAL(debug) << "skipped " << i;
    }
    logging::core::get()->flush();
    std::printf("2000000\n");
}
