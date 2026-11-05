#include <bq/detail/sink.hpp>
#include <bq/doc.hpp>
#include <bq/format/json/read.hpp>
#include <bq/format/json/write.hpp>
#include <bq/make_tree.hpp>

#include "json_support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <iterator>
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
std::string written(Tree const& tree, bq::json::write_options options = {}) {
    std::string text;
    auto const result = bq::json::write(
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

std::string const base64_of_257_a = repeated("YWFh", 85) + "YWE";

struct bounded_end {
    char* end = nullptr;

    friend bool operator==(char* it, bounded_end bound) { return it == bound.end; }
};

static_assert(std::sentinel_for<bounded_end, char*>);
static_assert(!std::sized_sentinel_for<bounded_end, char*>);

template <class Tree, class MakeSink>
void fills_every_capacity_like_the_full_text(Tree const& tree, std::string const& expected,
                                             bq::json::write_options options, MakeSink make_sink) {
    for (std::size_t capacity = 0; capacity <= expected.size(); ++capacity) {
        std::string buffer(expected.size() + 1, '.');
        auto const result = bq::json::write(tree, make_sink(buffer.data(), capacity), options);
        auto const fits = capacity == expected.size();
        BOOST_TEST(result.has_value() == fits, "capacity " << capacity);
        if (!fits) {
            BOOST_TEST((result.error() ==
                        bq::json::write_error{bq::json::write_errc::sink_full, capacity}),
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
                        bq::json::write_options options = {}) {
    auto const end = bq::json::write(
        tree, std::ranges::subrange(std::back_inserter(container), std::unreachable_sentinel),
        options);
    BOOST_TEST(end.has_value());
    return std::string(container.begin(), container.end());
}

template <class Tree>
void writes_the_same_into_every_sink(Tree const& tree, std::string const& expected,
                                     bq::json::write_options options) {
    BOOST_TEST(appended_to(tree, std::string(), options) == expected);
    BOOST_TEST(appended_to(tree, std::vector<char>(), options) == expected);
    BOOST_TEST(appended_to(tree, push_back_only(), options) == expected);

    std::string unbounded(expected.size(), '.');
    auto const end = bq::json::write(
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
    auto const tree = bq::make_tree<Tree>({
        {bq::append(""sv), "a"},
        {"name", "b"},
        {bq::append(""sv), "c"},
    });
    BOOST_TEST(written(tree) == R"({"":"a","name":"b","":"c"})");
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

BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_keys_are_repeated_members_in_children_order, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::append("item"sv), "1"},
        {"other", "2"},
        {bq::append("item"sv), "3"},
    });
    BOOST_TEST(written(tree) == R"({"item":"1","other":"2","item":"3"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(strings_use_only_short_escapes_and_raw_utf8, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"say \"hi\"\\", "\b\f\n\r\t/"},
        {"caf\xC3\xA9", "\xE2\x82\xAC \xF0\x9F\x98\x80"},
    });
    BOOST_TEST(written(tree) == "{\"say \\\"hi\\\"\\\\\":\"\\b\\f\\n\\r\\t/\","
                                "\"caf\xC3\xA9\":\"\xE2\x82\xAC \xF0\x9F\x98\x80\"}");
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

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_of_256_bytes_is_text_and_of_257_bytes_is_binary, Tree,
                              documents) {
    auto const text = std::string(256, 'a');
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, text}})) == '"' + text + '"');
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, text + "a"}})) ==
               R"({"$b64":")" + base64_of_257_a + R"("})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_payload_beside_children_is_a_b64_object_in_the_dollar_member,
                              Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "\xFF"}, {"a", "1"}});
    BOOST_TEST(written(tree) == R"({"$":{"$b64":"/w"},"a":"1"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_that_is_not_text_is_an_envelope_member, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"a", "1"},
        {"\xFF", {{"x", "2"}}},
        {"\x01", "\xFE"},
        {"\x02"},
        {"b", "3"},
    });
    BOOST_TEST(written(tree) == R"({"a":"1",)"
                                R"("$env":{"$key":{"$b64":"/w"},"$tree":{"x":"2"}},)"
                                R"("$env":{"$key":{"$b64":"AQ"},"$tree":{"$b64":"/g"}},)"
                                R"("$env":{"$key":{"$b64":"Ag"}},)"
                                R"("b":"3"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_of_256_bytes_is_a_name_and_of_257_bytes_is_an_envelope, Tree,
                              documents) {
    auto const key = std::string(256, 'a');
    BOOST_TEST(written(bq::make_tree<Tree>({{std::string_view(key), "v"}})) ==
               R"({")" + key + R"(":"v"})");
    BOOST_TEST(written(bq::make_tree<Tree>({{std::string_view(key + "a"), "v"}})) ==
               R"({"$env":{"$key":{"$b64":")" + base64_of_257_a + R"("},"$tree":"v"}})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_result_is_the_end_of_the_written_text, Tree, documents) {
    std::array<char, 32> buffer{};
    auto const result =
        bq::json::write(bq::make_tree<Tree>({{"a", "b"}}),
                        std::ranges::subrange(buffer.data(), std::unreachable_sentinel));
    static_assert(
        std::is_same_v<decltype(result), std::expected<char*, bq::json::write_error> const>);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(std::string_view(buffer.data(), *result) == R"({"a":"b"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_bounded_sink_of_exactly_the_text_size_is_enough, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "b"}});
    std::array<char, 9> buffer{};
    auto const sink = std::span(buffer);
    auto const result = bq::json::write(tree, sink);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST((*result == sink.end()));
    BOOST_TEST(std::string_view(buffer.data(), buffer.size()) == R"({"a":"b"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_character_array_gets_no_terminating_nul, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "b"}});
    char buffer[12] = "...........";
    auto const result = bq::json::write(tree, buffer);
    static_assert(
        std::is_same_v<decltype(result), std::expected<char*, bq::json::write_error> const>);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST((*result == buffer + 9));
    BOOST_TEST(std::string_view(buffer, sizeof buffer) == "{\"a\":\"b\"}..\0"sv);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_string_is_overwritten_up_to_its_size, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "b"}});
    std::string text(12, '.');
    auto const result = bq::json::write(tree, text);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST((*result == text.begin() + 9));
    BOOST_TEST(text == R"({"a":"b"}...)");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_full_sink_is_reported_with_the_characters_written, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "b\n"}});
    std::string text(8, '.');
    BOOST_TEST((bq::json::write(tree, text) ==
                std::unexpected(bq::json::write_error{bq::json::write_errc::sink_full, 8})));
    BOOST_TEST(text == R"({"a":"b\)");

    std::array<char, 4> buffer{'.', '.', '.', '.'};
    BOOST_TEST((bq::json::write(tree, std::span(buffer).first(2)) ==
                std::unexpected(bq::json::write_error{bq::json::write_errc::sink_full, 2})));
    BOOST_TEST(std::string_view(buffer.data(), buffer.size()) == R"({"..)");

    BOOST_TEST((bq::json::write(Tree(), std::span<char>()) ==
                std::unexpected(bq::json::write_error{bq::json::write_errc::sink_full, 0})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_payload_can_fill_a_sink, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "\x00\x01\x02"sv}});
    std::string text(12, '.');
    BOOST_TEST((bq::json::write(tree, text) ==
                std::unexpected(bq::json::write_error{bq::json::write_errc::sink_full, 12})));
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
    auto const tree = bq::json::read<Tree>(text).value();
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
    auto const end = bq::json::write(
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

BOOST_AUTO_TEST_CASE_TEMPLATE(an_indent_applies_to_markers, Tree, documents) {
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
                                               " \"$env\": {\n"
                                               "  \"$key\": {\n"
                                               "   \"$b64\": \"AQ\"\n"
                                               "  },\n"
                                               "  \"$tree\": \"v\"\n"
                                               " }\n"
                                               "}");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(indented_text_reads_back_identical, Tree, documents) {
    auto const original = bq::make_tree<Tree>({
        {bq::self, "p"},
        {"list", {{bq::append(""sv), "a"}, {bq::append(""sv), "\x00"sv}}},
        {"\xFF", {{"x", "y"}}},
    });
    BOOST_TEST((bq::json::read<Tree>(written(original, {.indent = 3})) == original));
}

BOOST_AUTO_TEST_SUITE_END()
