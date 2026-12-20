#include "run_options.hpp"

#include <boost/program_options.hpp>

#include <algorithm>
#include <format>
#include <sstream>
#include <thread>
#include <vector>

namespace bq::benchmark {

namespace {

namespace po = boost::program_options;

std::size_t default_threads() {
    return std::clamp<std::size_t>(std::thread::hardware_concurrency(), 1, 8);
}

po::options_description options_description() {
    constexpr sampling full;
    po::options_description description("Options");
    description.add_options()
        ("data", po::value<std::vector<std::string>>()->composing()->value_name("DIR"),
         "data folder, may be given more than once (default: data/ next to the program, else the "
         "benchmark data folders of the build)")
        ("out", po::value<std::string>()->value_name("FILE"),
         "result file, - for standard output (default: result-<host>.txt)")
        ("rounds", po::value<int>()->value_name("N"),
         std::format("timing rounds per row (default: {})", full.rounds).c_str())
        ("min-time", po::value<double>()->value_name("SECONDS"),
         std::format("least time of one round of a row (default: {})", full.min_seconds).c_str())
        ("warmup", po::value<double>()->value_name("SECONDS"),
         std::format("warm-up time per row (default: {})", full.warmup_seconds).c_str())
        ("quick", po::bool_switch(),
         std::format("--rounds={} --min-time={} --warmup={}", quick_timing.rounds,
                     quick_timing.min_seconds, quick_timing.warmup_seconds)
             .c_str())
        ("threads", po::value<int>()->value_name("N"),
         "threads of the parallel bqz rows, the calling thread included (default: min(logical cpus, 8))")
        ("inputs", po::value<std::string>()->value_name("GLOBS"),
         "measure and convert only the inputs whose stems match, such as base,third-party/*")
        ("formats", po::value<std::string>()->value_name("GLOBS"),
         "rows of these formats only, such as bqd,json+lz4 (reference rows always run)")
        ("libraries", po::value<std::string>()->value_name("GLOBS"),
         "rows of these libraries only, such as bq,bq-arena,rapidjson; bq also selects bq/N (reference "
         "rows always run)")
        ("no-load", po::bool_switch(), "no load rows")
        ("no-save", po::bool_switch(), "no save rows")
        ("diagnostics", po::bool_switch(),
         "add the bq-arena-reuse rows: arena loads into memory that stays mapped")
        ("cpu", po::value<int>()->value_name("N"),
         "pin the measuring thread to this CPU (default: no pinning)")
        ("help", po::bool_switch(), "print this usage and exit");
    return description;
}

struct range_error {
    std::string message;
};

template <class Number>
void take(po::variables_map const& values, char const* name, Number least, Number& target) {
    if (!values.count(name)) {
        return;
    }
    auto const value = values[name].as<Number>();
    if (value < least) {
        std::ostringstream message;
        message << "--" << name << " must be at least " << least;
        throw range_error{message.str()};
    }
    target = value;
}

void take_filter(po::variables_map const& values, filter& target) {
    if (!values.count(target.option)) {
        return;
    }
    target = parse_filter(target.option, values[target.option].as<std::string>());
    if (std::ranges::any_of(target.globs, &std::string::empty)) {
        throw range_error{"--" + target.option + " has an empty glob"};
    }
}

} // namespace

std::expected<run_options, std::string> parse_command_line(std::span<std::string const> arguments) {
    po::variables_map values;
    try {
        po::store(po::command_line_parser(std::vector(arguments.begin(), arguments.end()))
                      .options(options_description())
                      .run(),
                  values);
    } catch (po::error const& failure) {
        return std::unexpected(failure.what());
    }
    run_options result;
    result.threads = default_threads();
    result.quick = values["quick"].as<bool>();
    result.help = values["help"].as<bool>();
    result.load = !values["no-load"].as<bool>();
    result.save = !values["no-save"].as<bool>();
    result.diagnostics = values["diagnostics"].as<bool>();
    if (!result.load && !result.save) {
        return std::unexpected("--no-load and --no-save together leave no rows");
    }
    if (result.quick) {
        result.timing = quick_timing;
    }
    if (values.count("data")) {
        for (auto const& folder : values["data"].as<std::vector<std::string>>()) {
            result.data.emplace_back(folder);
        }
    }
    if (values.count("out")) {
        result.out = values["out"].as<std::string>();
    }
    try {
        take(values, "rounds", 1, result.timing.rounds);
        take(values, "min-time", 0.0, result.timing.min_seconds);
        take(values, "warmup", 0.0, result.timing.warmup_seconds);
        int threads = static_cast<int>(result.threads);
        take(values, "threads", 1, threads);
        result.threads = static_cast<std::size_t>(threads);
        int cpu = -1;
        take(values, "cpu", 0, cpu);
        if (cpu >= 0) {
            result.cpu = cpu;
        }
        take_filter(values, result.inputs);
        take_filter(values, result.formats);
        take_filter(values, result.libraries);
    } catch (range_error const& failure) {
        return std::unexpected(failure.message);
    }
    return result;
}

std::string usage() {
    std::ostringstream text;
    text << "usage: benchmark [options]\n" << options_description();
    return text.str();
}

} // namespace bq::benchmark
