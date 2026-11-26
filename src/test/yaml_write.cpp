#include <bq/doc.hpp>
#include <bq/format/json/write.hpp>
#include <bq/format/yaml/read.hpp>
#include <bq/format/yaml/write.hpp>
#include <bq/make_tree.hpp>
#include <bq/tree.hpp>

#include "json_support.hpp"

#include <ryml_all.hpp>

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <iterator>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;

[[noreturn]] void throw_parse_error(c4::csubstr message, c4::yml::ErrorDataParse const& data,
                                    void*) {
    throw std::runtime_error(std::string(message.str, message.len) + " at line " +
                             std::to_string(data.ymlloc.line));
}

[[noreturn]] void throw_basic_error(c4::csubstr message, c4::yml::ErrorDataBasic const&, void*) {
    throw std::runtime_error(std::string(message.str, message.len));
}

ryml::Tree parsed(std::string const& text) {
    ryml::Callbacks callbacks;
    callbacks.set_error_parse(throw_parse_error).set_error_basic(throw_basic_error);
    ryml::EventHandlerTree handler(callbacks);
    ryml::Parser parser(&handler);
    return ryml::parse_in_arena(&parser, ryml::csubstr(text.data(), text.size()));
}

std::string_view view(c4::csubstr text) {
    return {text.str, text.len};
}

std::string without_white_space(std::string_view text) {
    std::string result;
    for (char c : text) {
        if (c != ' ' && c != '\n') {
            result += c;
        }
    }
    return result;
}

std::string scalar_form(std::string_view text) {
    return std::to_string(text.size()) + ':' + std::string(text);
}

// One spelling per node, so that YAML text and JSON text with the same Document compare equal.
std::string canonical(ryml::ConstNodeRef node) {
    std::string result;
    if (node.is_map() || node.is_seq()) {
        result += node.is_map() ? '{' : '[';
        for (auto child : node.children()) {
            if (node.is_map()) {
                result += scalar_form(view(child.key())) + '=';
            }
            result += canonical(child) + ',';
        }
        return result + (node.is_map() ? '}' : ']');
    }
    if (node.has_val_tag() && view(node.val_tag()) == "!!binary") {
        return "{" + scalar_form("$b64") + '=' +
               scalar_form(without_white_space(view(node.val()))) + ",}";
    }
    return scalar_form(view(node.val()));
}

std::string canonical(std::string const& text) {
    auto const tree = parsed(text);
    return canonical(tree.crootref());
}

template <class Tree>
std::string json_text(Tree const& tree) {
    std::string text;
    BOOST_TEST_REQUIRE(bq::json::write(tree, std::ranges::subrange(std::back_inserter(text),
                                                                   std::unreachable_sentinel))
                           .has_value());
    return text;
}

enum class json_check { same_structure, none };

template <class Tree>
std::string written(Tree const& tree, json_check check = json_check::same_structure) {
    std::string text;
    auto const result = bq::yaml::write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel));
    BOOST_TEST_REQUIRE(result.has_value());
    try {
        auto const yaml_form = canonical(text);
        if (check == json_check::same_structure) {
            BOOST_TEST(yaml_form == canonical(json_text(tree)), "YAML text:\n" << text);
        }
    } catch (std::runtime_error const& error) {
        BOOST_ERROR("rapidyaml fails on:\n" << text << "\n" << error.what());
    }
    return text;
}

template <class Tree>
std::string value_written(std::string_view text, json_check check = json_check::same_structure) {
    return written(bq::make_tree<Tree>({{bq::self, std::string(text)}}), check);
}

template <class Tree>
std::string key_written(std::string_view key, json_check check = json_check::same_structure) {
    return written(bq::make_tree<Tree>({{std::string(key), "v"}}), check);
}

std::string quoted(std::string_view content) {
    return '"' + std::string(content) + '"';
}

} // namespace

