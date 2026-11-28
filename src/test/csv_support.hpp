#pragma once

#include <bq/doc.hpp>
#include <bq/format/csv/read.hpp>
#include <bq/format/csv/write.hpp>

#include "support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <expected>
#include <initializer_list>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace bq::test::csv {

using documents = boost::mpl::list<bq::doc, pmr_doc>;

using row_cells = std::initializer_list<std::string_view>;

template <class Tree>
Tree rows_of(std::initializer_list<row_cells> rows) {
    Tree root;
    for (auto const record : rows) {
        auto& row = root.children().emplace_back(std::string_view()).second;
        for (auto const cell : record) {
            row.children()
                .emplace_back(std::string_view())
                .second.payload()
                .assign_range(std::as_bytes(std::span(cell)));
        }
    }
    return root;
}

using keyed_cell = std::pair<std::string_view, std::string_view>;
using keyed_cells = std::initializer_list<keyed_cell>;

template <class Tree>
Tree keyed_rows(std::initializer_list<keyed_cells> rows) {
    Tree root;
    for (auto const record : rows) {
        auto& row = root.children().emplace_back(std::string_view()).second;
        for (auto const& [key, payload] : record) {
            row.children().emplace_back(key).second.payload().assign_range(
                std::as_bytes(std::span(payload)));
        }
    }
    return root;
}

template <class Tree>
bool reads_as(std::string_view text, Tree const& expected, bq::csv::read_options options) {
    auto const result = bq::csv::read<Tree>(text, options);
    if (!result.has_value()) {
        BOOST_TEST_MESSAGE("read fails: " << result.error().code.message() << " at "
                                          << result.error().offset);
        return false;
    }
    return *result == expected;
}

template <class Tree>
bool fails_at(std::string_view text, bq::csv::read_errc errc, std::size_t offset, std::size_t line,
              std::size_t column, bq::csv::read_options options) {
    auto const result = bq::csv::read<Tree>(text, options);
    if (result.has_value()) {
        BOOST_TEST_MESSAGE("read succeeds");
        return false;
    }
    auto const& error = result.error();
    BOOST_TEST_MESSAGE("error " << error.code.message() << " at " << error.offset << " "
                                << error.line << ":" << error.column);
    return error == bq::csv::read_error{{errc, offset}, line, column};
}

template <class Tree>
std::expected<std::string, bq::csv::write_error> write_text(Tree const& tree,
                                                            bq::csv::write_options options) {
    std::string text;
    auto const result = bq::csv::write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), options);
    if (!result) {
        return std::unexpected(result.error());
    }
    return text;
}

constexpr bq::csv::read_options read_options_for(bq::csv::write_options const& options) noexcept {
    return {.header = options.header, .separator = options.separator};
}

inline constexpr std::array<std::string_view, 4> byte_order_marks = {
    "\xEF\xBB\xBF", "\xFE\xFF", "\xFF\xFE", std::string_view("\0\0\xFE\xFF", 4)};

template <class Tree>
bool round_trips(Tree const& tree, bq::csv::write_options options) {
    auto const text = write_text(tree, options);
    if (!text.has_value()) {
        BOOST_TEST_MESSAGE("write fails: " << text.error().code.message());
        return false;
    }
    auto const result = bq::csv::read<Tree>(*text, read_options_for(options));
    if (!result.has_value() || *result != tree) {
        BOOST_TEST_MESSAGE("read differs from\n" << *text);
        return false;
    }
    return true;
}

template <class Tree>
bool round_trips_with_every_style(Tree const& tree, bq::csv::write_options options) {
    bool all = true;
    for (auto const quoting : {bq::csv::quoting::minimal, bq::csv::quoting::all}) {
        for (auto const line_ending : {bq::csv::line_ending::crlf, bq::csv::line_ending::lf}) {
            for (char const separator : {',', ';', '\t', '\x1F'}) {
                options.quoting = quoting;
                options.line_ending = line_ending;
                options.separator = separator;
                all = round_trips(tree, options) && all;
            }
        }
    }
    return all;
}

} // namespace bq::test::csv
