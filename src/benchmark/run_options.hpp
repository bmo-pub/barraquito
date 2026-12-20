#pragma once

#include "filters.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace bq::benchmark {

struct sampling {
    int rounds = 5;
    double min_seconds = 0.15;
    double warmup_seconds = 0.1;
};

inline constexpr sampling quick_timing{.rounds = 3, .min_seconds = 0.05, .warmup_seconds = 0.05};

struct run_options {
    // The --data folders, in the order given.
    std::vector<std::filesystem::path> data;
    // The result file; "-" is standard output. Without it, result-<host>.txt.
    std::optional<std::filesystem::path> out;
    sampling timing;
    bool quick = false;
    // Helper threads of the parallel bqz rows.
    std::size_t threads = 1;
    // Stems of the inputs to measure and convert.
    filter inputs{"inputs", {}};
    // The parts of a row name `<format>:<library>`. The reference rows always run.
    filter formats{"formats", {}};
    filter libraries{"libraries", {}};
    bool load = true;
    bool save = true;
    // Adds the `bq-arena-reuse` rows.
    bool diagnostics = false;
    std::optional<int> cpu;
    bool help = false;
};

// The options of a command line without the program name, or a message that names the option
// in error.
std::expected<run_options, std::string> parse_command_line(std::span<std::string const> arguments);

std::string usage();

} // namespace bq::benchmark
