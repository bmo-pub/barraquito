#pragma once

#include <bq/format/profile.hpp>
#include <bq/format/toml/read.hpp>
#include <bq/format/toml/write.hpp>

#include <boost/test/unit_test.hpp>

#include <expected>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>

namespace bq::test::toml {

template <class Tree, class Profile = bq::format::native_t>
bool reads_as(std::string_view text, Tree const& expected, Profile profile = bq::format::native) {
    auto const result = bq::toml::read<Tree>(text, profile);
    if (!result.has_value()) {
        BOOST_TEST_MESSAGE("read fails: " << result.error().code.message() << " at "
                                          << result.error().offset);
        return false;
    }
    return *result == expected;
}

template <class Tree, class Profile = bq::format::native_t>
std::expected<std::string, bq::toml::write_error> write_text(Tree const& tree,
                                                             Profile profile = bq::format::native) {
    std::string text;
    auto const result = bq::toml::write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), profile);
    if (!result) {
        return std::unexpected(result.error());
    }
    return text;
}

} // namespace bq::test::toml
