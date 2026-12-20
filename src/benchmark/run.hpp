#pragma once

#include <filesystem>
#include <iosfwd>
#include <span>
#include <string>

namespace bq::benchmark {

// The whole program: `program` is the path of the binary, `built_in_data` the benchmark data
// folders of the build. The result goes to a file, or to `out` with --out=-; progress and errors
// go to `err`.
int run_benchmark(std::span<std::string const> arguments, std::filesystem::path const& program,
                  std::span<std::filesystem::path const> built_in_data, std::ostream& out,
                  std::ostream& err);

} // namespace bq::benchmark
