#pragma once

#include <bq/doc.hpp>
#include <bq/format/json/read.hpp>

#include "support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <expected>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::test {

using documents = boost::mpl::list<bq::doc, pmr_doc>;

template <class Tree>
std::expected<Tree, bq::json::read_error> read(std::string_view text,
                                               bq::json::read_options options = {}) {
    auto direct = bq::json::read<Tree>(text, options);
    auto streamed = bq::json::read<Tree>(input_only(text), options);
    BOOST_TEST((direct == streamed));
    return direct;
}

template <class Tree>
bool reads_as(std::string_view text, Tree const& expected, bq::json::read_options options = {}) {
    auto const result = read<Tree>(text, options);
    return result.has_value() && *result == expected;
}

template <class Tree>
bool fails_at(std::string_view text, bq::json::read_errc errc, std::size_t offset, std::size_t line,
              std::size_t column, bq::json::read_options options = {}) {
    auto const result = read<Tree>(text, options);
    return !result.has_value() &&
           result.error() == bq::json::read_error{{errc, offset}, line, column};
}

inline constexpr auto syntax = bq::json::read_errc::syntax;
inline constexpr auto unexpected_end = bq::json::read_errc::unexpected_end;
inline constexpr auto depth_limit = bq::json::read_errc::depth_limit;
inline constexpr auto entry_limit = bq::json::read_errc::entry_limit;

struct escape_case {
    std::string text;
    std::string escaped;
};

// Puts each byte sequence at offsets 0-8 and at the end of strings whose lengths are around one
// and two 8-byte words, then also at both places at once.
inline std::vector<escape_case>
escape_placements(std::vector<std::pair<std::string, std::string>> const& sequences) {
    std::vector<escape_case> cases;
    for (auto const& [raw, escaped] : sequences) {
        for (std::size_t const size : {7, 8, 9, 15, 16, 17}) {
            auto const last = size - raw.size();
            for (std::size_t offset = 0; offset <= last; ++offset) {
                if (offset > 8 && offset != last) {
                    continue;
                }
                auto const filler = [](std::size_t count) { return std::string(count, 'a'); };
                cases.push_back({filler(offset) + raw + filler(last - offset),
                                 filler(offset) + escaped + filler(last - offset)});
            }
            if (last >= raw.size()) {
                auto const middle = std::string(last - raw.size(), 'a');
                cases.push_back({raw + middle + raw, escaped + middle + escaped});
            }
        }
    }
    return cases;
}

} // namespace bq::test
