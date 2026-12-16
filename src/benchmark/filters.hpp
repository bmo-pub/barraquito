#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bq::benchmark {

// True when `glob` matches all of `name`: '*' is any run of characters, '?' one character.
bool glob_matches(std::string_view glob, std::string_view name);

// The globs of one filter option, such as --formats. No globs match every name.
struct filter {
    // The option name without "--".
    std::string option;
    std::vector<std::string> globs;

    bool matches(std::string_view name) const;
    // A message that names the option and the first glob that matches none of `names`.
    std::optional<std::string> unmatched(std::span<std::string const> names) const;
};

// The comma-separated globs of `text`.
filter parse_filter(std::string option, std::string_view text);

// A row named `<format>:<library>` is selected when both filters match their part. A library
// glob also matches a library with a thread suffix `/N` without that suffix: `bq` matches `bq/8`.
bool row_selected(std::string_view row_name, filter const& formats, filter const& libraries);

} // namespace bq::benchmark
