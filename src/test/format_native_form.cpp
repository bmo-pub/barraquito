#include <bq/doc.hpp>
#include <bq/format/detail/native_form.hpp>
#include <bq/format/detail/text_check.hpp>
#include <bq/make_tree.hpp>

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <string_view>
#include <utility>

namespace {

using namespace std::string_view_literals;

using bq::format::detail::native::element_counts_of;
using bq::format::detail::native::form;
using bq::format::detail::native::key_spelling;
using bq::format::detail::native::native_form;
using bq::format::detail::native::payload_decision;
using bq::format::detail::native::payload_kind;
using bq::format::detail::native::spell_key;

constexpr auto is_text = bq::format::detail::is_text;

} // namespace

BOOST_AUTO_TEST_SUITE(format_native_form)

BOOST_AUTO_TEST_CASE(a_tree_without_children_is_a_payload_value) {
    auto const shape = native_form(bq::make_tree<bq::doc>({{bq::self, "p"}}));
    BOOST_TEST((shape.kind == form::payload));
    BOOST_TEST(!shape.payload_member);
    BOOST_TEST(!shape.key_member);
}

BOOST_AUTO_TEST_CASE(rule_1_empty_keys_and_no_payload_are_a_sequence) {
    auto const one = native_form(bq::make_tree<bq::doc>({{bq::append(""sv), "x"}}));
    BOOST_TEST((one.kind == form::sequence));
    auto const two =
        native_form(bq::make_tree<bq::doc>({{bq::append(""sv), "x"}, {bq::append(""sv), "y"}}));
    BOOST_TEST((two.kind == form::sequence));
    BOOST_TEST(!two.payload_member);
}

BOOST_AUTO_TEST_CASE(rule_2_distinct_keys_are_a_mapping_with_the_payload_first) {
    auto const plain = native_form(bq::make_tree<bq::doc>({{"a", "1"}, {"b", "2"}}));
    BOOST_TEST((plain.kind == form::mapping));
    BOOST_TEST(!plain.payload_member);
    auto const with_payload = native_form(bq::make_tree<bq::doc>({{bq::self, "p"}, {"a", "1"}}));
    BOOST_TEST((with_payload.kind == form::mapping));
    BOOST_TEST(with_payload.payload_member);
    BOOST_TEST(!with_payload.key_member);
}

BOOST_AUTO_TEST_CASE(one_empty_key_beside_a_payload_is_a_mapping) {
    auto const shape =
        native_form(bq::make_tree<bq::doc>({{bq::self, "p"}, {bq::append(""sv), "x"}}));
    BOOST_TEST((shape.kind == form::mapping));
    BOOST_TEST(shape.payload_member);
}

BOOST_AUTO_TEST_CASE(rule_3_two_or_more_equal_keys_are_items_with_key_and_payload) {
    auto const tree = bq::make_tree<bq::doc>(
        {{bq::self, "p"}, {bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}});
    auto const keyed = native_form(tree);
    BOOST_TEST((keyed.kind == form::items));
    BOOST_TEST(keyed.payload_member);
    BOOST_TEST(keyed.key_member);
    BOOST_TEST(keyed.key == "k");
    auto const unkeyed = native_form(bq::make_tree<bq::doc>(
        {{bq::self, "p"}, {bq::append(""sv), "1"}, {bq::append(""sv), "2"}}));
    BOOST_TEST((unkeyed.kind == form::items));
    BOOST_TEST(unkeyed.payload_member);
    BOOST_TEST(!unkeyed.key_member);
}

BOOST_AUTO_TEST_CASE(rule_4_other_repeated_keys_are_pairs) {
    auto const shape = native_form(bq::make_tree<bq::doc>(
        {{bq::self, "p"}, {bq::append("a"sv), "1"}, {"b", "2"}, {bq::append("a"sv), "3"}}));
    BOOST_TEST((shape.kind == form::pairs));
    BOOST_TEST(shape.payload_member);
    BOOST_TEST(!shape.key_member);
}

