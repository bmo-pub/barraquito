#include <bq/doc.hpp>
#include <bq/format/detail/builder.hpp>
#include <bq/format/detail/events.hpp>
#include <bq/format/detail/interop_builder.hpp>
#include <bq/make_tree.hpp>

#include "json_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstddef>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::detail::object_format::node_kind;
using bq::detail::object_format::token_kind;
using bq::test::documents;
using call_log = std::vector<std::string>;

std::span<std::byte const> bytes_of(std::string_view text) {
    return std::as_bytes(std::span(text));
}

template <class Tree>
std::string keys_of(Tree const& tree) {
    std::string keys;
    bool first = true;
    for (auto const& [key, child] : tree.children()) {
        keys += first ? "" : ",";
        keys += key;
        first = false;
    }
    return keys;
}

template <class Tree>
std::string_view payload_of(Tree const& tree) {
    return bq::detail::object_format::payload_text(tree.payload());
}

// Merges by appending the set-aside Entries, or fails. Each tag is a letter.
struct test_policy {
    using set_aside_tag = char;
    using entry = bq::detail::object_format::set_aside_entry<set_aside_tag>;

    call_log* calls;
    bool merges = true;

    template <class Tree>
    bool end_mapping(Tree& mapping, Tree& set_aside, std::span<entry const> entries,
                     bool marker_seen) {
        std::string at;
        for (auto const& [position, tag] : entries) {
            at += std::format("@{}{}", position, tag);
        }
        calls->push_back(std::format("end_mapping [{}] aside [{}]{} marker {}", keys_of(mapping),
                                     keys_of(set_aside), at, marker_seen));
        for (auto const& [key, value] : set_aside.children()) {
            mapping.children().emplace_back(std::string_view(key)).second = value;
        }
        return merges;
    }
};

template <class Tree>
using test_builder = bq::detail::object_format::builder<Tree, test_policy>;

template <class Tree>
bool member(test_builder<Tree>& builder, std::string_view name, std::string_view value) {
    return builder.member_name(name) && builder.scalar(token_kind::string, value);
}

template <class Tree>
bool set_aside(test_builder<Tree>& builder, std::string_view name, std::string_view value,
               char tag) {
    if (!builder.set_aside_member(name) || !builder.scalar(token_kind::string, value)) {
        return false;
    }
    builder.set_aside_tag(tag);
    return true;
}

} // namespace

