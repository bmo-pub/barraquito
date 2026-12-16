#include "filters.hpp"

#include <algorithm>
#include <format>

namespace bq::benchmark {

bool glob_matches(std::string_view glob, std::string_view name) {
    std::size_t g = 0;
    std::size_t n = 0;
    std::size_t star = std::string_view::npos;
    std::size_t star_name = 0;
    while (n < name.size()) {
        if (g < glob.size() && (glob[g] == '?' || glob[g] == name[n])) {
            ++g;
            ++n;
        } else if (g < glob.size() && glob[g] == '*') {
            star = g++;
            star_name = n;
        } else if (star != std::string_view::npos) {
            g = star + 1;
            n = ++star_name;
        } else {
            return false;
        }
    }
    while (g < glob.size() && glob[g] == '*') {
        ++g;
    }
    return g == glob.size();
}

bool filter::matches(std::string_view name) const {
    return globs.empty() ||
           std::ranges::any_of(globs, [&](auto const& glob) { return glob_matches(glob, name); });
}

std::optional<std::string> filter::unmatched(std::span<std::string const> names) const {
    for (auto const& glob : globs) {
        if (std::ranges::none_of(names, [&](auto const& name) { return glob_matches(glob, name); })) {
            return std::format("--{}: '{}' matches nothing", option, glob);
        }
    }
    return std::nullopt;
}

filter parse_filter(std::string option, std::string_view text) {
    filter result{std::move(option), {}};
    std::size_t start = 0;
    while (true) {
        auto const comma = text.find(',', start);
        result.globs.emplace_back(text.substr(start, comma - start));
        if (comma == std::string_view::npos) {
            return result;
        }
        start = comma + 1;
    }
}

namespace {

std::string_view without_thread_suffix(std::string_view library) {
    auto const slash = library.rfind('/');
    if (slash == std::string_view::npos || slash + 1 == library.size() ||
        !std::ranges::all_of(library.substr(slash + 1), [](char c) { return c >= '0' && c <= '9'; })) {
        return library;
    }
    return library.substr(0, slash);
}

} // namespace

bool row_selected(std::string_view row_name, filter const& formats, filter const& libraries) {
    auto const colon = row_name.find(':');
    auto const library =
        colon == std::string_view::npos ? std::string_view() : row_name.substr(colon + 1);
    return formats.matches(row_name.substr(0, colon)) &&
           (libraries.matches(library) || libraries.matches(without_thread_suffix(library)));
}

} // namespace bq::benchmark
