#include <bq/detail/sink.hpp>
#include <bq/doc.hpp>
#include <bq/format/json.hpp>
#include <bq/make_tree.hpp>
#include <bq/ordered_multimap.hpp>
#include <bq/tree.hpp>

#include "json_support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <iterator>
#include <map>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;

template <class Tree>
std::string written(Tree const& tree, bq::format::json::write_options options = {}) {
    std::string text;
    auto const result = bq::json.write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), options);
    BOOST_TEST(result.has_value());
    return text;
}

std::string repeated(std::string_view text, std::size_t count) {
    std::string result;
    for (std::size_t i = 0; i < count; ++i) {
        result += text;
    }
    return result;
}

std::string const base64_of_16385_a = repeated("YWFh", 5461) + "YWE";

struct bounded_end {
    char* end = nullptr;

    friend bool operator==(char* it, bounded_end bound) { return it == bound.end; }
};

static_assert(std::sentinel_for<bounded_end, char*>);
static_assert(!std::sized_sentinel_for<bounded_end, char*>);

template <class Tree, class MakeSink>
void fills_every_capacity_like_the_full_text(Tree const& tree, std::string const& expected,
                                             bq::format::json::write_options options,
                                             MakeSink make_sink) {
    for (std::size_t capacity = 0; capacity <= expected.size(); ++capacity) {
        std::string buffer(expected.size() + 1, '.');
        auto const result = bq::json.write(tree, make_sink(buffer.data(), capacity), options);
        auto const fits = capacity == expected.size();
        BOOST_TEST(result.has_value() == fits, "capacity " << capacity);
        if (!fits) {
            BOOST_TEST((result.error() ==
                        bq::format::json::write_error{
                            {bq::format::json::write_errc::sink_full, capacity}}),
                       "capacity " << capacity);
        }
        BOOST_TEST(buffer ==
                       expected.substr(0, capacity) + std::string(buffer.size() - capacity, '.'),
                   "capacity " << capacity);
    }
}

struct push_back_only {
    using value_type = char;

    std::string text;

    void push_back(char c) { text.push_back(c); }
    auto begin() const { return text.begin(); }
    auto end() const { return text.end(); }
};

static_assert(bq::detail::buffered_back_inserter<std::back_insert_iterator<std::string>,
                                                 std::unreachable_sentinel_t>);
static_assert(bq::detail::buffered_back_inserter<std::back_insert_iterator<std::vector<char>>,
                                                 std::unreachable_sentinel_t>);
static_assert(!bq::detail::buffered_back_inserter<std::back_insert_iterator<push_back_only>,
                                                  std::unreachable_sentinel_t>);
static_assert(!bq::detail::buffered_back_inserter<std::back_insert_iterator<std::string>,
                                                  std::back_insert_iterator<std::string>>);

template <class Tree, class Container>
std::string appended_to(Tree const& tree, Container container,
                        bq::format::json::write_options options = {}) {
    auto const end = bq::json.write(
        tree, std::ranges::subrange(std::back_inserter(container), std::unreachable_sentinel),
        options);
    BOOST_TEST(end.has_value());
    return std::string(container.begin(), container.end());
}

template <class Tree>
void writes_the_same_into_every_sink(Tree const& tree, std::string const& expected,
                                     bq::format::json::write_options options) {
    BOOST_TEST(appended_to(tree, std::string(), options) == expected);
    BOOST_TEST(appended_to(tree, std::vector<char>(), options) == expected);
    BOOST_TEST(appended_to(tree, push_back_only(), options) == expected);

    std::string unbounded(expected.size(), '.');
    auto const end = bq::json.write(
        tree, std::ranges::subrange(unbounded.data(), std::unreachable_sentinel), options);
    BOOST_TEST_REQUIRE(end.has_value());
    BOOST_TEST((*end == unbounded.data() + unbounded.size()));
    BOOST_TEST(unbounded == expected);

    fills_every_capacity_like_the_full_text(
        tree, expected, options,
        [](char* data, std::size_t capacity) { return std::span(data, capacity); });
    fills_every_capacity_like_the_full_text(
        tree, expected, options, [](char* data, std::size_t capacity) {
            return std::ranges::subrange(data, bounded_end{data + capacity});
        });
}

} // namespace