BOOST_AUTO_TEST_SUITE(format_builder)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_name_is_a_key_stored_as_its_bytes, Tree, documents) {
    bq::detail::object_format::builder<Tree> builder(Tree(), 0);
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(builder.binary_name(bytes_of("\x00\xFF"sv)));
    BOOST_TEST(builder.scalar(token_kind::string, "v"));
    BOOST_TEST(builder.binary_name(bytes_of("$$x"sv)));
    BOOST_TEST(builder.scalar(token_kind::string, "w"));
    BOOST_TEST(builder.end_mapping());
    BOOST_TEST((std::move(builder).result() ==
                bq::make_tree<Tree>({{"\x00\xFF"sv, "v"}, {"$$x"sv, "w"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_name_counts_as_an_entry, Tree, documents) {
    bq::detail::object_format::builder<Tree> builder(Tree(), 1);
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(!builder.binary_name(bytes_of("\xFF"sv)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_interop_binary_name_is_a_key_stored_as_its_escaped_bytes, Tree,
                              documents) {
    bq::detail::object_format::interop_builder<Tree> builder(Tree(), 0);
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(builder.binary_name(bytes_of("\x00\xFF"sv)));
    BOOST_TEST(builder.scalar(token_kind::string, "v"));
    BOOST_TEST(builder.binary_name(bytes_of("$bq:\xFF"sv)));
    BOOST_TEST(builder.scalar(token_kind::string, "w"));
    BOOST_TEST(builder.end_mapping());
    BOOST_TEST((std::move(builder).result() ==
                bq::make_tree<Tree>({{"\x00\xFF"sv, "v"}, {"$$bq:\xFF"sv, "w"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(member_names_are_unescaped_and_binary_key_markers_decoded, Tree,
                              documents) {
    bq::detail::object_format::builder<Tree> builder(Tree(), 0);
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(builder.member_name("$$x"));
    BOOST_TEST(builder.scalar(token_kind::string, "1"));
    BOOST_TEST(builder.member_name("$b64:AAE"));
    BOOST_TEST(builder.scalar(token_kind::string, "2"));
    BOOST_TEST(builder.binary_name(bytes_of("\xFF"sv)));
    BOOST_TEST(builder.scalar(token_kind::string, "3"));
    BOOST_TEST(builder.end_mapping());
    BOOST_TEST((std::move(builder).result() ==
                bq::make_tree<Tree>({{"$x", "1"}, {"\x00\x01"sv, "2"}, {"\xFF"sv, "3"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(each_call_that_finishes_a_value_returns_its_tree_after_fitting, Tree,
                              documents) {
    bq::detail::object_format::builder<Tree> builder(Tree(), 0);
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(builder.member_name("a"));
    BOOST_TEST(builder.begin_sequence());
    auto const* const x = builder.scalar(token_kind::string, "x");
    BOOST_TEST_REQUIRE(x);
    BOOST_TEST(payload_of(*x) == "x");
    auto const* const y = builder.bytes(bytes_of("y"));
    BOOST_TEST_REQUIRE(y);
    BOOST_TEST(payload_of(*y) == "y");
    auto const* const z = builder.bytes(1, [](std::span<std::byte> out) { out[0] = std::byte{'z'}; });
    BOOST_TEST_REQUIRE(z);
    BOOST_TEST(payload_of(*z) == "z");
    auto const* const sequence = builder.end_sequence();
    BOOST_TEST_REQUIRE(sequence);
    BOOST_TEST(keys_of(*sequence) == ",,");
    BOOST_TEST(builder.member_name("b"));
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(builder.member_name("$"));
    BOOST_TEST(builder.scalar(token_kind::string, "p"));
    auto const* const fitted = builder.end_mapping();
    BOOST_TEST_REQUIRE(fitted);
    BOOST_TEST(payload_of(*fitted) == "p");
    BOOST_TEST(fitted->children().empty());
    auto const* const root = builder.end_mapping();
    BOOST_TEST_REQUIRE(root);
    BOOST_TEST(keys_of(*root) == "a,b");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_call_that_reaches_the_entry_limit_returns_no_tree, Tree,
                              documents) {
    bq::detail::object_format::builder<Tree> builder(Tree(), 2);
    BOOST_TEST(builder.begin_sequence());
    BOOST_TEST(builder.scalar(token_kind::string, "x"));
    BOOST_TEST(builder.scalar(token_kind::string, "y") == nullptr);
    BOOST_TEST(builder.bytes(bytes_of("y")) == nullptr);
    BOOST_TEST(builder.inject(Tree(), node_kind::scalar) == nullptr);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_set_aside_member_counts_no_entry, Tree, documents) {
    call_log calls;
    test_builder<Tree> builder(Tree(), 2, test_policy{&calls});
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(set_aside(builder, "<<", "m", 'a'));
    BOOST_TEST(set_aside(builder, "<<", "n", 'b'));
    BOOST_TEST(member(builder, "k", "v"));
    BOOST_TEST(builder.end_mapping());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(set_aside_entries_go_to_the_policy_at_the_end_of_the_mapping, Tree,
                              documents) {
    call_log calls;
    test_builder<Tree> builder(Tree(), 0, test_policy{&calls});
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(member(builder, "a", "1"));
    BOOST_TEST(builder.set_aside_member("<<"));
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(member(builder, "$", "q"));
    BOOST_TEST(builder.end_mapping());
    builder.set_aside_tag('m');
    BOOST_TEST(member(builder, "b", "2"));
    auto const* const merged = builder.end_mapping();
    BOOST_TEST(calls == (call_log{"end_mapping [a,b] aside [<<]@1m marker false"}));
    BOOST_TEST_REQUIRE(merged);
    BOOST_TEST(keys_of(*merged) == "a,b,<<");
    BOOST_TEST((std::move(builder).result() ==
                bq::make_tree<Tree>({{"a", "1"}, {"b", "2"}, {"<<", "q"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(with_set_aside_entries_markers_are_not_fitted_and_the_policy_decides,
                              Tree, documents) {
    call_log calls;
    test_builder<Tree> merging(Tree(), 0, test_policy{&calls});
    BOOST_TEST(merging.begin_mapping());
    BOOST_TEST(member(merging, "$", "p"));
    BOOST_TEST(set_aside(merging, "<<", "m", 'x'));
    BOOST_TEST(merging.end_mapping());
    BOOST_TEST(calls == (call_log{"end_mapping [$] aside [<<]@1x marker true"}));
    BOOST_TEST((std::move(merging).result() == bq::make_tree<Tree>({{"$", "p"}, {"<<", "m"}})));

    test_builder<Tree> failing(Tree(), 0, test_policy{&calls, false});
    BOOST_TEST(failing.begin_mapping());
    BOOST_TEST(set_aside(failing, "<<", "m", 'x'));
    BOOST_TEST(failing.end_mapping() == nullptr);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(each_set_aside_entry_has_its_position_and_tag_in_its_own_mapping,
                              Tree, documents) {
    call_log calls;
    test_builder<Tree> builder(Tree(), 0, test_policy{&calls});
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(set_aside(builder, "<<", "m", 'a'));
    BOOST_TEST(member(builder, "a", "1"));
    BOOST_TEST(builder.set_aside_member("<<"));
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(set_aside(builder, "<<", "n", 'c'));
    BOOST_TEST(member(builder, "k", "v"));
    BOOST_TEST(set_aside(builder, "<<", "o", 'd'));
    BOOST_TEST(builder.end_mapping());
    builder.set_aside_tag('b');
    BOOST_TEST(member(builder, "b", "2"));
    BOOST_TEST(set_aside(builder, "<<", "p", 'e'));
    BOOST_TEST(builder.end_mapping());
    BOOST_TEST(calls == (call_log{
                            "end_mapping [k] aside [<<,<<]@0c@1d marker false",
                            "end_mapping [a,b] aside [<<,<<,<<]@0a@1b@2e marker false",
                        }));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_marker_key_counts_as_a_marker_beside_set_aside_entries, Tree,
                              documents) {
    call_log calls;
    test_builder<Tree> builder(Tree(), 0, test_policy{&calls});
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(set_aside(builder, "<<", "m", 'x'));
    BOOST_TEST(member(builder, "$b64:aGk", "v"));
    BOOST_TEST(builder.end_mapping());
    BOOST_TEST(calls == (call_log{"end_mapping [hi] aside [<<]@0x marker true"}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(set_aside_entries_do_not_disturb_marker_fitting_around_them, Tree,
                              documents) {
    call_log calls;
    test_builder<Tree> builder(Tree(), 0, test_policy{&calls});
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(member(builder, "$key", "k"));
    BOOST_TEST(builder.member_name("$items"));
    BOOST_TEST(builder.begin_sequence());
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(set_aside(builder, "<<", "m", 'x'));
    BOOST_TEST(member(builder, "a", "1"));
    BOOST_TEST(builder.end_mapping());
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(member(builder, "c", "3"));
    BOOST_TEST(member(builder, "$", "p"));
    BOOST_TEST(builder.end_mapping());
    BOOST_TEST(builder.end_sequence());
    BOOST_TEST(member(builder, "$", "q"));
    BOOST_TEST(builder.end_mapping());
    BOOST_TEST(
        (std::move(builder).result() == bq::make_tree<Tree>({
                                            {bq::self, "q"},
                                            {bq::append("k"sv), {{"a", "1"}, {"<<", "m"}}},
                                            {bq::append("k"sv), {{bq::self, "p"}, {"c", "3"}}},
                                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_injected_value_is_a_copy_that_fits_markers_like_a_built_one, Tree,
                              documents) {
    auto const mapping = bq::make_tree<Tree>({{"k", "v"}});
    auto const leaf = bq::make_tree<Tree>({{bq::self, "p"}});
    bq::detail::object_format::builder<Tree> builder(Tree(), 0);
    BOOST_TEST(builder.begin_mapping());
    BOOST_TEST(builder.member_name("a"));
    auto const* const copy = builder.inject(mapping, node_kind::mapping);
    BOOST_TEST_REQUIRE(copy);
    BOOST_TEST(copy != &mapping);
    BOOST_TEST((*copy == mapping));
    BOOST_TEST(builder.member_name("$"));
    BOOST_TEST(builder.inject(leaf, node_kind::scalar));
    BOOST_TEST(builder.member_name("s"));
    BOOST_TEST(builder.begin_sequence());
    BOOST_TEST(builder.inject(leaf, node_kind::scalar));
    BOOST_TEST(builder.end_sequence());
    BOOST_TEST(builder.end_mapping());
    BOOST_TEST((std::move(builder).result() == bq::make_tree<Tree>({
                                                   {bq::self, "p"},
                                                   {"a", {{"k", "v"}}},
                                                   {"s", {{bq::append(""sv), "p"}}},
                                               })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_injected_value_counts_all_its_entries, Tree, documents) {
    auto const value = bq::make_tree<Tree>({{"k", {{"x", "1"}}}});
    bq::detail::object_format::builder<Tree> fits(Tree(), 4);
    BOOST_TEST(fits.begin_sequence());
    BOOST_TEST(fits.inject(value, node_kind::mapping));
    bq::detail::object_format::builder<Tree> too_many(Tree(), 3);
    BOOST_TEST(too_many.begin_sequence());
    BOOST_TEST(!too_many.inject(value, node_kind::mapping));
}

BOOST_AUTO_TEST_SUITE_END()
