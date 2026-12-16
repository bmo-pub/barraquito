#pragma once

#include "harness.hpp"
#include "inputs.hpp"
#include "run_options.hpp"

#include <bq/doc.hpp>

#include <iterator>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bq::benchmark {

// What the rows of one input share.
struct stem {
    input const& in;
    // The Document read from the source file of the input.
    std::shared_ptr<bq::doc const> document;
    run_options const& options;
};

struct groups {
    group load;
    group save;
};

// The rows of one measured format of `formats` (inputs.hpp) that this build has.
struct measured_format {
    std::string_view name;
    // The Document of a source file in this format; throws on error. Null for the formats that
    // are never sources (`format::source` in inputs.hpp).
    bq::doc (*read)(bytes const& file);
    // The file content of a Document in this format, for the conversion; throws on error.
    bytes (*write)(bq::doc const& document);
    // Adds the rows of this format; called with `name` only when the input has a file of this
    // format.
    void (*add_rows)(std::string_view name, stem const& s, groups& out);
};

std::span<measured_format const> measured_formats();
measured_format const* find_measured_format(std::string_view name);

// The library parts of the row names `<format>:<library>` that this build and `options` give.
std::vector<std::string> library_row_names(run_options const& options);

// The libraries of the rows, with their versions, for the result header.
std::vector<std::string> library_versions();

measured_format bqd_format();
measured_format bqz_format();
measured_format msgpack_format();
measured_format cbor_format();
measured_format bson_format();
measured_format json_format();
measured_format xml_format();
measured_format json_lz4_format();
measured_format msgpack_lz4_format();

// Read options with no depth or entry limit: the default limits are too low for big inputs.
template <class Options>
Options unlimited() {
    Options options;
    options.max_depth = 0;
    options.max_entries = 0;
    return options;
}

// An output range that grows `out`.
template <class Container>
auto sink(Container& out) {
    return std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel);
}

} // namespace bq::benchmark
