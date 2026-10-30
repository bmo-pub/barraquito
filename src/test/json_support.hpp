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
#include <string_view>

namespace bq::test {

using documents = boost::mpl::list<bq::doc, pmr_doc>;

struct input_only_end {
    char const* end;
};

class input_only_iterator {
public:
    using value_type = char;
    using difference_type = std::ptrdiff_t;

    input_only_iterator() = default;
    explicit input_only_iterator(char const* at) : at_(at) {}

    char operator*() const { return *at_; }

    input_only_iterator& operator++() {
        ++at_;
        return *this;
    }

    void operator++(int) { ++at_; }

    friend bool operator==(input_only_iterator const& it, input_only_end end) {
        return it.at_ == end.end;
    }

private:
    char const* at_ = nullptr;
};

static_assert(std::input_iterator<input_only_iterator>);
static_assert(!std::forward_iterator<input_only_iterator>);

inline auto input_only(std::string_view text) {
    return std::ranges::subrange(input_only_iterator(text.data()),
                                 input_only_end{text.data() + text.size()});
}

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
           result.error() == bq::json::read_error{errc, offset, line, column};
}

inline constexpr auto syntax = bq::json::read_errc::syntax;
inline constexpr auto unexpected_end = bq::json::read_errc::unexpected_end;
inline constexpr auto depth_limit = bq::json::read_errc::depth_limit;
inline constexpr auto entry_limit = bq::json::read_errc::entry_limit;

} // namespace bq::test
