#pragma once

#include <bq/doc.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/xml/read.hpp>
#include <bq/format/xml/write.hpp>

#include "support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <iterator>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::test::xml {

using documents = boost::mpl::list<bq::doc, pmr_doc>;

template <class Tree, class Profile = bq::format::native_t>
bool reads_as(std::string_view text, Tree const& expected, bq::xml::read_options options = {},
              Profile profile = bq::format::native) {
    auto const result = bq::xml::read<Tree>(text, profile, options);
    if (!result.has_value()) {
        BOOST_TEST_MESSAGE("read fails: " << result.error().code.message() << " at "
                                          << result.error().offset);
        return false;
    }
    return *result == expected;
}

template <class Tree, class Profile = bq::format::native_t>
bool fails_at(std::string_view text, bq::xml::read_errc errc, std::size_t offset, std::size_t line,
              std::size_t column, bq::xml::read_options options = {},
              Profile profile = bq::format::native) {
    auto const result = bq::xml::read<Tree>(text, profile, options);
    if (result.has_value()) {
        BOOST_TEST_MESSAGE("read succeeds");
        return false;
    }
    auto const& error = result.error();
    BOOST_TEST_MESSAGE("error " << error.code.message() << " at " << error.offset << " "
                                << error.line << ":" << error.column);
    return error == bq::xml::read_error{{errc, offset}, line, column};
}

template <class Tree, class Profile = bq::format::native_t>
std::expected<std::string, bq::xml::write_error> write_text(Tree const& tree,
                                                            bq::xml::write_options options = {},
                                                            Profile profile = bq::format::native) {
    std::string text;
    auto const result = bq::xml::write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), profile,
        options);
    if (!result) {
        return std::unexpected(result.error());
    }
    return text;
}

template <class Tree>
std::optional<std::string> written(Tree const& tree, bq::xml::write_options options) {
    auto text = write_text(tree, options);
    if (!text.has_value()) {
        BOOST_TEST_MESSAGE("write fails: " << text.error().code.message());
        return std::nullopt;
    }
    return std::move(*text);
}

template <class Tree>
bool reads_back(Tree const& tree, std::string_view text) {
    auto const result = bq::xml::read<Tree>(text);
    if (!result.has_value() || *result != tree) {
        BOOST_TEST_MESSAGE("reads back differently from\n" << text);
        return false;
    }
    return true;
}

// Writes `tree`, compares the text with `expected` and reads it back to `tree`.
template <class Tree>
bool writes_and_reads_back(Tree const& tree, std::string_view expected,
                           bq::xml::write_options options = {}) {
    auto const text = written(tree, options);
    if (text && *text != expected) {
        BOOST_TEST_MESSAGE("writes\n" << *text << "\nnot\n" << expected);
        return false;
    }
    return text && reads_back(tree, *text);
}

// `read(write(tree)) == tree` with `options`.
template <class Tree>
bool round_trips(Tree const& tree, bq::xml::write_options options = {}) {
    auto const text = written(tree, options);
    return text && reads_back(tree, *text);
}

// Tree equality, except that the children of each `@` may be in any order (canonical XML sorts
// XML attributes). Children with the same Key keep their order.
template <class Tree>
bool equal_up_to_attribute_order(Tree const& left, Tree const& right, bool attributes = false) {
    if (left.payload() != right.payload() || left.children().size() != right.children().size()) {
        return false;
    }
    using child = std::pair<std::string_view, Tree const*>;
    auto const children_of = [attributes](Tree const& tree) {
        std::vector<child> children;
        children.reserve(tree.children().size());
        for (auto const& [key, value] : tree.children()) {
            children.emplace_back(key, &value);
        }
        if (attributes) {
            std::ranges::stable_sort(children, {}, &child::first);
        }
        return children;
    };
    auto const left_children = children_of(left);
    auto const right_children = children_of(right);
    for (std::size_t at = 0; at < left_children.size(); ++at) {
        auto const& [key, value] = left_children[at];
        if (key != right_children[at].first ||
            !equal_up_to_attribute_order(*value, *right_children[at].second, key == "@")) {
            return false;
        }
    }
    return true;
}

// Sets the reader's chunk size for one scope (spec "Public API": chunks).
class chunk_size_scope {
public:
    explicit chunk_size_scope(std::size_t size) noexcept : previous_(bq::detail::xml::chunk_size) {
        bq::detail::xml::chunk_size = size;
    }

    chunk_size_scope(chunk_size_scope const&) = delete;
    chunk_size_scope& operator=(chunk_size_scope const&) = delete;

    ~chunk_size_scope() { bq::detail::xml::chunk_size = previous_; }

private:
    std::size_t previous_;
};

} // namespace bq::test::xml