BOOST_AUTO_TEST_CASE(text_up_to_the_size_limit_is_text_and_longer_text_is_bytes) {
    BOOST_TEST((payload_decision("abcd", is_text, 4) == payload_kind::text));
    BOOST_TEST((payload_decision("abcde", is_text, 4) == payload_kind::bytes));
    BOOST_TEST((payload_decision("abcde", is_text, 5) == payload_kind::text));
}

BOOST_AUTO_TEST_CASE(a_payload_that_fails_the_text_check_is_bytes_and_an_empty_one_is_empty) {
    BOOST_TEST((payload_decision("\xFF"sv, is_text, 256) == payload_kind::bytes));
    BOOST_TEST((payload_decision("", is_text, 0) == payload_kind::empty));
}

BOOST_AUTO_TEST_CASE(a_key_is_text_at_any_size_escaped_when_it_starts_with_dollar) {
    BOOST_TEST((spell_key("abcdefgh", is_text) == key_spelling::text));
    BOOST_TEST((spell_key("a$", is_text) == key_spelling::text));
    BOOST_TEST((spell_key("$x", is_text) == key_spelling::escaped));
    BOOST_TEST((spell_key("$", is_text) == key_spelling::escaped));
    BOOST_TEST((spell_key("", is_text) == key_spelling::text));
}

BOOST_AUTO_TEST_CASE(a_key_that_fails_the_text_check_is_binary) {
    BOOST_TEST((spell_key("\xFF"sv, is_text) == key_spelling::binary));
    BOOST_TEST((spell_key("$\xFF"sv, is_text) == key_spelling::binary));
}

BOOST_AUTO_TEST_CASE(element_counts_follow_each_children_rule) {
    auto const counts = [](bq::doc const& tree) {
        auto const result = element_counts_of(native_form(tree), tree.children().size());
        return std::pair(result.container_count, result.marker_array_count);
    };
    BOOST_TEST((counts(bq::make_tree<bq::doc>({{bq::self, "p"}})) ==
                std::pair<std::size_t, std::size_t>(0, 0)));
    BOOST_TEST(
        (counts(bq::make_tree<bq::doc>({{bq::append(""sv), "x"}, {bq::append(""sv), "y"}})) ==
         std::pair<std::size_t, std::size_t>(2, 0)));
    BOOST_TEST((counts(bq::make_tree<bq::doc>({{"a", "1"}, {"b", "2"}})) ==
                std::pair<std::size_t, std::size_t>(2, 0)));
    BOOST_TEST((counts(bq::make_tree<bq::doc>({{bq::self, "p"}, {"a", "1"}, {"b", "2"}})) ==
                std::pair<std::size_t, std::size_t>(3, 0)));
    BOOST_TEST((counts(bq::make_tree<bq::doc>(
                    {{bq::append(""sv), "1"}, {bq::append(""sv), "2"}, {bq::self, "p"}})) ==
                std::pair<std::size_t, std::size_t>(2, 2)));
    BOOST_TEST(
        (counts(bq::make_tree<bq::doc>(
             {{bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}, {bq::append("k"sv), "3"}})) ==
         std::pair<std::size_t, std::size_t>(2, 3)));
    BOOST_TEST((counts(bq::make_tree<bq::doc>(
                    {{bq::self, "p"}, {bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}})) ==
                std::pair<std::size_t, std::size_t>(3, 2)));
    BOOST_TEST((counts(bq::make_tree<bq::doc>(
                    {{bq::append("a"sv), "1"}, {"b", "2"}, {bq::append("a"sv), "3"}})) ==
                std::pair<std::size_t, std::size_t>(1, 3)));
    BOOST_TEST(
        (counts(bq::make_tree<bq::doc>(
             {{bq::self, "p"}, {bq::append("a"sv), "1"}, {"b", "2"}, {bq::append("a"sv), "3"}})) ==
         std::pair<std::size_t, std::size_t>(2, 3)));
}

BOOST_AUTO_TEST_SUITE_END()
