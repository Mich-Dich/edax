// Boost.ProgramOptions: the same command line into variables, 200k times.
#include <boost/program_options.hpp>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
namespace po = boost::program_options;
int main() {
    const char* line[] = {"editor", "game.edp", "-v", "-v", "--threads", "8", "--renderer", "opengl",
                          "--plugin", "physics", "--plugin", "audio", "--scale=1.5"};
    uint64_t check = 0;
    for (int i = 0; i < 200000; ++i) {
        po::options_description d;
        d.add_options()("project", po::value<std::string>())("verbose,v", po::value<int>()->zero_tokens()->default_value(0)->implicit_value(1)->composing())
            ("quiet,q", po::bool_switch())("threads,t", po::value<unsigned>()->default_value(4))("renderer", po::value<std::string>()->default_value("vulkan"))
            ("plugin", po::value<std::vector<std::string>>()->composing())("scale", po::value<double>()->default_value(1.0));
        po::positional_options_description p;
        p.add("project", 1);
        po::variables_map vm;
        po::store(po::command_line_parser(13, line).options(d).positional(p).run(), vm);
        po::notify(vm);
        // -v given twice: count the occurrences, as std::args' flag counter does.
        unsigned verbosity = 0;
        for (int k = 1; k < 13; ++k) if (std::string(line[k]) == "-v") ++verbosity;
        check += verbosity + vm["threads"].as<unsigned>() + vm["plugin"].as<std::vector<std::string>>().size() + vm["project"].as<std::string>().size();
    }
    std::printf("%llu\n", (unsigned long long)check);
}