BOOST_AUTO_TEST_SUITE(json_write)

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_tree_is_an_empty_string, Tree, documents) {
    BOOST_TEST(written(Tree()) == R"("")");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_leaf_is_its_payload_as_a_string, Tree, documents) {
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "barraquito"}})) == R"("barraquito")");
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "42"}})) == R"("42")");
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "true"}})) == R"("true")");
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "null"}})) == R"("null")");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(named_children_are_an_object_in_children_order, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"name", "barraquito"},
        {"server", {{"port", "8080"}, {"host", ""}}},
        {"empty"},
    });
    BOOST_TEST(written(tree) ==
               R"({"name":"barraquito","server":{"port":"8080","host":""},"empty":""})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(children_with_only_empty_keys_are_an_array, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::append(""sv), "a"},
        {bq::append(""sv), {{bq::append(""sv), "b"}, {bq::append(""sv)}}},
        {bq::append(""sv)},
    });
    BOOST_TEST(written(tree) == R"(["a",["b",""],""])");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_keys_beside_a_named_key_are_empty_member_names, Tree,
                              documents) {
    BOOST_TEST(written(bq::make_tree<Tree>({{"", "a"}, {"name", "b"}})) ==
               R"({"":"a","name":"b"})");
    BOOST_TEST(written(bq::make_tree<Tree>({
                   {bq::append(""sv), "a"},
                   {"name", "b"},
                   {bq::append(""sv), "c"},
               })) == R"({"$pairs":[{"":"a"},{"name":"b"},{"":"c"}]})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_beside_children_is_a_dollar_member_written_first, Tree,
                              documents) {
    auto const named = bq::make_tree<Tree>({
        {"port", "8080"},
        {bq::self, "server"},
    });
    BOOST_TEST(written(named) == R"({"$":"server","port":"8080"})");

    auto const listed = bq::make_tree<Tree>({
        {bq::self, "list"},
        {bq::append(""sv), "a"},
    });
    BOOST_TEST(written(listed) == R"({"$":"list","":"a"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_starting_with_dollar_gets_one_more_dollar, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"$x", "1"},
        {"$$a", "2"},
        {"$", "3"},
        {"a$b", "4"},
    });
    BOOST_TEST(written(tree) == R"({"$$x":"1","$$$a":"2","$$":"3","a$b":"4"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(mixed_repeated_keys_are_pairs_in_children_order, Tree, documents) {
    BOOST_TEST(written(bq::make_tree<Tree>({
                   {bq::append("a"sv), "1"},
                   {"b", "2"},
                   {bq::append("a"sv), "3"},
               })) == R"({"$pairs":[{"a":"1"},{"b":"2"},{"a":"3"}]})");
    BOOST_TEST(written(bq::make_tree<Tree>({
                   {bq::self, "p"},
                   {bq::append("$x"sv), "1"},
                   {"\xFE", "2"},
                   {bq::append("$x"sv), "3"},
               })) == R"({"$":"p","$pairs":[{"$$x":"1"},{"$b64:/g":"2"},{"$$x":"3"}]})");
    BOOST_TEST(written(bq::make_tree<Tree>({
                   {bq::append(""sv), "1"},
                   {"a", {{"x", "y"}}},
                   {bq::append(""sv)},
               })) == R"({"$pairs":[{"":"1"},{"a":{"x":"y"}},{"":""}]})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(different_keys_after_many_entries_are_still_an_object, Tree,
                              documents) {
    Tree tree;
    std::string expected = "{";
    for (int i = 0; i < 40; ++i) {
        auto const key = "k" + std::to_string(i);
        tree.children().emplace_back(key);
        expected += (i == 0 ? "\"" : ",\"") + key + "\":\"\"";
    }
    BOOST_TEST(written(tree) == expected + "}");
    tree.children().emplace_back("k7");
    BOOST_TEST(written(tree).starts_with(R"({"$pairs":[{"k0":""},{"k1":""},)"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(strings_use_only_short_escapes_and_raw_utf8, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"say \"hi\"\\", "\b\f\n\r\t/"},
        {"caf\xC3\xA9", "\xE2\x82\xAC \xF0\x9F\x98\x80"},
    });
    BOOST_TEST(written(tree) == "{\"say \\\"hi\\\"\\\\\":\"\\b\\f\\n\\r\\t/\","
                                "\"caf\xC3\xA9\":\"\xE2\x82\xAC \xF0\x9F\x98\x80\"}");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_escape_is_found_at_every_place_of_an_8_byte_word, Tree,
                              documents) {
    auto const cases = bq::test::escape_placements({
        {"\"", "\\\""},
        {"\\", "\\\\"},
        {"\b", "\\b"},
        {"\f", "\\f"},
        {"\n", "\\n"},
        {"\r", "\\r"},
        {"\t", "\\t"},
        {"\xED\x9F\xBF", "\xED\x9F\xBF"},
    });
    for (auto const& [text, escaped] : cases) {
        BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, text}})) == '"' + escaped + '"');
        BOOST_TEST(written(bq::make_tree<Tree>({{text, ""}})) == "{\"" + escaped + "\":\"\"}");
        BOOST_TEST(written(bq::make_tree<Tree>({{'$' + text, ""}})) ==
                   "{\"$$" + escaped + "\":\"\"}");
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_that_is_not_text_is_unpadded_base64_in_a_b64_object, Tree,
                              documents) {
    auto const leaf = [](std::string_view payload) {
        return written(bq::make_tree<Tree>({{bq::self, payload}}));
    };
    BOOST_TEST(leaf("\xFF") == R"({"$b64":"/w"})");
    BOOST_TEST(leaf("\x00\x01\x02"sv) == R"({"$b64":"AAEC"})");
    BOOST_TEST(leaf("a\x01") == R"({"$b64":"YQE"})");
    BOOST_TEST(leaf("\x7F") == R"({"$b64":"fw"})");
    BOOST_TEST(leaf("\xC2\x80") == R"({"$b64":"woA"})");
    BOOST_TEST(leaf("\xC2\x9F") == R"({"$b64":"wp8"})");
    BOOST_TEST(leaf("\xC2\xA0") == "\"\xC2\xA0\"");
    BOOST_TEST(leaf("~") == R"("~")");
    BOOST_TEST(leaf("abc\x7F") == R"({"$b64":"YWJjfw"})");
    BOOST_TEST(leaf("abc\x1F") == R"({"$b64":"YWJjHw"})");
    BOOST_TEST(leaf("abc\xC2\x80") == R"({"$b64":"YWJjwoA"})");
    BOOST_TEST(leaf("abc\xC0\xAF") == R"({"$b64":"YWJjwK8"})");
    BOOST_TEST(leaf("abc\xE2\x82") == R"({"$b64":"YWJj4oI"})");
    BOOST_TEST(leaf("abc\xF5\x80\x80\x80") == R"({"$b64":"YWJj9YCAgA"})");
    BOOST_TEST(leaf("abc\t\xC3\xA9 ~") == "\"abc\\t\xC3\xA9 ~\"");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_of_16384_bytes_is_text_and_of_16385_bytes_is_binary, Tree,
                              documents) {
    auto const text = std::string(16384, 'a');
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, text}})) == '"' + text + '"');
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, text + "a"}})) ==
               R"({"$b64":")" + base64_of_16385_a + R"("})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(zero_runs_and_number_arrays_below_the_limit_are_binary, Tree,
                              documents) {
    auto const leaf = [](std::string_view payload) {
        return written(bq::make_tree<Tree>({{bq::self, payload}}));
    };
    BOOST_TEST(leaf(std::string(3000, '\0')) == R"({"$b64":")" + repeated("AAAA", 1000) + R"("})");

    auto const float32s = repeated("\x00\x00\x80\x3F\x00\x00\x00\x40"sv, 1998);
    BOOST_TEST_REQUIRE(float32s.size() == 15984);
    BOOST_TEST(leaf(float32s) ==
               R"({"$b64":")" + repeated("AACAPwAAAEAAAIA/AAAAQAAAgD8AAABA", 666) + R"("})");

    auto const int32s = repeated("\x01\x00\x00\x00\x02\x00\x00\x00\x03\x00\x00\x00"sv, 1000);
    BOOST_TEST_REQUIRE(int32s.size() == 12000);
    BOOST_TEST(leaf(int32s) ==
               R"({"$b64":")" + repeated("AQAAAAIAAAADAAAAAQAAAAIAAAADAAAA", 500) + R"("})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_payload_beside_children_is_a_b64_object_in_the_dollar_member,
                              Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "\xFF"}, {"a", "1"}});
    BOOST_TEST(written(tree) == R"({"$":{"$b64":"/w"},"a":"1"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_that_is_not_text_is_a_b64_name, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"name", "n"},
        {"\xFF\x41", "x"},
        {"\xFE", "y"},
    });
    BOOST_TEST(written(tree) == R"({"name":"n","$b64:/0E":"x","$b64:/g":"y"})");
    BOOST_TEST(written(bq::make_tree<Tree>({{"\x01", {{"x", "2"}}}, {"\x02"}})) ==
               R"({"$b64:AQ":{"x":"2"},"$b64:Ag":""})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_text_key_of_any_length_is_a_name, Tree, documents) {
    auto const key = std::string(16385, 'a');
    BOOST_TEST(written(bq::make_tree<Tree>({{std::string_view(key), "v"}})) ==
               R"({")" + key + R"(":"v"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_equal_keys_are_items, Tree, documents) {
    BOOST_TEST(
        written(bq::make_tree<Tree>({{bq::append("item"sv), "1"}, {bq::append("item"sv), "2"}})) ==
        R"({"$key":"item","$items":["1","2"]})");
    BOOST_TEST(written(bq::make_tree<Tree>(
                   {{bq::self, "p"}, {bq::append(""sv), "1"}, {bq::append(""sv), "2"}})) ==
               R"({"$":"p","$items":["1","2"]})");
    BOOST_TEST(written(bq::make_tree<Tree>(
                   {{bq::append("\xFF\x41"sv), "1"}, {bq::append("\xFF\x41"sv), "2"}})) ==
               R"({"$key":{"$b64":"/0E"},"$items":["1","2"]})");
    BOOST_TEST(written(bq::make_tree<Tree>(
                   {{"a", {{bq::append("x"sv), "1"}, {bq::append("x"sv), "2"}}}, {"b", "3"}})) ==
               R"({"a":{"$key":"x","$items":["1","2"]},"b":"3"})");
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "p"},
                                            {bq::append("$x"sv), {{"y", "1"}}},
                                            {bq::append("$x"sv)},
                                            {bq::append("$x"sv), "3"}})) ==
               R"({"$":"p","$key":"$x","$items":[{"y":"1"},"","3"]})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_keys_without_a_payload_and_single_keys_keep_their_shape, Tree,
                              documents) {
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::append(""sv), "1"}, {bq::append(""sv), "2"}})) ==
               R"(["1","2"])");
    BOOST_TEST(written(bq::make_tree<Tree>({{"item", "1"}})) == R"({"item":"1"})");
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "p"}, {"", "1"}})) == R"({"$":"p","":"1"})");
}

