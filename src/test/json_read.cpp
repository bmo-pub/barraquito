#include <bq/doc.hpp>
#include <bq/format/json/read.hpp>
#include <bq/format/json/write.hpp>
#include <bq/make_tree.hpp>

#include "json_support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <expected>
#include <functional>
#include <iterator>
#include <memory>
#include <memory_resource>
#include <new>
#include <optional>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace std::string_view_literals;
using namespace bq::test;

} // namespace

BOOST_AUTO_TEST_SUITE(json_read)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_root_string_is_the_root_payload, Tree, documents) {
    BOOST_TEST(reads_as(R"("barraquito")", bq::make_tree<Tree>({{bq::self, "barraquito"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(object_members_are_entries_in_input_order_with_duplicates, Tree,
                              documents) {
    auto const expected = bq::make_tree<Tree>({
        {bq::append("item"sv), "1"},
        {"server", {{"port", "8080"}}},
        {bq::append("item"sv), "2"},
    });
    BOOST_TEST(reads_as(R"({"item":"1","server":{"port":"8080"},"item":"2"})", expected));
    BOOST_TEST(reads_as(" {\n\t\"item\" : \"1\" ,\r\n \"server\":{ \"port\":\"8080\" }, "
                        "\"item\":\"2\" } ",
                        expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(array_elements_are_entries_with_empty_keys_in_order, Tree,
                              documents) {
    auto const expected = bq::make_tree<Tree>({
        {bq::append(""sv), "a"},
        {bq::append(""sv), {{bq::append(""sv), "b"}, {bq::append(""sv), "c"}}},
        {bq::append(""sv), {{"k", "v"}}},
    });
    BOOST_TEST(reads_as(R"(["a",["b","c"],{"k":"v"}])", expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(numbers_and_booleans_are_stored_exactly_as_written, Tree, documents) {
    auto const expected = bq::make_tree<Tree>({
        {bq::append(""sv), "0"},
        {bq::append(""sv), "-12"},
        {bq::append(""sv), "1.0"},
        {bq::append(""sv), "-0.5e+10"},
        {bq::append(""sv), "3E-2"},
        {bq::append(""sv), "true"},
        {bq::append(""sv), "false"},
    });
    BOOST_TEST(reads_as("[0,-12,1.0,-0.5e+10,3E-2,true,false]", expected));
    BOOST_TEST(reads_as("42", bq::make_tree<Tree>({{bq::self, "42"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(null_empty_string_object_and_array_are_an_empty_entry, Tree,
                              documents) {
    for (auto const text : {"null"sv, R"("")"sv, "{}"sv, "[]"sv}) {
        BOOST_TEST(reads_as(text, Tree()));
    }
    auto const expected = bq::make_tree<Tree>({{"a"}, {"b"}, {"c"}, {"d"}});
    BOOST_TEST(reads_as(R"({"a":null,"b":"","c":{},"d":[]})", expected));
    BOOST_TEST(reads_as(R"("null")", bq::make_tree<Tree>({{bq::self, "null"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_name_starting_with_two_dollars_loses_one, Tree, documents) {
    auto const expected = bq::make_tree<Tree>({
        {"$x", "1"},
        {"$$a", "2"},
        {"$", "3"},
        {"a$b", "4"},
        {"$schema", "5"},
    });
    BOOST_TEST(reads_as(R"({"$$x":"1","$$$a":"2","$$":"3","a$b":"4","$schema":"5"})", expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_single_dollar_member_is_the_payload_anywhere_among_members, Tree,
                              documents) {
    auto const expected = bq::make_tree<Tree>({
        {bq::self, "server"},
        {"host", "a"},
        {"port", "1"},
    });
    BOOST_TEST(reads_as(R"({"$":"server","host":"a","port":"1"})", expected));
    BOOST_TEST(reads_as(R"({"host":"a","$":"server","port":"1"})", expected));
    BOOST_TEST(reads_as(R"({"host":"a","port":"1","$":"server"})", expected));
    BOOST_TEST(reads_as(R"({"$":"leaf"})", bq::make_tree<Tree>({{bq::self, "leaf"}})));
    BOOST_TEST(reads_as(
        R"([{"$":"x","":"a"}])",
        bq::make_tree<Tree>({{bq::append(""sv), {{bq::self, "x"}, {bq::append(""sv), "a"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_dollar_member_that_does_not_fit_is_a_key, Tree, documents) {
    BOOST_TEST(reads_as(R"({"$":"a","$":"b"})",
                        bq::make_tree<Tree>({{bq::append("$"sv), "a"}, {bq::append("$"sv), "b"}})));
    BOOST_TEST(reads_as(R"({"$":{"k":"v"},"a":"1"})",
                        bq::make_tree<Tree>({{"$", {{"k", "v"}}}, {"a", "1"}})));
    BOOST_TEST(reads_as(R"({"$":{}})", bq::make_tree<Tree>({{"$"}})));
    BOOST_TEST(reads_as(R"({"$":["x"]})", bq::make_tree<Tree>({{"$", {{bq::append(""sv), "x"}}}})));
    BOOST_TEST(
        reads_as(R"({"$$":"a","$":"b"})", bq::make_tree<Tree>({{bq::self, "b"}, {"$", "a"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_b64_object_is_a_binary_payload_value, Tree, documents) {
    auto const binary = bq::make_tree<Tree>({{bq::self, "\x00\x01\xFF"sv}});
    BOOST_TEST(reads_as(R"({"$b64":"AAH/"})", binary));
    BOOST_TEST(reads_as(R"({"$b64":"AAE"})", bq::make_tree<Tree>({{bq::self, "\x00\x01"sv}})));
    BOOST_TEST(reads_as(R"({"$b64":"AAE="})", bq::make_tree<Tree>({{bq::self, "\x00\x01"sv}})));
    BOOST_TEST(reads_as("{\"$b64\":\" AA\\r\\nH/\\t\"}", binary));
    BOOST_TEST(reads_as(R"({"$b64":""})", Tree()));
    BOOST_TEST(reads_as(R"({"a":{"$b64":"/w"}})", bq::make_tree<Tree>({{"a", "\xFF"}})));
    BOOST_TEST(reads_as(R"({"$":{"$b64":"/w"},"a":"1"})",
                        bq::make_tree<Tree>({{bq::self, "\xFF"}, {"a", "1"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_b64_member_that_does_not_fit_is_a_key, Tree, documents) {
    BOOST_TEST(
        reads_as(R"({"$b64":"/w","a":"1"})", bq::make_tree<Tree>({{"$b64", "/w"}, {"a", "1"}})));
    BOOST_TEST(reads_as(
        R"({"$b64":"/w","$b64":"/w"})",
        bq::make_tree<Tree>({{bq::append("$b64"sv), "/w"}, {bq::append("$b64"sv), "/w"}})));
    BOOST_TEST(reads_as(R"({"$b64":42})", bq::make_tree<Tree>({{"$b64", "42"}})));
    BOOST_TEST(reads_as(R"({"$b64":{"$b64":"/w"}})", bq::make_tree<Tree>({{"$b64", "\xFF"}})));
    BOOST_TEST(reads_as(R"({"$b64":"-w"})", bq::make_tree<Tree>({{"$b64", "-w"}})));
    BOOST_TEST(reads_as(R"({"$b64":"_w"})", bq::make_tree<Tree>({{"$b64", "_w"}})));
    BOOST_TEST(reads_as(R"({"$b64":"/x"})", bq::make_tree<Tree>({{"$b64", "/x"}})));
    BOOST_TEST(reads_as(R"({"$b64":"/w=x"})", bq::make_tree<Tree>({{"$b64", "/w=x"}})));
    BOOST_TEST(reads_as(R"({"$$b64":"/w"})", bq::make_tree<Tree>({{"$b64", "/w"}})));
    BOOST_TEST(reads_as(R"({"$":{"$b64":"/w","x":"1"}})",
                        bq::make_tree<Tree>({{"$", {{"$b64", "/w"}, {"x", "1"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_b64_name_is_a_binary_key, Tree, documents) {
    BOOST_TEST(reads_as(R"({"name":"n","$b64:/0E":"x","$b64:/g":"y"})",
                        bq::make_tree<Tree>({{"name", "n"}, {"\xFF\x41", "x"}, {"\xFE", "y"}})));
    BOOST_TEST(reads_as(R"({"$b64:/w==":"1","$b64: /0 E\n":"2"})",
                        bq::make_tree<Tree>({{"\xFF", "1"}, {"\xFF\x41", "2"}})));
    BOOST_TEST(reads_as(R"({"$b64:AQ":{"$b64:Ag":""},"$b64:JA":"$"})",
                        bq::make_tree<Tree>({{"\x01", {{"\x02"}}}, {"$", "$"}})));
    BOOST_TEST(
        reads_as(R"({"$b64:AQ":"1","$b64:AQ":"2"})",
                 bq::make_tree<Tree>({{bq::append("\x01"sv), "1"}, {bq::append("\x01"sv), "2"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_b64_name_that_does_not_fit_is_a_key, Tree, documents) {
    BOOST_TEST(reads_as(R"({"$b64:":"1"})", bq::make_tree<Tree>({{"$b64:", "1"}})));
    BOOST_TEST(reads_as(R"({"$b64:!!":"1"})", bq::make_tree<Tree>({{"$b64:!!", "1"}})));
    BOOST_TEST(reads_as(R"({"$b64:/x":"1"})", bq::make_tree<Tree>({{"$b64:/x", "1"}})));
    BOOST_TEST(reads_as(R"({"$b64:-w":"1"})", bq::make_tree<Tree>({{"$b64:-w", "1"}})));
    BOOST_TEST(reads_as(R"({"$$b64:/w":"1"})", bq::make_tree<Tree>({{"$b64:/w", "1"}})));
    BOOST_TEST(reads_as(R"({"$b64x:/w":"1"})", bq::make_tree<Tree>({{"$b64x:/w", "1"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(items_are_entries_with_the_same_key, Tree, documents) {
    BOOST_TEST(
        reads_as(R"({"$key":"item","$items":["1","2"]})",
                 bq::make_tree<Tree>({{bq::append("item"sv), "1"}, {bq::append("item"sv), "2"}})));
    BOOST_TEST(reads_as(
        R"({"$":"p","$items":["1","2"]})",
        bq::make_tree<Tree>({{bq::self, "p"}, {bq::append(""sv), "1"}, {bq::append(""sv), "2"}})));
    BOOST_TEST(reads_as(
        R"({"$key":{"$b64":"/0E"},"$items":["1","2"]})",
        bq::make_tree<Tree>({{bq::append("\xFF\x41"sv), "1"}, {bq::append("\xFF\x41"sv), "2"}})));
    BOOST_TEST(
        reads_as(R"({"a":{"$key":"x","$items":["1","2"]},"b":"3"})",
                 bq::make_tree<Tree>(
                     {{"a", {{bq::append("x"sv), "1"}, {bq::append("x"sv), "2"}}}, {"b", "3"}})));
    BOOST_TEST(reads_as(R"({"$key":"$x","$items":[{"y":"1"},"","3"]})",
                        bq::make_tree<Tree>({{bq::append("$x"sv), {{"y", "1"}}},
                                             {bq::append("$x"sv)},
                                             {bq::append("$x"sv), "3"}})));
    BOOST_TEST(reads_as(R"({"$key":"k","$items":["1"]})", bq::make_tree<Tree>({{"k", "1"}})));
    BOOST_TEST(reads_as(R"({"$items":[]})", Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(items_members_may_come_in_any_order, Tree, documents) {
    auto const expected =
        bq::make_tree<Tree>({{bq::self, "p"}, {bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}});
    BOOST_TEST(reads_as(R"({"$items":["1","2"],"$key":"k","$":"p"})", expected));
    BOOST_TEST(reads_as(R"({"$key":"k","$":"p","$items":["1","2"]})", expected));
    BOOST_TEST(reads_as(R"({"$items":["1","2"],"$":"p","$key":"k"})", expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(items_that_do_not_fit_are_keys, Tree, documents) {
    BOOST_TEST(reads_as(R"({"$items":"1"})", bq::make_tree<Tree>({{"$items", "1"}})));
    BOOST_TEST(
        reads_as(R"({"$items":{"a":"1"}})", bq::make_tree<Tree>({{"$items", {{"a", "1"}}}})));
    BOOST_TEST(reads_as(R"({"$items":["1"],"x":"2"})",
                        bq::make_tree<Tree>({{"$items", {{bq::append(""sv), "1"}}}, {"x", "2"}})));
    BOOST_TEST(reads_as(R"({"$key":"k"})", bq::make_tree<Tree>({{"$key", "k"}})));
    BOOST_TEST(
        reads_as(R"({"$key":42,"$items":["1"]})",
                 bq::make_tree<Tree>({{"$key", "42"}, {"$items", {{bq::append(""sv), "1"}}}})));
    BOOST_TEST(reads_as(R"({"$key":"k","$key":"l","$items":["1"]})",
                        bq::make_tree<Tree>({{bq::append("$key"sv), "k"},
                                             {bq::append("$key"sv), "l"},
                                             {"$items", {{bq::append(""sv), "1"}}}})));
    BOOST_TEST(
        reads_as(R"({"$items":["1"],"$items":["2"]})",
                 bq::make_tree<Tree>({{bq::append("$items"sv), {{bq::append(""sv), "1"}}},
                                      {bq::append("$items"sv), {{bq::append(""sv), "2"}}}})));
    BOOST_TEST(reads_as(R"({"$":null,"$items":["1"]})",
                        bq::make_tree<Tree>({{"$"}, {"$items", {{bq::append(""sv), "1"}}}})));
    BOOST_TEST(reads_as(R"({"$$items":["1"]})",
                        bq::make_tree<Tree>({{"$items", {{bq::append(""sv), "1"}}}})));
    BOOST_TEST(
        reads_as(R"({"$key":"k","$items":["1"],"$b64":"/w"})",
                 bq::make_tree<Tree>(
                     {{"$key", "k"}, {"$items", {{bq::append(""sv), "1"}}}, {"$b64", "/w"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(pairs_are_entries_in_order, Tree, documents) {
    BOOST_TEST(
        reads_as(R"({"$pairs":[{"a":"1"},{"b":"2"},{"a":"3"}]})", bq::make_tree<Tree>({
                                                                      {bq::append("a"sv), "1"},
                                                                      {"b", "2"},
                                                                      {bq::append("a"sv), "3"},
                                                                  })));
    BOOST_TEST(reads_as(R"({"$pairs":[{"$$x":"1"},{"$b64:/g":"2"},{"$$x":"3"}],"$":"p"})",
                        bq::make_tree<Tree>({
                            {bq::self, "p"},
                            {bq::append("$x"sv), "1"},
                            {"\xFE", "2"},
                            {bq::append("$x"sv), "3"},
                        })));
    BOOST_TEST(reads_as(R"({"$pairs":[{"":"1"},{"a":{"$pairs":[{"x":"y"}]}},{"":null}]})",
                        bq::make_tree<Tree>({
                            {bq::append(""sv), "1"},
                            {"a", {{"x", "y"}}},
                            {bq::append(""sv)},
                        })));
    BOOST_TEST(reads_as(R"({"$pairs":[{"$key":"k"},{"$b64:":"v"}]})",
                        bq::make_tree<Tree>({{"$key", "k"}, {"$b64:", "v"}})));
    BOOST_TEST(reads_as(R"({"$pairs":[]})", Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(pairs_that_do_not_fit_are_keys, Tree, documents) {
    auto const pair = [](std::string_view key, std::string_view value) {
        return bq::make_tree<Tree>({{key, value}});
    };
    BOOST_TEST(reads_as(R"({"$pairs":"1"})", bq::make_tree<Tree>({{"$pairs", "1"}})));
    BOOST_TEST(
        reads_as(R"({"$pairs":{"a":"1"}})", bq::make_tree<Tree>({{"$pairs", {{"a", "1"}}}})));
    BOOST_TEST(
        reads_as(R"({"$pairs":[{"a":"1"},"2"]})",
                 bq::make_tree<Tree>(
                     {{"$pairs", {{bq::append(""sv), pair("a", "1")}, {bq::append(""sv), "2"}}}})));
    BOOST_TEST(reads_as(
        R"({"$pairs":[{"a":"1","b":"2"}]})",
        bq::make_tree<Tree>({{"$pairs", {{bq::append(""sv), {{"a", "1"}, {"b", "2"}}}}}})));
    BOOST_TEST(
        reads_as(R"({"$pairs":[{}]})", bq::make_tree<Tree>({{"$pairs", {{bq::append(""sv)}}}})));
    BOOST_TEST(reads_as(R"({"$pairs":[{"$":"p"}]})",
                        bq::make_tree<Tree>({{"$pairs", {{bq::append(""sv), "p"}}}})));
    BOOST_TEST(reads_as(R"({"$pairs":[{"$b64":"/w"}]})",
                        bq::make_tree<Tree>({{"$pairs", {{bq::append(""sv), "\xFF"}}}})));
    BOOST_TEST(reads_as(R"({"$pairs":[{"$key":"k","$items":["1"]}]})",
                        bq::make_tree<Tree>({{"$pairs", {{bq::append(""sv), pair("k", "1")}}}})));
    BOOST_TEST(reads_as(
        R"({"$pairs":[{"a":"1"}],"x":"2"})",
        bq::make_tree<Tree>({{"$pairs", {{bq::append(""sv), pair("a", "1")}}}, {"x", "2"}})));
    BOOST_TEST(reads_as(
        R"({"$pairs":[{"a":"1"}],"$key":"k"})",
        bq::make_tree<Tree>({{"$pairs", {{bq::append(""sv), pair("a", "1")}}}, {"$key", "k"}})));
    BOOST_TEST(reads_as(
        R"({"$pairs":[{"a":"1"}],"$pairs":[{"b":"2"}]})",
        bq::make_tree<Tree>({{bq::append("$pairs"sv), {{bq::append(""sv), pair("a", "1")}}},
                             {bq::append("$pairs"sv), {{bq::append(""sv), pair("b", "2")}}}})));
    BOOST_TEST(reads_as(R"({"$$pairs":[{"a":"1"}]})",
                        bq::make_tree<Tree>({{"$pairs", {{bq::append(""sv), pair("a", "1")}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(every_spec_example_writes_and_reads_back, Tree, documents) {
    std::pair<Tree, std::string_view> const examples[] = {
        {bq::make_tree<Tree>({{"a", "1"}, {"b", "2"}}), R"({"a":"1","b":"2"})"},
        {bq::make_tree<Tree>({{bq::append(""sv), "1"}, {bq::append(""sv), "2"}}), R"(["1","2"])"},
        {bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}}), R"({"$":"p","a":"1"})"},
        {bq::make_tree<Tree>({{"name", "n"}, {"\xFF\x41", "x"}, {"\xFE", "y"}}),
         R"({"name":"n","$b64:/0E":"x","$b64:/g":"y"})"},
        {bq::make_tree<Tree>({{bq::append("item"sv), "1"}, {bq::append("item"sv), "2"}}),
         R"({"$key":"item","$items":["1","2"]})"},
        {bq::make_tree<Tree>({{bq::self, "p"}, {bq::append(""sv), "1"}, {bq::append(""sv), "2"}}),
         R"({"$":"p","$items":["1","2"]})"},
        {bq::make_tree<Tree>({{bq::append("\xFF\x41"sv), "1"}, {bq::append("\xFF\x41"sv), "2"}}),
         R"({"$key":{"$b64":"/0E"},"$items":["1","2"]})"},
        {bq::make_tree<Tree>({{bq::append("a"sv), "1"}, {"b", "2"}, {bq::append("a"sv), "3"}}),
         R"({"$pairs":[{"a":"1"},{"b":"2"},{"a":"3"}]})"},
        {bq::make_tree<Tree>({{bq::self, "p"},
                              {bq::append("$x"sv), "1"},
                              {"\xFE", "2"},
                              {bq::append("$x"sv), "3"}}),
         R"({"$":"p","$pairs":[{"$$x":"1"},{"$b64:/g":"2"},{"$$x":"3"}]})"},
        {bq::make_tree<Tree>(
             {{"a", {{bq::append("x"sv), "1"}, {bq::append("x"sv), "2"}}}, {"b", "3"}}),
         R"({"a":{"$key":"x","$items":["1","2"]},"b":"3"})"},
    };
    for (auto const& [tree, text] : examples) {
        std::string written;
        BOOST_TEST_REQUIRE(bq::json::write(tree, std::ranges::subrange(std::back_inserter(written),
                                                                       std::unreachable_sentinel))
                               .has_value());
        BOOST_TEST(written == text);
        BOOST_TEST(reads_as(text, tree));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(env_and_tree_are_ordinary_keys, Tree, documents) {
    BOOST_TEST(reads_as(R"({"$env":{"$key":{"$b64":"/w"},"$tree":"v"}})",
                        bq::make_tree<Tree>({{"$env", {{"$key", "\xFF"}, {"$tree", "v"}}}})));
    BOOST_TEST(
        reads_as(R"({"$env":{"$key":"k"}})", bq::make_tree<Tree>({{"$env", {{"$key", "k"}}}})));
    BOOST_TEST(reads_as(R"({"$key":"k","$tree":"v"})",
                        bq::make_tree<Tree>({{"$key", "k"}, {"$tree", "v"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(strings_store_their_decoded_content, Tree, documents) {
    auto const payload = [](std::string_view text) {
        return bq::make_tree<Tree>({{bq::self, text}});
    };
    BOOST_TEST(reads_as(R"("\"\\\/\b\f\n\r\t")", payload("\"\\/\b\f\n\r\t")));
    BOOST_TEST(reads_as(R"("a\u0041\u00e9\u20AC")", payload("aA\xC3\xA9\xE2\x82\xAC")));
    BOOST_TEST(reads_as(R"("\u0000")", payload("\0"sv)));
    BOOST_TEST(reads_as(R"({"k\u0041y":"v"})", bq::make_tree<Tree>({{"kAy", "v"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(surrogate_pairs_join_and_lone_surrogates_become_wtf8, Tree,
                              documents) {
    auto const payload = [](std::string_view text) {
        return bq::make_tree<Tree>({{bq::self, text}});
    };
    BOOST_TEST(reads_as(R"("\uD83D\uDE00")", payload("\xF0\x9F\x98\x80")));
    BOOST_TEST(reads_as(R"("\uD83D")", payload("\xED\xA0\xBD")));
    BOOST_TEST(reads_as(R"("\uDE00x")", payload("\xED\xB8\x80x")));
    BOOST_TEST(reads_as(R"("\uD83Dx")", payload("\xED\xA0\xBDx")));
    BOOST_TEST(reads_as(R"("\uD83D\n")", payload("\xED\xA0\xBD\n")));
    BOOST_TEST(reads_as(R"("\uD83D\uD83D\uDE00")", payload("\xED\xA0\xBD\xF0\x9F\x98\x80")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(invalid_utf8_is_stored_verbatim, Tree, documents) {
    BOOST_TEST(reads_as("\"\xFF\xC3(\xED\xA0\x80\"",
                        bq::make_tree<Tree>({{bq::self, "\xFF\xC3(\xED\xA0\x80"}})));
    BOOST_TEST(reads_as("{\"\xFE\":\"v\"}", bq::make_tree<Tree>({{"\xFE", "v"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_and_truncated_input_is_an_unexpected_end, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("", unexpected_end, 0, 1, 1));
    BOOST_TEST(fails_at<Tree>(" \n ", unexpected_end, 3, 2, 2));
    BOOST_TEST(fails_at<Tree>(R"({"a":)", unexpected_end, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("[1,\n  tru", unexpected_end, 9, 2, 6));
    BOOST_TEST(fails_at<Tree>(R"("abc)", unexpected_end, 4, 1, 5));
    BOOST_TEST(fails_at<Tree>(R"("\u12)", unexpected_end, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("-", unexpected_end, 1, 1, 2));
    BOOST_TEST(fails_at<Tree>("1e", unexpected_end, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>("1e+", unexpected_end, 3, 1, 4));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_bad_token_is_a_syntax_error_at_its_first_bad_byte, Tree,
                              documents) {
    BOOST_TEST(fails_at<Tree>("[1,\n  x]", syntax, 6, 2, 3));
    BOOST_TEST(fails_at<Tree>("{\r\n x}", syntax, 5, 2, 3));
    BOOST_TEST(fails_at<Tree>("{\r\n -}", syntax, 4, 2, 2));
    BOOST_TEST(fails_at<Tree>(R"({"a" "b"})", syntax, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>(R"({"a":"b",,})", syntax, 9, 1, 10));
    BOOST_TEST(fails_at<Tree>("[1 2]", syntax, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("trUe", syntax, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>(R"("\x")", syntax, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>(R"("\u12G4")", syntax, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("-a", syntax, 1, 1, 2));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(content_after_the_root_is_a_syntax_error, Tree, documents) {
    BOOST_TEST(fails_at<Tree>(R"("a" "b")", syntax, 4, 1, 5));
    BOOST_TEST(fails_at<Tree>("{}\n}", syntax, 3, 2, 1));
    BOOST_TEST(fails_at<Tree>("01", syntax, 1, 1, 2));
    BOOST_TEST(fails_at<Tree>("truex", syntax, 4, 1, 5));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_byte_order_mark_is_white_space, Tree, documents) {
    BOOST_TEST(reads_as("\xEF\xBB\xBF {\"a\":\"b\"}", bq::make_tree<Tree>({{"a", "b"}})));
    BOOST_TEST(fails_at<Tree>("\xEF\xBB\xBF", unexpected_end, 3, 1, 4));
    BOOST_TEST(reads_as("\xEF\xBB\xBF\xEF\xBB\xBF\"a\"", bq::make_tree<Tree>({{bq::self, "a"}})));
    BOOST_TEST(reads_as(" \xEF\xBB\xBF\"a\"", bq::make_tree<Tree>({{bq::self, "a"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(reaching_the_depth_limit_is_an_error, Tree, documents) {
    auto const nested = bq::make_tree<Tree>({{"a", {{"b", "c"}}}});
    BOOST_TEST(reads_as(R"({"a":{"b":"c"}})", nested, {.max_depth = 2}));
    BOOST_TEST(fails_at<Tree>(R"({"a":{"b":"c"}})", depth_limit, 5, 1, 6, {.max_depth = 1}));
    BOOST_TEST(fails_at<Tree>("[\n [\n  [", depth_limit, 7, 3, 3, {.max_depth = 2}));
    BOOST_TEST(reads_as(R"("a")", bq::make_tree<Tree>({{bq::self, "a"}}), {.max_depth = 1}));
    BOOST_TEST(reads_as("{}", Tree(), {.max_depth = 1}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_depth_limit_of_zero_means_no_limit, Tree, documents) {
    std::size_t const depth = 1000;
    auto const text = std::string(depth, '[') + std::string(depth, ']');
    auto const result = read<Tree>(text);
    BOOST_TEST_REQUIRE(result.has_value());
    std::size_t levels = 0;
    for (auto const* entry = &*result; !entry->children().empty();
         entry = &entry->children().begin()->second) {
        ++levels;
    }
    BOOST_TEST(levels == depth - 1);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(reaching_the_entry_limit_is_an_error, Tree, documents) {
    auto const listed = bq::make_tree<Tree>({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}});
    BOOST_TEST(reads_as(R"(["a","b"])", listed, {.max_entries = 3}));
    BOOST_TEST(reads_as(R"(["a","b"])", listed, {.max_entries = 0}));
    BOOST_TEST(fails_at<Tree>(R"(["a","b"])", entry_limit, 5, 1, 6, {.max_entries = 2}));
    BOOST_TEST(
        fails_at<Tree>("{\"a\":\"1\",\n\"b\":\"2\"}", entry_limit, 10, 2, 1, {.max_entries = 2}));
    BOOST_TEST(fails_at<Tree>(R"([["a"]])", entry_limit, 2, 1, 3, {.max_entries = 2}));
    BOOST_TEST(fails_at<Tree>(R"([[]])", entry_limit, 1, 1, 2, {.max_entries = 1}));
    BOOST_TEST(fails_at<Tree>("{\xC2\xA9: '1'}", entry_limit, 1, 1, 2, {.max_entries = 1}));
    BOOST_TEST(reads_as(R"("a")", bq::make_tree<Tree>({{bq::self, "a"}}), {.max_entries = 1}));
    BOOST_TEST(reads_as("{}", Tree(), {.max_entries = 1}));
}

BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_and_reaches_every_entry) {
    auto const text =
        R"({"a key too long for the small string buffer":)"
        R"(["a payload too long for the inline buffer",{"$b64":"AAECAwQFBgcICQoLDA0ODxAR"}],)"
        R"("$b64:/w":{"$":"beside","k":"v"}})"sv;
    bq::test::counting_resource counting;
    std::pmr::monotonic_buffer_resource arena(&counting);
    bq::test::switchable_resource failing(true);
    std::optional<bq::test::pmr_doc> direct;
    std::optional<bq::test::pmr_doc> streamed;
    {
        bq::test::default_resource_scope scope(&failing);
        std::pmr::polymorphic_allocator<> const allocator(&arena);
        direct = bq::json::read<bq::test::pmr_doc>(text, {}, allocator).value();
        streamed = bq::json::read<bq::test::pmr_doc>(input_only(text), allocator).value();
    }
    BOOST_TEST(!counting.allocations.empty());
    for (auto const* result : {&*direct, &*streamed}) {
        BOOST_TEST(result->get_allocator().resource() == &arena);
        auto const& [key, list] = *result->children().begin();
        BOOST_TEST(key.get_allocator().resource() == &arena);
        BOOST_TEST(list.get_allocator().resource() == &arena);
    }
    BOOST_TEST((*direct == bq::make_tree<bq::test::pmr_doc>({
                               {"a key too long for the small string buffer",
                                {{bq::append(""sv), "a payload too long for the inline buffer"},
                                 {bq::append(""sv), "\x00\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0A"
                                                    "\x0B\x0C\x0D\x0E\x0F\x10\x11"sv}}},
                               {"\xFF", {{bq::self, "beside"}, {"k", "v"}}},
                           })));
    BOOST_TEST((*direct == *streamed));
}

BOOST_AUTO_TEST_CASE(allocator_exceptions_pass_through) {
    auto const text = R"({"a key too long for the small string buffer":"v"})"sv;
    bq::test::switchable_resource failing(true);
    std::pmr::polymorphic_allocator<> const allocator(&failing);
    BOOST_CHECK_THROW((void)bq::json::read<bq::test::pmr_doc>(text, {}, allocator), std::bad_alloc);
    BOOST_CHECK_THROW((void)bq::json::read<bq::test::pmr_doc>(input_only(text), {}, allocator),
                      std::bad_alloc);
}

BOOST_AUTO_TEST_CASE(any_tree_with_string_keys_and_byte_payloads_can_be_read_and_written) {
    using tree = bq::assoc_tree<
        std::string,
        bq::flexarray<std::byte, bq::test::sensor_blob, bq::test::misaligned_allocator<std::byte>>,
        std::hash<std::string>, std::equal_to<std::string>, std::allocator<void>, std::vector>;
    auto const text = R"({"$":"p","a":["1",{"$b64":"/w"}],"$$b":"",)"
                      R"("$b64:AQ":"x"})"sv;
    auto const result = read<tree>(text);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(result->children().size() == 3u);
    std::string written;
    BOOST_TEST_REQUIRE(bq::json::write(*result, std::ranges::subrange(std::back_inserter(written),
                                                                      std::unreachable_sentinel))
                           .has_value());
    BOOST_TEST(written == text);
}

BOOST_AUTO_TEST_CASE(a_character_array_loses_only_a_trailing_nul) {
    BOOST_TEST((bq::json::read("{}") == bq::make_doc({})));

    char const inner_nul[] = "{\"a\":\"b\0c\"}";
    BOOST_TEST((bq::json::read(inner_nul) == bq::make_doc({{"a", std::string_view("b\0c", 3)}})));

    char const unterminated[] = {'1', '2'};
    BOOST_TEST((bq::json::read(unterminated) == bq::make_doc({{bq::self, "12"}})));

    char const padded[16] = "{\"a\":\"b\"}\0 x";
    BOOST_TEST(!bq::json::read(padded).has_value());
}

BOOST_AUTO_TEST_CASE(input_can_be_a_string_a_character_array_or_a_stream) {
    auto const expected = bq::make_doc({{"a", "b"}});
    std::string const text = R"({"a":"b"})";
    BOOST_TEST((bq::json::read(text) == expected));
    BOOST_TEST((bq::json::read(std::string(text)) == expected));
    BOOST_TEST((bq::json::read(R"({"a":"b"})") == expected));

    std::istringstream stream(text);
    BOOST_TEST(
        (bq::json::read(std::ranges::subrange(std::istreambuf_iterator<char>(stream),
                                              std::istreambuf_iterator<char>())) == expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_only_documents_survive_a_round_trip, Tree, documents) {
    auto const original = bq::make_tree<Tree>({
        {"name", "barraquito"},
        {"$schema", "$$"},
        {"$", "dollar"},
        {"a$b", {{bq::self, "beside"}, {bq::append(""sv), "x"}, {bq::append(""sv), "y"}}},
        {"list", {{bq::append(""sv), "1"}, {bq::append(""sv), {{bq::append(""sv), "2"}}}}},
        {bq::append("item"sv), "true"},
        {bq::append("item"sv), "null"},
        {bq::append(""sv), "\"quoted\"\\\b\f\n\r\t caf\xC3\xA9"},
        {"empty"},
        {"nested", {{"deeper", bq::make_tree<Tree>({{bq::self, "p"}, {"leaf", ""}})}}},
    });
    std::string text;
    BOOST_TEST_REQUIRE(bq::json::write(original, std::ranges::subrange(std::back_inserter(text),
                                                                       std::unreachable_sentinel))
                           .has_value());
    BOOST_TEST(reads_as(text, original));
    BOOST_TEST(reads_as(R"("")", Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_payloads_and_keys_survive_a_round_trip, Tree, documents) {
    auto const longest_text = std::string(16384, 'a');
    auto const long_text = longest_text + 'a';
    auto const original = bq::make_tree<Tree>({
        {"leaf", "\x00\x01\xFF"sv},
        {"longest", std::string_view(longest_text)},
        {"long", std::string_view(long_text)},
        {"controls", "a\x01\x7F"},
        {"del", "\x7F"},
        {"c1", "a\xC2\x85"},
        {"beside", {{bq::self, "\xFE"}, {bq::append(""sv), "x"}}},
        {"\xFF", {{"x", "2"}, {"\xC0\x80", "\x00"sv}}},
        {std::string_view(long_text), "v"},
        {bq::append("\x01"sv)},
        {bq::append("\x01"sv), {{bq::self, "p"}, {"$env", "e"}}},
        {"$env", {{"$key", "k"}, {"$tree", "t"}}},
        {"$b64:AQ", "named like a binary key"},
        {"same", {{bq::append("\xFE"sv), "1"}, {bq::append("\xFE"sv), {{bq::self, "\xFF"}}}}},
        {"$b64", "/w"},
        {"list", {{bq::append(""sv), "\xFF"}, {bq::append(""sv), {{"\xFF"}}}}},
    });
    std::string text;
    BOOST_TEST_REQUIRE(bq::json::write(original, std::ranges::subrange(std::back_inserter(text),
                                                                       std::unreachable_sentinel))
                           .has_value());
    BOOST_TEST(reads_as(text, original));
}

BOOST_AUTO_TEST_SUITE_END()
