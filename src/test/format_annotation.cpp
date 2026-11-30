#include <bq/doc.hpp>
#include <bq/format/detail/annotation.hpp>
#include <bq/make_tree.hpp>

#include <boost/test/unit_test.hpp>

#include <string_view>

namespace {

using namespace std::string_view_literals;

namespace annotation = bq::format::detail::interop;

} // namespace

BOOST_AUTO_TEST_SUITE(format_annotation)

BOOST_AUTO_TEST_CASE(a_typed_value_key_has_its_type_to_the_first_closing_parenthesis) {
    using annotation::typed_value;
    BOOST_TEST((annotation::parse_typed_value("$bq:(i8)-1") == typed_value{"i8", "-1"}));
    BOOST_TEST((annotation::parse_typed_value("$bq:(f64)") == typed_value{"f64", ""}));
    BOOST_TEST((annotation::parse_typed_value("$bq:(a)b)c") == typed_value{"a", "b)c"}));
    BOOST_TEST((annotation::parse_typed_value("$bq:()x") == typed_value{"", "x"}));
    for (auto const key : {"$bq:("sv, "$bq:(i8"sv, "$$bq:(i8)1"sv, "$bq:t"sv, "(i8)1"sv, ""sv}) {
        BOOST_TEST(!annotation::parse_typed_value(key).has_value(), key);
    }
}

BOOST_AUTO_TEST_CASE(the_attribute_registry_has_t_a_and_x_and_only_x_may_repeat) {
    using annotation::attribute_kind;
    BOOST_TEST((annotation::attribute_of("$bq:t") == attribute_kind::type));
    BOOST_TEST((annotation::attribute_of("$bq:a") == attribute_kind::anchor));
    BOOST_TEST((annotation::attribute_of("$bq:x") == attribute_kind::extension));
    for (auto const key : {"$bq:y"sv, "$bq:tt"sv, "$$bq:t"sv, "$bq:"sv, "t"sv, ""sv}) {
        BOOST_TEST(!annotation::attribute_of(key).has_value(), key);
    }
    BOOST_TEST(annotation::may_repeat(attribute_kind::extension));
    BOOST_TEST(!annotation::may_repeat(attribute_kind::type));
    BOOST_TEST(!annotation::may_repeat(attribute_kind::anchor));
}

BOOST_AUTO_TEST_CASE(an_attribute_lookup_finds_the_first_child_with_the_key) {
    auto const tree = bq::make_tree<bq::doc>({{bq::self, "p"},
                                              {bq::append("$bq:x"sv), "1"},
                                              {bq::append("$bq:x"sv), "2"},
                                              {bq::append("$bq:t"sv), "num"}});
    BOOST_TEST(annotation::attribute(tree, "$bq:x") == "1");
    BOOST_TEST(annotation::attribute(tree, "$bq:t") == "num");
    BOOST_TEST(annotation::attribute(tree, "$bq:a").empty());
}

BOOST_AUTO_TEST_CASE(the_escape_count_is_the_number_of_dollars_before_bq_colon) {
    BOOST_TEST(annotation::reserved_dollars("$bq:") == 1u);
    BOOST_TEST(annotation::reserved_dollars("$bq:[]") == 1u);
    BOOST_TEST(annotation::reserved_dollars("$$bq:t") == 2u);
    BOOST_TEST(annotation::reserved_dollars("$$$$bq:*x") == 4u);
    for (auto const text : {"bq:x"sv, "$bq"sv, "$ bq:x"sv, "$$"sv, "$b64:"sv, "x$bq:"sv, ""sv}) {
        BOOST_TEST(annotation::reserved_dollars(text) == 0u, text);
    }
}

BOOST_AUTO_TEST_CASE(unescape_removes_one_dollar_from_two_or_more) {
    BOOST_TEST(annotation::unescaped("$$bq:t") == "$bq:t");
    BOOST_TEST(annotation::unescaped("$$$bq:x") == "$$bq:x");
    BOOST_TEST(annotation::unescaped("$bq:[]") == "$bq:[]");
    BOOST_TEST(annotation::unescaped("$$x") == "$$x");
}

BOOST_AUTO_TEST_CASE(a_descriptor_qualifier_runs_to_the_last_closing_bracket_of_its_kind) {
    using annotation::descriptor;
    constexpr auto sequence = annotation::node_kind::sequence;
    constexpr auto mapping = annotation::node_kind::mapping;
    BOOST_TEST((annotation::parse_descriptor("$bq:[]") == descriptor{sequence, "", ""}));
    BOOST_TEST((annotation::parse_descriptor("$bq:{}") == descriptor{mapping, "", ""}));
    BOOST_TEST(
        (annotation::parse_descriptor("$bq:[!GetAtt]") == descriptor{sequence, "!GetAtt", ""}));
    BOOST_TEST((annotation::parse_descriptor("$bq:[omap]&s") == descriptor{sequence, "omap", "s"}));
    BOOST_TEST((annotation::parse_descriptor("$bq:{}&base") == descriptor{mapping, "", "base"}));
    BOOST_TEST((annotation::parse_descriptor("$bq:[!<a]b&c>]&s") ==
                descriptor{sequence, "!<a]b&c>", "s"}));
    BOOST_TEST((annotation::parse_descriptor("$bq:{!<a}b>}") == descriptor{mapping, "!<a}b>", ""}));
    BOOST_TEST((annotation::parse_descriptor("$bq:{x]}&a&b") == descriptor{mapping, "x]", "a&b"}));
    BOOST_TEST((annotation::parse_descriptor("$bq:[[]]") == descriptor{sequence, "[]", ""}));
    BOOST_TEST(
        (annotation::parse_descriptor("$bq:[55799,258]") == descriptor{sequence, "55799,258", ""}));
    BOOST_TEST((annotation::parse_descriptor("$bq:{!<tag:example.com,2000:app/foo>}&f") ==
                descriptor{mapping, "!<tag:example.com,2000:app/foo>", "f"}));
    for (auto const text : {"$bq:"sv, "$bq:["sv, "$bq:{]"sv, "$bq:[}"sv, "$bq:[]x"sv, "$bq:[]&"sv,
                            "$bq:x[]"sv, "$$bq:[]"sv, "[]"sv, ""sv, "$bq:*a"sv, "$bq:(t)[]"sv}) {
        BOOST_TEST(!annotation::parse_descriptor(text).has_value(), text);
    }
}

BOOST_AUTO_TEST_CASE(an_alias_names_its_anchor_after_bq_star) {
    BOOST_TEST(annotation::is_alias("$bq:*a"));
    BOOST_TEST(annotation::is_alias("$bq:*"));
    BOOST_TEST(!annotation::is_alias("$$bq:*a"));
    BOOST_TEST(annotation::alias_name("$bq:*base") == "base");
    BOOST_TEST(annotation::alias_name("$bq:*").empty());
    BOOST_TEST(annotation::alias_name("$bq:a").empty());
}

BOOST_AUTO_TEST_CASE(an_anchor_name_has_no_space_control_bom_or_flow_indicator) {
    for (auto const name : {"a"sv, "base-1"sv, "&x"sv, "caf\xC3\xA9"sv, "*"sv}) {
        BOOST_TEST(annotation::is_anchor_name(name), name);
    }
    for (auto const name : {""sv, "a b"sv, "a\tb"sv, "a,b"sv, "[a"sv, "a}"sv, "\x7F"sv,
                            "\xC2\x85"sv, "\xEF\xBB\xBF"sv, "\xFF"sv}) {
        BOOST_TEST(!annotation::is_anchor_name(name), name);
    }
}

BOOST_AUTO_TEST_SUITE_END()