template <class T>
using unique_children = bq::ordered_map<std::string, T>;

template <class T>
using sorted_children = std::multimap<std::string, T>;

template <template <class> class Children>
using bytes_tree = bq::tree<bq::flexarray<std::byte>, Children>;

template <class Tree>
Tree text_leaf(std::string_view text) {
    Tree tree;
    tree.payload().assign_range(std::as_bytes(std::span(text)));
    return tree;
}

BOOST_AUTO_TEST_CASE(repeated_keys_are_detected_in_any_children_type) {
    using unique_tree = bytes_tree<unique_children>;
    unique_tree unique;
    unique.children().emplace_back("a", text_leaf<unique_tree>("1"));
    unique.children().emplace_back("b", text_leaf<unique_tree>("2"));
    BOOST_TEST(written(unique) == R"({"a":"1","b":"2"})");

    using sorted_tree = bytes_tree<sorted_children>;
    sorted_tree sorted;
    sorted.children().emplace("x", text_leaf<sorted_tree>("1"));
    sorted.children().emplace("x", text_leaf<sorted_tree>("2"));
    BOOST_TEST(written(sorted) == R"({"$key":"x","$items":["1","2"]})");
    sorted.children().emplace("y", text_leaf<sorted_tree>("3"));
    BOOST_TEST(written(sorted) == R"({"$pairs":[{"x":"1"},{"x":"2"},{"y":"3"}]})");
    sorted.children().erase(sorted.children().find("x"));
    BOOST_TEST(written(sorted) == R"({"x":"2","y":"3"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_result_is_the_end_of_the_written_text, Tree, documents) {
    std::array<char, 32> buffer{};
    auto const result =
        bq::json.write(bq::make_tree<Tree>({{"a", "b"}}),
                       std::ranges::subrange(buffer.data(), std::unreachable_sentinel));
    static_assert(std::is_same_v<decltype(result),
                                 std::expected<char*, bq::format::json::write_error> const>);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(std::string_view(buffer.data(), *result) == R"({"a":"b"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_bounded_sink_of_exactly_the_text_size_is_enough, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "b"}});
    std::array<char, 9> buffer{};
    auto const sink = std::span(buffer);
    auto const result = bq::json.write(tree, sink);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST((*result == sink.end()));
    BOOST_TEST(std::string_view(buffer.data(), buffer.size()) == R"({"a":"b"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_character_array_gets_no_terminating_nul, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "b"}});
    char buffer[12] = "...........";
    auto const result = bq::json.write(tree, buffer);
    static_assert(std::is_same_v<decltype(result),
                                 std::expected<char*, bq::format::json::write_error> const>);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST((*result == buffer + 9));
    BOOST_TEST(std::string_view(buffer, sizeof buffer) == "{\"a\":\"b\"}..\0"sv);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_string_is_overwritten_up_to_its_size, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "b"}});
    std::string text(12, '.');
    auto const result = bq::json.write(tree, text);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST((*result == text.begin() + 9));
    BOOST_TEST(text == R"({"a":"b"}...)");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_full_sink_is_reported_with_the_characters_written, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "b\n"}});
    std::string text(8, '.');
    BOOST_TEST((bq::json.write(tree, text) == std::unexpected(bq::format::json::write_error{
                                                  {bq::format::json::write_errc::sink_full, 8}})));
    BOOST_TEST(text == R"({"a":"b\)");

    std::array<char, 4> buffer{'.', '.', '.', '.'};
    BOOST_TEST((bq::json.write(tree, std::span(buffer).first(2)) ==
                std::unexpected(
                    bq::format::json::write_error{{bq::format::json::write_errc::sink_full, 2}})));
    BOOST_TEST(std::string_view(buffer.data(), buffer.size()) == R"({"..)");

    BOOST_TEST((bq::json.write(Tree(), std::span<char>()) ==
                std::unexpected(
                    bq::format::json::write_error{{bq::format::json::write_errc::sink_full, 0}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_payload_can_fill_a_sink, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "\x00\x01\x02"sv}});
    std::string text(12, '.');
    BOOST_TEST((bq::json.write(tree, text) == std::unexpected(bq::format::json::write_error{
                                                  {bq::format::json::write_errc::sink_full, 12}})));
    BOOST_TEST(text == R"({"$b64":"AAE)");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(every_sink_gets_the_same_text_and_the_same_sink_full_offsets, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {"$name", "plain \"quoted\"\\ text\n\t"},
        {"bin", std::string_view(repeated("\xFF\xFE\xFD", 200) + "\xFF")},
        {"tail", "end"},
    });
    auto const base64 = repeated("//79", 200) + "/w";
    writes_the_same_into_every_sink(tree,
                                    R"({"$$name":"plain \"quoted\"\\ text\n\t",)"
                                    R"("bin":{"$b64":")" +
                                        base64 + R"("},"tail":"end"})",
                                    {});
    writes_the_same_into_every_sink(tree,
                                    "{\n"
                                    "  \"$$name\": \"plain \\\"quoted\\\"\\\\ text\\n\\t\",\n"
                                    "  \"bin\": {\n"
                                    "    \"$b64\": \"" +
                                        base64 +
                                        "\"\n"
                                        "  },\n"
                                        "  \"tail\": \"end\"\n"
                                        "}",
                                    {.indent = 2});
}