BOOST_AUTO_TEST_SUITE(yaml_write)

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_document_is_an_empty_double_quoted_scalar, Tree, documents) {
    BOOST_TEST(written(Tree()) == "\"\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_leaf_is_its_payload_as_a_scalar_line, Tree, documents) {
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "barraquito"}})) == "barraquito\n");
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "42"}})) == "\"42\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(named_children_are_a_block_mapping_in_children_order, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {"name", "barraquito"},
        {"server", {{"port", "8080"}, {"host", ""}}},
        {"empty"},
    });
    BOOST_TEST(written(tree) == "name: barraquito\n"
                                "server:\n"
                                "  port: \"8080\"\n"
                                "  host: \"\"\n"
                                "empty: \"\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(children_with_only_empty_keys_are_a_block_sequence, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::append(""sv), "a"},
        {bq::append(""sv), {{bq::append(""sv), "b"}, {bq::append(""sv)}}},
        {bq::append(""sv)},
    });
    BOOST_TEST(written(tree) == "- a\n"
                                "- - b\n"
                                "  - \"\"\n"
                                "- \"\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_mapping_item_starts_on_the_dash_line, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::append(""sv), {{"a", "1"}, {"b", {{"c", "d"}, {"e", "f"}}}}},
        {bq::append(""sv), {{"g", {{bq::append(""sv), "h"}, {bq::append(""sv), "i"}}}}},
    });
    BOOST_TEST(written(tree) == "- a: \"1\"\n"
                                "  b:\n"
                                "    c: d\n"
                                "    e: f\n"
                                "- g:\n"
                                "    - h\n"
                                "    - i\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_beside_children_is_a_dollar_member_written_first, Tree,
                              documents) {
    auto const named = bq::make_tree<Tree>({
        {"port", "8080"},
        {bq::self, "server"},
    });
    BOOST_TEST(written(named) == "\"$\": server\nport: \"8080\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_starting_with_dollar_gets_one_more_dollar, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"$x", "1"},
        {"$", "3"},
        {"a$b", "4"},
    });
    BOOST_TEST(written(tree) == "\"$$x\": \"1\"\n\"$$\": \"3\"\n\"a$b\": \"4\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_equal_keys_are_items_and_mixed_ones_are_pairs, Tree,
                              documents) {
    BOOST_TEST(written(bq::make_tree<Tree>({
                   {bq::append("a"sv), "1"},
                   {bq::append("a"sv), "2"},
               })) == "\"$key\": a\n"
                      "\"$items\":\n"
                      "  - \"1\"\n"
                      "  - \"2\"\n");
    BOOST_TEST(written(bq::make_tree<Tree>({
                   {bq::append("a"sv), "1"},
                   {"b", "2"},
                   {bq::append("a"sv), "3"},
               })) == "\"$pairs\":\n"
                      "  - a: \"1\"\n"
                      "  - b: \"2\"\n"
                      "  - a: \"3\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_of_the_plain_character_set_is_plain, Tree, documents) {
    for (std::string_view const text : {"a"sv, "abc_DEF"sv, "a/b.c-d"sv, "a b c"sv, "_x"sv, "/x"sv,
                                        "x-"sv, "x."sv, "yes1"sv, "nil"sv, "Nul"sv, "ony"sv}) {
        BOOST_TEST(value_written<Tree>(text) == std::string(text) + '\n');
        BOOST_TEST(key_written<Tree>(text) == std::string(text) + ": v\n");
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(other_text_is_double_quoted, Tree, documents) {
    for (std::string_view const text :
         {" a"sv,  "a "sv, "a  b"sv, "-a"sv,          ".a"sv,  "1a"sv,  "9"sv,   "a:b"sv,
          "a#b"sv, "~"sv,  ".inf"sv, "-.inf"sv,       "a,b"sv, "[a]"sv, "{a}"sv, "*a"sv,
          "&a"sv,  "!a"sv, "%a"sv,   "@a"sv,          "`a"sv,  "'a'"sv, "a|b"sv, "a>b"sv,
          "a?"sv,  "<<"sv, "="sv,    "caf\xC3\xA9"sv, "a+b"sv}) {
        BOOST_TEST(value_written<Tree>(text) == quoted(text) + '\n');
        BOOST_TEST(key_written<Tree>(text) == quoted(text) + ": v\n");
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bool_and_null_words_are_double_quoted_in_any_case, Tree, documents) {
    for (std::string_view const text :
         {"y"sv,    "Y"sv,     "n"sv,     "N"sv,    "yes"sv,  "Yes"sv, "YES"sv,  "no"sv,
          "No"sv,   "on"sv,    "On"sv,    "oN"sv,   "off"sv,  "OFF"sv, "true"sv, "True"sv,
          "tRUE"sv, "false"sv, "FALSE"sv, "null"sv, "Null"sv, "NULL"sv}) {
        BOOST_TEST(value_written<Tree>(text) == quoted(text) + '\n');
        BOOST_TEST(key_written<Tree>(text) == quoted(text) + ": v\n");
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(plain_text_has_at_most_128_bytes, Tree, documents) {
    auto const plain = std::string(128, 'a');
    auto const longer = std::string(129, 'a');
    BOOST_TEST(value_written<Tree>(plain) == plain + '\n');
    BOOST_TEST(value_written<Tree>(longer) ==
               '"' + std::string(120, 'a') + "\\\n  " + std::string(9, 'a') + "\"\n");
    BOOST_TEST(key_written<Tree>(plain) == plain + ": v\n");
    BOOST_TEST(key_written<Tree>(longer) == quoted(longer) + ": v\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_text_is_two_double_quotes, Tree, documents) {
    BOOST_TEST(value_written<Tree>("") == "\"\"\n");
    BOOST_TEST(written(bq::make_tree<Tree>({{"", "v"}, {"k", ""}})) == "\"\": v\nk: \"\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(double_quoted_text_escapes_only_the_listed_characters, Tree,
                              documents) {
    BOOST_TEST(value_written<Tree>("\\ \" \b \t \f \r") == R"("\\ \" \b \t \f \r")"
                                                           "\n");
    BOOST_TEST(value_written<Tree>("a\nb\tc") == R"("a\nb\tc")"
                                                 "\n");
    BOOST_TEST(value_written<Tree>("\xE2\x80\xA8 \xE2\x80\xA9") == R"("\L \P")"
                                                                   "\n");
    BOOST_TEST(value_written<Tree>("\xEF\xBB\xBF \xEF\xBF\xBE \xEF\xBF\xBF") ==
               R"("\uFEFF \uFFFE \uFFFF")"
               "\n");
    BOOST_TEST(
        value_written<Tree>("caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80 \xE2\x80\xA7 # ' :") ==
        "\"caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80 \xE2\x80\xA7 # ' :\"\n");
    BOOST_TEST(key_written<Tree>("a\"b\\c\nd\xE2\x80\xA8") == R"("a\"b\\c\nd\L": v)"
                                                              "\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_with_line_breaks_is_a_literal_block, Tree, documents) {
    BOOST_TEST(value_written<Tree>("a\nb") == "|-\n  a\n  b\n");
    BOOST_TEST(value_written<Tree>("a\nb\n") == "|\n  a\n  b\n");
    BOOST_TEST(value_written<Tree>("a\n\n  b \"q\" \\ # c\n") == "|\n  a\n\n    b \"q\" \\ # c\n");
    BOOST_TEST(value_written<Tree>("---\n...\n") == "|\n  ---\n  ...\n");
    BOOST_TEST(written(bq::make_tree<Tree>({
                   {"k", "a\nb\n"},
                   {"m", {{"p", "c\nd"}}},
                   {"s", {{bq::append(""sv), "e\nf"}, {bq::append(""sv), "g"}}},
               })) == "k: |\n"
                      "  a\n"
                      "  b\n"
                      "m:\n"
                      "  p: |-\n"
                      "    c\n"
                      "    d\n"
                      "s:\n"
                      "  - |-\n"
                      "    e\n"
                      "    f\n"
                      "  - g\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_unfit_for_a_literal_block_is_double_quoted, Tree, documents) {
    for (std::string_view const text :
         {"a\nb\n\n"sv, "\na"sv, " a\nb"sv, "a \nb"sv, "a\nb \n"sv, "a\tb\nc"sv, "a\r\nb"sv,
          "a\nb\f"sv, "a\b\nb"sv, "a\n\xE2\x80\xA8"sv, "a\n\xEF\xBB\xBF"sv, "\n"sv}) {
        auto const text_written = value_written<Tree>(text);
        BOOST_TEST(text_written.starts_with('"'), text_written);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_with_a_line_break_is_double_quoted, Tree, documents) {
    BOOST_TEST(key_written<Tree>("a\nb") == R"("a\nb": v)"
                                            "\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_up_to_16_kib_is_text_and_longer_text_is_binary, Tree,
                              documents) {
    auto line = std::string(63, 'x') + '\n';
    std::string literal_text;
    while (literal_text.size() < 16 * 1024) {
        literal_text += line;
    }
    BOOST_TEST_REQUIRE(literal_text.size() == 16384u);
    BOOST_TEST(value_written<Tree>(literal_text, json_check::none).starts_with("|\n  xxx"));
    BOOST_TEST(value_written<Tree>(literal_text + 'x', json_check::none)
                   .starts_with("!!binary |\n  eHh4"));

    auto const quoted_text = std::string(16384, '1');
    BOOST_TEST(value_written<Tree>(quoted_text, json_check::none).starts_with("\"111"));
    BOOST_TEST(
        value_written<Tree>(quoted_text + '1', json_check::none).starts_with("!!binary |\n  MTEx"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_over_16_kib_is_text_and_reads_back_the_same, Tree, documents) {
    auto const long_key = std::string(16385, 'k');
    auto const original = bq::make_tree<Tree>({{long_key, "v"}});
    auto const text = written(original, json_check::none);
    BOOST_TEST(text == "? " + quoted(long_key) + "\n: v\n");
    auto const read = bq::yaml::read<Tree>(text);
    BOOST_TEST_REQUIRE(read.has_value());
    BOOST_TEST((*read == original));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_written_longer_than_1024_bytes_is_an_explicit_key, Tree,
                              documents) {
    auto const digits = std::string(1022, '1');
    BOOST_TEST(key_written<Tree>(digits) == quoted(digits) + ": v\n");
    BOOST_TEST(key_written<Tree>(digits + '1') == "? " + quoted(digits + '1') + "\n: v\n");
    auto const quotes = std::string(511, '"');
    auto const escaped = [](std::size_t count) {
        std::string text;
        for (std::size_t i = 0; i < count; ++i) {
            text += "\\\"";
        }
        return text;
    };
    BOOST_TEST(key_written<Tree>(quotes) == quoted(escaped(511)) + ": v\n");
    BOOST_TEST(key_written<Tree>(quotes + '"') == "? " + quoted(escaped(512)) + "\n: v\n");
    auto const long_text = std::string(1100, 'a');
    BOOST_TEST(written(bq::make_tree<Tree>({
                   {bq::append(""sv), {{long_text, "v"}, {"b", {{long_text, "w"}}}}},
               })) == "- ? " + quoted(long_text) + "\n" +
                          "  : v\n"
                          "  b:\n"
                          "    ? " +
                          quoted(long_text) + "\n" + "    : w\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(double_quoted_values_over_120_bytes_wrap_with_escaped_breaks, Tree,
                              documents) {
    auto const a = [](std::size_t count) { return std::string(count, 'a'); };
    BOOST_TEST(value_written<Tree>(a(120) + '"') == "\"" + a(120) + "\\\n  \\\"\"\n");
    BOOST_TEST(value_written<Tree>(a(118) + '"') == "\"" + a(118) + "\\\"\"\n");
    BOOST_TEST(value_written<Tree>("1" + a(120)) == "\"1" + a(119) + "\\\n  a\"\n");
    BOOST_TEST(written(bq::make_tree<Tree>({{"k", "1" + a(120)}})) ==
               "k: \"1" + a(119) + "\\\n  a\"\n");
    BOOST_TEST(written(bq::make_tree<Tree>({{"m", {{"k", "1" + a(120)}}}})) ==
               "m:\n  k: \"1" + a(119) + "\\\n    a\"\n");
    BOOST_TEST(
        written(bq::make_tree<Tree>({{bq::append(""sv), "1" + a(120)}, {bq::append(""sv), "b"}})) ==
        "- \"1" + a(119) + "\\\n  a\"\n- b\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_wrap_never_splits_an_escape_or_a_utf8_character, Tree, documents) {
    auto const a = [](std::size_t count) { return std::string(count, 'a'); };
    BOOST_TEST(value_written<Tree>("1" + a(118) + "\"b") == "\"1" + a(118) + "\\\n  \\\"b\"\n");
    BOOST_TEST(value_written<Tree>("1" + a(118) + "\xE2\x80\xA8") ==
               "\"1" + a(118) + "\\\n  \\L\"\n");
    BOOST_TEST(value_written<Tree>("1" + a(115) + "\xEF\xBB\xBF") ==
               "\"1" + a(115) + "\\\n  \\uFEFF\"\n");
    BOOST_TEST(value_written<Tree>("1" + a(118) + "\xE2\x82\xAC") ==
               "\"1" + a(118) + "\\\n  \xE2\x82\xAC\"\n");
    BOOST_TEST(value_written<Tree>("1" + a(117) + "\xF0\x9F\x98\x80") ==
               "\"1" + a(117) + "\\\n  \xF0\x9F\x98\x80\"\n");
    BOOST_TEST(value_written<Tree>("1" + a(115) + "\xF0\x9F\x98\x80") ==
               "\"1" + a(115) + "\xF0\x9F\x98\x80\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_wrap_never_puts_a_space_at_the_start_of_a_line, Tree, documents) {
    auto const a = [](std::size_t count) { return std::string(count, 'a'); };
    BOOST_TEST(value_written<Tree>("1" + a(119) + " b") == "\"1" + a(118) + "\\\n  a b\"\n");
    BOOST_TEST(value_written<Tree>("1" + a(117) + "   b") == "\"1" + a(116) + "\\\n  a   b\"\n");
    BOOST_TEST(value_written<Tree>("1" + a(118) + " b") == "\"1" + a(118) + " \\\n  b\"\n");
    BOOST_TEST(value_written<Tree>("1" + a(118) + "\xC3\xA9 b") ==
               "\"1" + a(118) + "\\\n  \xC3\xA9 b\"\n");
    BOOST_TEST(value_written<Tree>("1" + a(119) + "\tb") == "\"1" + a(119) + "\\\n  \\tb\"\n");
    auto const spaces = "1" + std::string(200, ' ') + "b";
    BOOST_TEST(value_written<Tree>(spaces) == "\"1" + std::string(200, ' ') + "\\\n  b\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(every_wrapped_line_holds_at_most_120_content_bytes, Tree, documents) {
    std::string text = "1";
    for (int i = 0; text.size() < 16000; ++i) {
        text += i % 7 == 0 ? "\"" : i % 5 == 0 ? " " : i % 3 == 0 ? "\xE2\x82\xAC" : "x";
        if (i % 11 == 0) {
            text += "\xE2\x80\xA8";
        }
    }
    auto const yaml = written(bq::make_tree<Tree>({{"k", text}}), json_check::none);
    BOOST_TEST(view(parsed(yaml).crootref()["k"].val()) == text);
    std::size_t lines = 0;
    for (auto const line : std::views::split(yaml, '\n')) {
        std::string_view content(line.begin(), line.end());
        if (content.empty()) {
            continue;
        }
        ++lines;
        content.remove_prefix(content.starts_with("k: \"") ? 4 : 2);
        BOOST_TEST(!content.starts_with(' '));
        content.remove_suffix(1);
        BOOST_TEST(content.size() <= 120u);
    }
    BOOST_TEST(lines > 100u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_payload_is_written_with_the_binary_tag, Tree, documents) {
    BOOST_TEST(value_written<Tree>("\xFF") == "!!binary /w\n");
    BOOST_TEST(written(bq::make_tree<Tree>({{"\xFE", "\xFF"}})) == "\"$b64:/g\": !!binary /w\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_of_up_to_76_base64_characters_is_written_inline, Tree,
                              documents) {
    auto const bytes57 = std::string(57, '\xFF');
    BOOST_TEST(value_written<Tree>(bytes57) == "!!binary " + std::string(76, '/') + "\n");
    BOOST_TEST(written(bq::make_tree<Tree>({{"k", bytes57}})) ==
               "k: !!binary " + std::string(76, '/') + "\n");
    BOOST_TEST(value_written<Tree>("\x00"sv) == "!!binary AA\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(longer_binary_is_a_literal_block_of_76_character_lines, Tree,
                              documents) {
    BOOST_TEST(value_written<Tree>(std::string(58, '\xFF')) ==
               "!!binary |\n  " + std::string(76, '/') + "\n  /w\n");
    auto const nested = bq::make_tree<Tree>({
        {"a", {{bq::append(""sv), std::string(114, '\xFF')}}},
    });
    BOOST_TEST(written(nested) == "a:\n  - !!binary |\n    " + std::string(76, '/') + "\n    " +
                                      std::string(76, '/') + "\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_payload_beside_children_is_a_binary_dollar_member, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "\xFF"}, {"k", "v"}});
    BOOST_TEST(written(tree) == "\"$\": !!binary /w\nk: v\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(float_arrays_are_binary_from_their_first_zero_or_bad_utf8_byte, Tree,
                              documents) {
    std::vector<float> const floats{1.0f, 0.5f, -2.0f};
    Tree tree;
    tree.payload().assign_range(std::as_bytes(std::span(floats)));
    BOOST_TEST(written(tree) == "!!binary AACAPwAAAD8AAADA\n");

    std::vector<float> const no_zero_bytes{1.1f};
    tree.payload().assign_range(std::as_bytes(std::span(no_zero_bytes)));
    BOOST_TEST(written(tree) == "!!binary zcyMPw\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(every_sink_gets_the_same_text_and_the_same_sink_full_offsets, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {"name", "barraquito"},
        {"list", {{bq::append(""sv), "a\nb"}, {bq::append(""sv), {{"k", "\"q\""}}}}},
        {"long", std::string(130, 'z')},
    });
    auto const expected = written(tree);

    std::vector<char> vector;
    BOOST_TEST_REQUIRE(bq::yaml::write(tree, std::ranges::subrange(std::back_inserter(vector),
                                                                   std::unreachable_sentinel))
                           .has_value());
    BOOST_TEST(std::string(vector.begin(), vector.end()) == expected);

    for (std::size_t capacity = 0; capacity <= expected.size(); ++capacity) {
        std::string buffer(expected.size() + 1, '.');
        auto const result = bq::yaml::write(tree, std::span(buffer.data(), capacity));
        auto const fits = capacity == expected.size();
        BOOST_TEST(result.has_value() == fits, "capacity " << capacity);
        if (!fits) {
            BOOST_TEST((result.error() ==
                        bq::yaml::write_error{{bq::yaml::write_errc::sink_full, capacity}}),
                       "capacity " << capacity);
        }
        BOOST_TEST(buffer ==
                       expected.substr(0, capacity) + std::string(buffer.size() - capacity, '.'),
                   "capacity " << capacity);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_native_profile_tag_writes_the_same_text, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "1"}});
    std::string text;
    BOOST_TEST_REQUIRE(
        bq::yaml::write(tree,
                        std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel),
                        bq::format::native)
            .has_value());
    BOOST_TEST(text == written(tree));
}

BOOST_AUTO_TEST_SUITE_END()
