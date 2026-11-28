#pragma once

#include <bq/doc.hpp>
#include <bq/format/csv/detail/scanner.hpp>
#include <bq/format/csv/error.hpp>
#include <bq/format/detail/array_text.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>

#include <cassert>
#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace bq::csv {

struct read_options {
    bool header = true;
    char separator = ',';
    std::size_t max_entries = 0;
};

} // namespace bq::csv

namespace bq::detail::csv {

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
    bq::detail::format::entry_limit entries_;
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
    bq::detail::format::entry_limit entries_;
    std::vector<std::string> names_;
    Tree* row_ = nullptr;
    std::size_t column_ = 0;
};

template <class Visitor>
auto scan_into(std::string_view input, char separator, Visitor& visitor)
    -> std::expected<void, bq::csv::read_error> {
    if (auto const failure = scanner(input, separator).scan(visitor)) {
        auto const [line, column] = position_of(input, failure->offset);
        return std::unexpected(bq::csv::read_error{{failure->code, failure->offset}, line, column});
    }
    return {};
}

template <class Tree>
auto read(std::string_view input, bq::csv::read_options const& options, Tree root)
    -> std::expected<Tree, bq::csv::read_error> {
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

template <class I>
concept text_input = std::ranges::contiguous_range<I> && std::ranges::sized_range<I> &&
                     std::same_as<std::ranges::range_value_t<I>, char>;

template <text_input I>
std::string_view text_of(I const& input) noexcept {
    if constexpr (std::is_bounded_array_v<I>) {
        return bq::detail::format::array_text(input);
    } else {
        return {std::ranges::data(input), std::ranges::size(input)};
    }
}

} // namespace bq::detail::csv

namespace bq::csv {

template <class Tree = bq::doc, bq::detail::csv::text_input I>
    requires bq::detail::format::document<Tree>
auto read(I const& input, read_options const& options = {}) -> std::expected<Tree, read_error> {
    return bq::detail::csv::read(bq::detail::csv::text_of(input), options, Tree());
}

template <class Tree = bq::doc, bq::detail::csv::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::csv::read(bq::detail::csv::text_of(input), options, Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::csv::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::csv::read(bq::detail::csv::text_of(input), {}, Tree(allocator));
}

} // namespace bq::csv