std::string elements_of_output_size(std::size_t size) {
    constexpr std::size_t quotes_and_comma = 3;
    constexpr std::size_t longest = 200 + quotes_and_comma;
    std::string elements;
    while (size > 0) {
        auto const element = size <= longest                     ? size
                             : size < longest + quotes_and_comma ? longest / 2
                                                                 : longest;
        elements += '"' + std::string(element - quotes_and_comma, 'f') + "\",";
        size -= element;
    }
    return elements;
}

constexpr auto buffer_size = bq::detail::sink_buffer_characters;

template <class Tree>
void writes_long_text_into_every_back_inserter(std::string const& text) {
    auto const tree = bq::json.read<Tree>(text).value();
    BOOST_TEST(appended_to(tree, std::string()) == text);
    BOOST_TEST(appended_to(tree, std::vector<char>()) == text);
    BOOST_TEST(appended_to(tree, push_back_only()) == text);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_full_buffer_inside_a_plain_run_keeps_the_text, Tree, documents) {
    auto const text = "[" + elements_of_output_size(buffer_size - 130) + '"' +
                      std::string(250, 'a') + "\"," + elements_of_output_size(2 * buffer_size) +
                      "\"\"]";
    BOOST_TEST_REQUIRE(text.substr(buffer_size - 1, 2) == "aa");
    writes_long_text_into_every_back_inserter<Tree>(text);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_full_buffer_inside_base64_keeps_the_text, Tree, documents) {
    auto const text = "[" + elements_of_output_size(buffer_size - 408) + R"({"$b64":")" +
                      repeated("//79", 2 * buffer_size / 4) + R"(/w"}])";
    BOOST_TEST_REQUIRE(text.substr(buffer_size - 1, 2) == "/7");
    writes_long_text_into_every_back_inserter<Tree>(text);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_back_inserter_appends_to_the_existing_content, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "b"}});
    std::string text = "kept ";
    auto const end = bq::json.write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel));
    BOOST_TEST(end.has_value());
    BOOST_TEST(text == R"(kept {"a":"b"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_indent_puts_one_member_or_element_per_line, Tree, documents) {
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "x"}}), {.indent = 2}) == R"("x")");
    BOOST_TEST(written(Tree(), {.indent = 2}) == R"("")");
    BOOST_TEST(written(bq::make_tree<Tree>({{"a", "1"}, {"b", "2"}}), {.indent = 2}) ==
               "{\n  \"a\": \"1\",\n  \"b\": \"2\"\n}");
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}}),
                       {.indent = 4}) == "[\n    \"a\",\n    \"b\"\n]");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_indent_grows_with_each_level_of_children, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"server",
         {{"port", "8080"}, {"hosts", {{bq::append(""sv), "a"}, {bq::append(""sv), {{"b", ""}}}}}}},
        {"name", "x"},
    });
    BOOST_TEST(written(tree, {.indent = 2}) == "{\n"
                                               "  \"server\": {\n"
                                               "    \"port\": \"8080\",\n"
                                               "    \"hosts\": [\n"
                                               "      \"a\",\n"
                                               "      {\n"
                                               "        \"b\": \"\"\n"
                                               "      }\n"
                                               "    ]\n"
                                               "  },\n"
                                               "  \"name\": \"x\"\n"
                                               "}");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_indent_applies_to_forms, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::self, "p"},
        {"bin", "\xFF"},
        {"\x01", "v"},
    });
    BOOST_TEST(written(tree, {.indent = 1}) == "{\n"
                                               " \"$\": \"p\",\n"
                                               " \"bin\": {\n"
                                               "  \"$b64\": \"/w\"\n"
                                               " },\n"
                                               " \"$b64:AQ\": \"v\"\n"
                                               "}");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(indented_text_reads_back_identical, Tree, documents) {
    auto const original = bq::make_tree<Tree>({
        {bq::self, "p"},
        {"list", {{bq::append(""sv), "a"}, {bq::append(""sv), "\x00"sv}}},
        {"\xFF", {{"x", "y"}}},
    });
    BOOST_TEST((bq::json.read<Tree>(written(original, {.indent = 3})) == original));
}

BOOST_AUTO_TEST_SUITE_END()
