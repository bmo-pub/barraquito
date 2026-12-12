#pragma once

#include <bq/format/csv/detail/emitter.hpp>
#include <bq/format/csv/detail/scanner.hpp>
#include <bq/format/csv/error.hpp>
#include <bq/format/csv/options.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>

#include <array>
#include <cstddef>
#include <expected>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::csv::detail {

template <class Tree>
class rows_of_cells {
public:
    rows_of_cells(Tree& root, std::size_t max_entries) noexcept
        : root_(root), entries_(max_entries) {}

    bool record() {
        if (!entries_.count()) {
            return false;
        }
        row_ = &root_.children().emplace_back(std::string_view()).second;
        return true;
    }

    bool field(std::string_view bytes) {
        if (!entries_.count()) {
            return false;
        }
        row_->children()
            .emplace_back(std::string_view())
            .second.payload()
            .assign_range(std::as_bytes(std::span(bytes)));
        return true;
    }

private:
    Tree& root_;
    format::detail::entry_limit entries_;
    Tree* row_ = nullptr;
};

template <class Tree>
class rows_keyed_by_header {
public:
    rows_keyed_by_header(Tree& root, std::size_t max_entries) noexcept
        : root_(root), entries_(max_entries) {}

    bool record() {
        if (names_.empty()) {
            return true;
        }
        if (!entries_.count()) {
            return false;
        }
        row_ = &root_.children().emplace_back(std::string_view()).second;
        column_ = 0;
        return true;
    }

    bool field(std::string_view bytes) {
        if (row_ == nullptr) {
            names_.emplace_back(bytes);
            return true;
        }
        if (!entries_.count()) {
            return false;
        }
        std::string_view const key = column_ < names_.size() ? names_[column_] : std::string_view();
        ++column_;
        row_->children().emplace_back(key).second.payload().assign_range(
            std::as_bytes(std::span(bytes)));
        return true;
    }

private:
    Tree& root_;
    format::detail::entry_limit entries_;
    std::vector<std::string> names_;
    Tree* row_ = nullptr;
    std::size_t column_ = 0;
};

constexpr bool valid_characters(char separator, char quote) noexcept {
    return separator != quote && separator != '\r' && separator != '\n' && quote != '\r' &&
           quote != '\n';
}

template <class Visitor>
auto scan_into(std::string_view input, csv::read_options const& options, Visitor& visitor)
    -> std::expected<void, csv::read_error> {
    if (auto const failure = scanner(input, options.separator, options.quote).scan(visitor)) {
        auto const [line, column] = position_of(input, failure->offset);
        return std::unexpected(csv::read_error{{failure->code, failure->offset}, line, column});
    }
    return {};
}

template <class Tree>
auto read(std::string_view input, csv::read_options const& options, Tree root)
    -> std::expected<Tree, csv::read_error> {
    if (!valid_characters(options.separator, options.quote)) {
        return std::unexpected(csv::read_error{{read_errc::invalid_option, 0}});
    }
    auto const scanned = [&]<class Visitor>(Visitor visitor) {
        return scan_into(input, options, visitor);
    };
    if (auto const result = options.header
                                ? scanned(rows_keyed_by_header<Tree>(root, options.max_entries))
                                : scanned(rows_of_cells<Tree>(root, options.max_entries));
        !result) {
        return std::unexpected(result.error());
    }
    return root;
}

} // namespace bq::format::csv::detail

namespace bq::format::csv {

struct backend {
    static constexpr std::string_view name = "csv";
    static constexpr std::array<std::string_view, 1> extensions{"csv"};
    using read_options = csv::read_options;
    using write_options = csv::write_options;
    using read_error = csv::read_error;
    using write_error = csv::write_error;
    using read_errc = csv::read_errc;
    using write_errc = csv::write_errc;
    using profiles = format::profiles<profile::interop_t>;
    using input = format::text_input;
    using output = format::text_output;

    template <class Profile, class Tree>
    static auto read(std::string_view input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        return detail::read(input, options, std::move(root));
    }

    template <class Profile, class Tree, class Sink>
    static auto write(Tree const& tree, Sink& sink, write_options const& options)
        -> std::expected<void, write_error> {
        if (!detail::valid_characters(options.separator, options.quote)) {
            return std::unexpected(write_error{{write_errc::invalid_option, 0}});
        }
        detail::emitter emitter(
            sink, {.separator = options.separator,
                   .quote = options.quote,
                   .line_end = options.line_ending == line_ending::crlf ? "\r\n" : "\n",
                   .quote_all = options.quoting == quoting::all,
                   .header = options.header,
                   .bom = options.bom});
        if (!emitter.write(tree)) {
            return std::unexpected(
                write_error{{emitter.error(), sink.written()}, emitter.failed_tree()});
        }
        return {};
    }
};

} // namespace bq::format::csv
