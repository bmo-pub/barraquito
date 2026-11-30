#pragma once

#include <bq/detail/sink.hpp>
#include <bq/format/csv/detail/emitter.hpp>
#include <bq/format/csv/detail/scanner.hpp>
#include <bq/format/csv/error.hpp>
#include <bq/format/csv/options.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>

#include <cassert>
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

template <class Visitor>
auto scan_into(std::string_view input, char separator, Visitor& visitor)
    -> std::expected<void, csv::read_error> {
    if (auto const failure = scanner(input, separator).scan(visitor)) {
        auto const [line, column] = position_of(input, failure->offset);
        return std::unexpected(csv::read_error{{failure->code, failure->offset}, line, column});
    }
    return {};
}

template <class Tree>
auto read(std::string_view input, csv::read_options const& options, Tree root)
    -> std::expected<Tree, csv::read_error> {
    assert(options.separator != '"' && options.separator != '\r' && options.separator != '\n');
    auto const scanned = [&]<class Visitor>(Visitor visitor) {
        return scan_into(input, options.separator, visitor);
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

    template <class Profile, class Tree, class R>
    static auto write(Tree const& tree, R&& out, write_options const& options)
        -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
        assert(options.separator != '"' && options.separator != '\r' && options.separator != '\n');
        auto sink = bq::detail::make_sink(std::ranges::begin(out), std::ranges::end(out));
        detail::emitter emitter(
            sink, {.separator = options.separator,
                   .line_end = options.line_ending == line_ending::crlf ? "\r\n" : "\n",
                   .quote_all = options.quoting == quoting::all,
                   .header = options.header});
        if (!emitter.write(tree)) {
            return std::unexpected(
                write_error{{emitter.error(), sink.written()}, emitter.failed_tree()});
        }
        return std::move(sink).finish();
    }
};

} // namespace bq::format::csv
