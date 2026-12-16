#pragma once

#include "inputs.hpp"

#include <cstddef>
#include <expected>
#include <iosfwd>
#include <string>
#include <vector>

namespace bq::benchmark {

struct conversion {
    std::size_t files = 0;
    double seconds = 0;
    // "<file>: <message>" for each file that could not be made from its source.
    std::vector<std::string> failures;
};

// Makes every missing file of a measured format (missing_files) from the source of its input,
// one file at a time, through the Document. Progress goes to `err`. A folder that needs a file
// and is not writable is an error, and nothing is made.
std::expected<conversion, std::string> convert(inventory const& found,
                                               std::filesystem::path const& data, std::ostream& err);

} // namespace bq::benchmark
