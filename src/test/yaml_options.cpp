#include <bq/doc.hpp>
#include <bq/format.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/yaml.hpp>
#include <bq/format/yaml/dereference.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "unreadable_payloads.hpp"

#include <ryml_private.hpp>

#include <boost/test/unit_test.hpp>

#include <expected>
#include <iterator>
#include <ranges>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

namespace yaml = bq::format::yaml;

using namespace std::string_view_literals;

using bq::test::documents;

constexpr auto native = bq::profile::native;
constexpr auto interop = bq::profile::interop;

[[noreturn]] void throw_parse_error(c4::csubstr message, c4::yml::ErrorDataParse const& data,
                                    void*) {
    throw std::runtime_error(std::string(message.str, message.len) + " at line " +
                             std::to_string(data.ymlloc.line));
}

[[noreturn]] void throw_basic_error(c4::csubstr message, c4::yml::ErrorDataBasic const&, void*) {
    throw std::runtime_error(std::string(message.str, message.len));
}

void rapidyaml_parses(std::string const& text) {
    ryml::Callbacks callbacks;
    callbacks.set_error_parse(throw_parse_error).set_error_basic(throw_basic_error);
    ryml::EventHandlerTree handler(callbacks);
    ryml::Parser parser(&handler);
    try {
        (void)ryml::parse_in_arena(&parser, ryml::csubstr(text.data(), text.size()));
    } catch (std::runtime_error const& error) {
        BOOST_ERROR("rapidyaml fails on:\n" << text << "\n" << error.what());
    }
}

template <class Profile, class Tree>
std::expected<std::string, yaml::write_error> write_text(Tree const& tree, Profile profile,
                                                         yaml::write_options const& options) {
    std::string text;
    auto const result = bq::yaml.write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), profile,
        options);
    if (!result) {
        return std::unexpected(result.error());
    }
    return text;
}

// Writes the Document, checks that rapidyaml parses the text and that our reader reads the same
// Document back.
template <class Profile, class Tree>
std::string round_trip(Tree const& tree, Profile profile, yaml::write_options const& options) {
    auto const text = write_text(tree, profile, options);
    BOOST_TEST_REQUIRE(text.has_value());
    rapidyaml_parses(*text);
    auto const back = bq::yaml.read<Tree>(*text, profile);
    BOOST_TEST((back.has_value() && *back == tree), "read back from:\n" << *text);
    return *text;
}

// Interop marks a sequence with a `$bq:[]` Descriptor, so a Document with sequences comes in two
// forms that write the same text.
template <class Tree>
std::string both_profiles(Tree const& native_tree, Tree const& interop_tree,
                          yaml::write_options const& options) {
    auto const native_text = round_trip(native_tree, native, options);
    auto const interop_text = round_trip(interop_tree, interop, options);
    BOOST_TEST(native_text == interop_text);
    return native_text;
}

template <class Tree>
std::string both_profiles(Tree const& tree, yaml::write_options const& options) {
    return both_profiles(tree, tree, options);
}

template <class Profile, class Tree>
bool fails_with_invalid_option(Tree const& tree, Profile profile,
                               yaml::write_options const& options) {
    std::string text;
    auto const result = bq::yaml.write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), profile,
        options);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == yaml::write_errc::invalid_option));
    BOOST_TEST(bq::test::matches_only(result.error().code, bq::format::errc::invalid_value));
    BOOST_TEST(result.error().offset == 0u);
    BOOST_TEST(text.empty());
    return result.error().code == yaml::write_errc::invalid_option && text.empty();
}

template <class Tree>
Tree leaf(std::string_view text) {
    return bq::make_tree<Tree>({{bq::self, std::string(text)}});
}

// Interop reads `!!binary` with the type `bin`.
template <class Tree>
std::string binary_written(std::string_view bytes, yaml::write_options const& options) {
    auto const native_tree = bq::make_tree<Tree>({{bq::self, std::string(bytes)}});
    auto const interop_tree =
        bq::make_tree<Tree>({{bq::self, std::string(bytes)}, {"$bq:t", "bin"}});
    return both_profiles(native_tree, interop_tree, options);
}

template <class Tree>
std::string child_payload(Tree const& tree, std::string_view key) {
    for (auto const& [name, child] : tree.children()) {
        if (name == key) {
            auto const payload = child.payload();
            return {reinterpret_cast<char const*>(payload.data()), payload.size()};
        }
    }
    return {};
}

template <class Tree>
Tree nested(bool interop_form) {
    std::string const sequence_payload = interop_form ? "$bq:[]" : "";
    return bq::make_tree<Tree>(
        {{"a",
          {{"b", "x"}, {"c", {{bq::self, sequence_payload}, {"", "p"}, {"", {{"d", "q"}}}}}}}});
}

template <class Tree>
std::string nested_written(yaml::write_options const& options) {
    return both_profiles(nested<Tree>(false), nested<Tree>(true), options);
}

} // namespace

BOOST_AUTO_TEST_SUITE(yaml_options)

BOOST_AUTO_TEST_CASE_TEMPLATE(indent_sets_the_spaces_per_level, Tree, documents) {
    BOOST_TEST(nested_written<Tree>({}) == "a:\n  b: x\n  c:\n    - p\n    - d: q\n");
    BOOST_TEST(nested_written<Tree>({.indent = 4}) ==
               "a:\n    b: x\n    c:\n        - p\n        -   d: q\n");
    BOOST_TEST(nested_written<Tree>({.indent = 1}) == "a:\n b: x\n c:\n  - p\n  - d: q\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_indent_of_zero_is_an_invalid_option, Tree, documents) {
    BOOST_TEST(fails_with_invalid_option(nested<Tree>(false), native, {.indent = 0}));
    BOOST_TEST(fails_with_invalid_option(nested<Tree>(false), interop, {.indent = 0}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(indentless_sequences_start_at_the_key_column, Tree, documents) {
    BOOST_TEST(nested_written<Tree>({.indentless_sequences = true}) ==
               "a:\n  b: x\n  c:\n  - p\n  - d: q\n");
    auto const root_sequence = bq::make_tree<Tree>({{"", {{"", "p"}}}, {"", {{"k", {{"", "q"}}}}}});
    auto const interop_root_sequence =
        bq::make_tree<Tree>({{bq::self, "$bq:[]"},
                             {"", {{bq::self, "$bq:[]"}, {"", "p"}}},
                             {"", {{"k", {{bq::self, "$bq:[]"}, {"", "q"}}}}}});
    BOOST_TEST(both_profiles(root_sequence, interop_root_sequence,
                             {.indentless_sequences = true}) == "- - p\n- k:\n  - q\n");
    BOOST_TEST(nested_written<Tree>({.indent = 4, .indentless_sequences = true}) ==
               "a:\n    b: x\n    c:\n    - p\n    -   d: q\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(line_width_sets_the_content_bytes_of_a_wrapped_line, Tree,
                              documents) {
    auto const hashes = leaf<Tree>(std::string(25, '#'));
    BOOST_TEST(both_profiles(hashes, {.line_width = 10}) ==
               "\"##########\\\n  ##########\\\n  #####\"\n");
    BOOST_TEST(both_profiles(hashes, {.line_width = 6}) ==
               "\"######\\\n  ######\\\n  ######\\\n  ######\\\n  #\"\n");
    auto const words = std::string(60, '#') + ' ' + std::string(100, '#');
    BOOST_TEST(both_profiles(leaf<Tree>(words), {.line_width = 0}) == '"' + words + "\"\n");
    BOOST_TEST(both_profiles(leaf<Tree>("\xEF\xBB\xBF#"), {.line_width = 6}) ==
               "\"\\uFEFF\\\n  #\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_line_width_below_one_escape_is_an_invalid_option, Tree, documents) {
    for (std::size_t const width : {1u, 5u}) {
        BOOST_TEST(fails_with_invalid_option(nested<Tree>(false), native, {.line_width = width}));
        BOOST_TEST(fails_with_invalid_option(nested<Tree>(false), interop, {.line_width = width}));
    }
    BOOST_TEST(
        fails_with_invalid_option(nested<Tree>(false), native, {.line_width = 9, .ascii = true}));
    BOOST_TEST(both_profiles(leaf<Tree>("\xF0\x9F\x98\x80#"), {.line_width = 10, .ascii = true}) ==
               "\"\\U0001F600\\\n  #\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(max_plain_size_sets_the_longest_plain_text, Tree, documents) {
    BOOST_TEST(both_profiles(leaf<Tree>("a"), {.max_plain_size = 1}) == "a\n");
    BOOST_TEST(both_profiles(leaf<Tree>("ab"), {.max_plain_size = 1}) == "\"ab\"\n");
    auto const long_text = std::string(300, 'a');
    BOOST_TEST(both_profiles(leaf<Tree>(long_text), {.max_plain_size = 0}) == long_text + '\n');
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_plain_key_longer_than_1024_bytes_is_an_explicit_key, Tree,
                              documents) {
    auto const key = std::string(1025, 'k');
    auto const text = both_profiles(bq::make_tree<Tree>({{key, "v"}}), {.max_plain_size = 0});
    BOOST_TEST(text == "? \"" + key + "\"\n: v\n");
    auto const fits = std::string(1024, 'k');
    BOOST_TEST(both_profiles(bq::make_tree<Tree>({{fits, "v"}}), {.max_plain_size = 0}) ==
               fits + ": v\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(base64_line_width_sets_the_binary_line_length, Tree, documents) {
    auto const bytes = "\xFF\x00\x01\x02\x03\x04"sv;
    BOOST_TEST(binary_written<Tree>(bytes, {.base64_line_width = 4}) ==
               "!!binary |\n  /wAB\n  AgME\n");
    BOOST_TEST(binary_written<Tree>(bytes, {.base64_line_width = 8}) == "!!binary /wABAgME\n");
    BOOST_TEST(binary_written<Tree>(bytes, {.base64_line_width = 0}) == "!!binary /wABAgME\n");
    auto const large = "\xFF" + std::string(299, 'x');
    BOOST_TEST(binary_written<Tree>(large, {.base64_line_width = 0}).find('|') ==
               std::string::npos);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_base64_line_width_not_a_multiple_of_4_is_an_invalid_option, Tree,
                              documents) {
    for (std::size_t const width : {1u, 6u, 77u}) {
        BOOST_TEST(
            fails_with_invalid_option(nested<Tree>(false), native, {.base64_line_width = width}));
        BOOST_TEST(
            fails_with_invalid_option(nested<Tree>(false), interop, {.base64_line_width = width}));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_limit_chooses_text_or_binary_in_native, Tree, documents) {
    BOOST_TEST(round_trip(leaf<Tree>("abc"), native, {.text_limit = 3}) == "abc\n");
    BOOST_TEST(round_trip(leaf<Tree>("abc"), native, {.text_limit = 2}) == "!!binary YWJj\n");
    BOOST_TEST(round_trip(leaf<Tree>("a"), native, {.text_limit = 1}) == "a\n");
    auto const large = std::string(20000, '#');
    BOOST_TEST(round_trip(leaf<Tree>(large), native, {.line_width = 0, .text_limit = 0}) ==
               '"' + large + "\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_limit_has_no_effect_in_interop, Tree, documents) {
    BOOST_TEST(round_trip(leaf<Tree>("abc"), interop, {.text_limit = 1}) == "abc\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(plain_yaml11_words_writes_only_the_yaml11_bools_plain, Tree,
                              documents) {
    for (auto const word : {"y"sv, "n"sv, "yes"sv, "No"sv, "on"sv, "OFF"sv}) {
        BOOST_TEST(both_profiles(leaf<Tree>(word), {}) == '"' + std::string(word) + "\"\n");
        BOOST_TEST(both_profiles(leaf<Tree>(word), {.plain_yaml11_words = true}) ==
                   std::string(word) + '\n');
    }
    for (auto const word : {"true"sv, "False"sv, "null"sv}) {
        BOOST_TEST(both_profiles(leaf<Tree>(word), {.plain_yaml11_words = true}) ==
                   '"' + std::string(word) + "\"\n");
    }
    BOOST_TEST(both_profiles(bq::make_tree<Tree>({{"yes", "no"}}), {.plain_yaml11_words = true}) ==
               "yes: no\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_escapes_every_non_ascii_character, Tree, documents) {
    BOOST_TEST(both_profiles(leaf<Tree>("\xC3\xA9"), {}) == "\"\xC3\xA9\"\n");
    BOOST_TEST(both_profiles(leaf<Tree>("\xC3\xA9"), {.ascii = true}) == "\"\\u00E9\"\n");
    BOOST_TEST(both_profiles(leaf<Tree>("\xF0\x9F\x98\x80"), {.ascii = true}) ==
               "\"\\U0001F600\"\n");
    BOOST_TEST(both_profiles(leaf<Tree>("\xE2\x80\xA8\xEF\xBB\xBF"), {.ascii = true}) ==
               "\"\\L\\uFEFF\"\n");
    BOOST_TEST(both_profiles(bq::make_tree<Tree>({{"\xC3\xA9", "v"}}), {.ascii = true}) ==
               "\"\\u00E9\": v\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_text_with_line_breaks_is_double_quoted, Tree, documents) {
    auto const text = leaf<Tree>("\xC3\xA9\nx\n");
    BOOST_TEST(both_profiles(text, {}) == "|\n  \xC3\xA9\n  x\n");
    BOOST_TEST(both_profiles(text, {.ascii = true}) == "\"\\u00E9\\nx\\n\"\n");
    BOOST_TEST(both_profiles(leaf<Tree>("a\nx\n"), {.ascii = true}) == "|\n  a\n  x\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_fails_on_a_non_ascii_anchor_or_tag_in_interop, Tree,
                              documents) {
    auto const anchored = bq::make_tree<Tree>({{bq::self, "x"}, {"$bq:a", "\xC3\xA9"}});
    auto const tagged = bq::make_tree<Tree>({{bq::self, "x"}, {"$bq:t", "!\xC3\xA9"}});
    auto const container = bq::make_tree<Tree>({{bq::self, "$bq:{}&\xC3\xA9"}, {"a", "b"}});
    auto const qualified = bq::make_tree<Tree>({{bq::self, "$bq:[!\xC3\xA9]"}, {"", "b"}});
    for (auto const* tree : {&anchored, &tagged, &container, &qualified}) {
        BOOST_TEST(write_text(*tree, interop, {}).has_value());
        auto const result = write_text(*tree, interop, {.ascii = true});
        BOOST_TEST_REQUIRE(!result.has_value());
        BOOST_TEST((result.error().code == yaml::write_errc::invalid_value));
    }
    BOOST_TEST(write_text(anchored, interop, {.ascii = true}).error().tree ==
               &std::ranges::begin(anchored.children())->second);
    BOOST_TEST(write_text(container, interop, {.ascii = true}).error().tree == &container);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(line_ending_crlf_ends_every_line_with_crlf, Tree, documents) {
    BOOST_TEST(nested_written<Tree>({.line_ending = bq::format::line_ending::crlf}) ==
               "a:\r\n  b: x\r\n  c:\r\n    - p\r\n    - d: q\r\n");
    BOOST_TEST(nested_written<Tree>({.line_ending = bq::format::line_ending::lf}) ==
               "a:\n  b: x\n  c:\n    - p\n    - d: q\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(crlf_literal_blocks_and_wrapped_scalars_read_back_the_same, Tree,
                              documents) {
    constexpr auto crlf = bq::format::line_ending::crlf;
    BOOST_TEST(both_profiles(leaf<Tree>("l1\nl2\n"), {.line_ending = crlf}) ==
               "|\r\n  l1\r\n  l2\r\n");
    BOOST_TEST(both_profiles(leaf<Tree>("l1\nl2"), {.line_ending = crlf}) ==
               "|-\r\n  l1\r\n  l2\r\n");
    BOOST_TEST(
        both_profiles(leaf<Tree>(std::string(25, '#')), {.line_width = 10, .line_ending = crlf}) ==
        "\"##########\\\r\n  ##########\\\r\n  #####\"\r\n");
    BOOST_TEST(both_profiles(leaf<Tree>("a\rb"), {.line_ending = crlf}) == "\"a\\rb\"\r\n");
    BOOST_TEST(binary_written<Tree>("\xFF\x00\x01\x02\x03\x04"sv,
                                    {.base64_line_width = 4, .line_ending = crlf}) ==
               "!!binary |\r\n  /wAB\r\n  AgME\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(dereference_expands_aliases_in_an_interop_read, Tree, documents) {
    constexpr auto text = "a: &x [p]\nb: *x\n"sv;
    auto const kept = bq::yaml.read<Tree>(text, interop);
    BOOST_TEST_REQUIRE(kept.has_value());
    BOOST_TEST((child_payload(*kept, "b") == "$bq:*x"));

    auto const expanded = bq::yaml.read<Tree>(text, interop, {.dereference = true});
    BOOST_TEST_REQUIRE(expanded.has_value());
    auto const expected = yaml::dereference(*kept);
    BOOST_TEST_REQUIRE(expected.has_value());
    BOOST_TEST((*expanded == *expected));
    BOOST_TEST((*expanded == bq::make_tree<Tree>({{"a", {{bq::self, "$bq:[]"}, {"", "p"}}},
                                                  {"b", {{bq::self, "$bq:[]"}, {"", "p"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(dereference_has_no_effect_in_a_native_read, Tree, documents) {
    constexpr auto text = "a: &x [p]\nb: *x\n"sv;
    BOOST_TEST((bq::yaml.read<Tree>(text, native, {.dereference = true}) ==
                bq::yaml.read<Tree>(text, native)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_failed_dereference_returns_its_code_at_offset_zero, Tree,
                              documents) {
    constexpr auto text = "a: &a [x, y]\nb: *a\nc: *a\n"sv;
    BOOST_TEST(bq::yaml.read<Tree>(text, interop, {.max_entries = 8}).has_value());
    auto const result = bq::yaml.read<Tree>(text, interop, {.max_entries = 8, .dereference = true});
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == yaml::dereference_errc::entry_limit));
    BOOST_TEST(bq::test::matches_only(result.error().code, bq::format::errc::entry_limit));
    BOOST_TEST(result.error().offset == 0u);
    BOOST_TEST(result.error().line == 0u);
    BOOST_TEST(result.error().column == 0u);

    auto const deep = bq::yaml.read<Tree>("a: &a {b: [c]}\nd: [*a]\n"sv, interop,
                                          {.max_depth = 3, .dereference = true});
    BOOST_TEST_REQUIRE(!deep.has_value());
    BOOST_TEST((deep.error().code == yaml::dereference_errc::depth_limit));
}

BOOST_AUTO_TEST_CASE(the_yaml_base_dereferences_with_its_settings) {
    namespace mux = bq::format::mux;
    auto const& base = yaml::mux_base();
    auto const& interop_profile = *base.profiles()[1];
    BOOST_TEST_REQUIRE(interop_profile.name() == "interop"sv);
    auto const read = [&](std::string_view text, bq::doc const& settings) {
        bq::doc root;
        auto const result = base.read({text, interop_profile, settings, root});
        return result ? std::expected<bq::doc, mux::error>(root)
                      : std::expected<bq::doc, mux::error>(std::unexpected(result.error()));
    };

    auto const expanded = read("a: &x p\nb: *x\n", bq::make_doc({{"dereference", "true"}}));
    BOOST_TEST_REQUIRE(expanded.has_value());
    BOOST_TEST((*expanded == bq::make_doc({{"a", "p"}, {"b", "p"}})));

    auto const kept = read("a: &x p\nb: *x\n", bq::make_doc({{"dereference", "false"}}));
    BOOST_TEST_REQUIRE(kept.has_value());
    BOOST_TEST(
        (*kept == bq::make_doc({{"a", {{bq::self, "p"}, {"$bq:a", "x"}}}, {"b", "$bq:*x"}})));

    auto const failed = read("a: &a [x, y]\nb: *a\nc: *a\n",
                             bq::make_doc({{"dereference", "true"}, {"max_entries", "8"}}));
    BOOST_TEST_REQUIRE(!failed.has_value());
    BOOST_TEST((failed.error().code == yaml::dereference_errc::entry_limit));
    BOOST_TEST(failed.error().offset == 0u);
}

BOOST_AUTO_TEST_CASE(the_yaml_base_writes_with_its_settings) {
    namespace mux = bq::format::mux;
    auto const& base = yaml::mux_base();
    auto const write = [&](bq::doc const& settings) {
        std::stringbuf buffer;
        mux::text_sink sink(buffer);
        auto const result =
            base.write({bq::make_doc({{"a", {{"", "y"}}}}), *base.profiles()[0], settings}, sink);
        return result ? std::expected<std::string, mux::error>(buffer.str())
                      : std::expected<std::string, mux::error>(std::unexpected(result.error()));
    };
    auto const text = write(
        bq::make_doc({{"indent", "4"}, {"plain_yaml11_words", "true"}, {"line_ending", "crlf"}}));
    BOOST_TEST_REQUIRE(text.has_value());
    BOOST_TEST(*text == "a:\r\n    - y\r\n");
    auto const indentless = write(bq::make_doc({{"indentless_sequences", "true"}}));
    BOOST_TEST_REQUIRE(indentless.has_value());
    BOOST_TEST(*indentless == "a:\n- \"y\"\n");

    auto const invalid = write(bq::make_doc({{"indent", "0"}}));
    BOOST_TEST_REQUIRE(!invalid.has_value());
    BOOST_TEST((invalid.error().code == yaml::write_errc::invalid_option));
    BOOST_TEST(bq::test::matches_only(invalid.error().code, bq::format::errc::invalid_value));
    BOOST_TEST(invalid.error().offset == 0u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_writes_a_sequence_of_plain_scalars_on_one_line, Tree,
                              documents) {
    auto const native_tree = bq::make_tree<Tree>({{"a", {{"", "x"}, {"", "yz"}}}});
    auto const interop_tree =
        bq::make_tree<Tree>({{"a", {{bq::self, "$bq:[]"}, {"", "x"}, {"", "yz"}}}});
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.flow_width = 7}) == "a: [x, yz]\n");
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.flow_width = 6}) ==
               "a:\n  - x\n  - yz\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_writes_at_the_root_and_after_a_dash, Tree, documents) {
    auto const native_root = bq::make_tree<Tree>({{"", "x"}, {"", "w"}});
    auto const interop_root = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", "x"}, {"", "w"}});
    BOOST_TEST(both_profiles(native_root, interop_root, {.flow_width = 6}) == "[x, w]\n");
    auto const native_nested = bq::make_tree<Tree>({{"", {{"", "x"}, {"", "w"}}}, {"", "z"}});
    auto const interop_nested = bq::make_tree<Tree>(
        {{bq::self, "$bq:[]"}, {"", {{bq::self, "$bq:[]"}, {"", "x"}, {"", "w"}}}, {"", "z"}});
    BOOST_TEST(both_profiles(native_nested, interop_nested, {.flow_width = 6}) ==
               "- [x, w]\n- z\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_keeps_a_sequence_with_a_non_plain_element_in_block, Tree,
                              documents) {
    for (auto const element : {"true"sv, "1"sv, "a b "sv, "a,b"sv, ""sv}) {
        auto const native_tree = bq::make_tree<Tree>({{"", "x"}, {"", std::string(element)}});
        auto const text = round_trip(native_tree, native, {.flow_width = 80});
        BOOST_TEST(!text.starts_with('['), text);
    }
    auto const long_word = bq::make_tree<Tree>({{"", "abcd"}});
    BOOST_TEST(both_profiles(long_word, bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", "abcd"}}),
                             {.max_plain_size = 3, .flow_width = 80}) == "- \"abcd\"\n");
    BOOST_TEST(round_trip(long_word, native, {.text_limit = 3, .flow_width = 80}) ==
               "- !!binary YWJjZA\n");
    auto const typed = bq::make_tree<Tree>(
        {{bq::self, "$bq:[]"}, {"", "x"}, {"", {{bq::self, "1"}, {"$bq:t", "int"}}}});
    BOOST_TEST(round_trip(typed, interop, {.flow_width = 80}) == "- x\n- 1\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_keeps_a_tagged_or_anchored_sequence_in_block, Tree,
                              documents) {
    auto const tagged = bq::make_tree<Tree>({{"a", {{bq::self, "$bq:[!e]"}, {"", "x"}}}});
    BOOST_TEST(round_trip(tagged, interop, {.flow_width = 80}) == "a: !e\n  - x\n");
    auto const anchored = bq::make_tree<Tree>({{"a", {{bq::self, "$bq:[]&s"}, {"", "x"}}}});
    BOOST_TEST(round_trip(anchored, interop, {.flow_width = 80}) == "a: &s\n  - x\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_keeps_the_items_sequence_of_native_in_block, Tree,
                              documents) {
    auto const items = bq::make_tree<Tree>({{"k", "a"}, {"k", "b"}});
    BOOST_TEST(round_trip(items, native, {.flow_width = 80}) ==
               "\"$key\": k\n\"$items\":\n  - a\n  - b\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_keeps_empty_sequences_and_mappings_as_before, Tree,
                              documents) {
    auto const empty = bq::make_tree<Tree>({{"a", {{bq::self, "$bq:[]"}}}});
    BOOST_TEST(round_trip(empty, interop, {.flow_width = 80}) == "a: []\n");
    auto const mapping = bq::make_tree<Tree>({{"a", "x"}, {"b", "z"}});
    BOOST_TEST(both_profiles(mapping, {.flow_width = 80}) == "a: x\nb: z\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_counts_the_smallest_elements_exactly, Tree, documents) {
    auto const native_tree = bq::make_tree<Tree>({{"", "a"}, {"", "b"}, {"", "c"}});
    auto const interop_tree =
        bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", "a"}, {"", "b"}, {"", "c"}});
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.flow_width = 9}) == "[a, b, c]\n");
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.flow_width = 8}) == "- a\n- b\n- c\n");
}

#if BQ_TEST_UNREADABLE_PAYLOADS
// The block writer fails at its first line break, so only the flow check could read the large
// Payloads.
BOOST_AUTO_TEST_CASE(flow_width_rejects_many_or_large_payloads_without_reading_them) {
    bq::test::unreadable_bytes const large(std::size_t{1} << 20);
    for (std::size_t const count : {std::size_t{1}, std::size_t{10}, std::size_t{40}}) {
        for (auto const descriptor : {""sv, "$bq:[]"sv}) {
            auto const tree = bq::test::sequence_of_unreadable(large, count, "a", descriptor);
            std::string text(1, '.');
            auto const result = descriptor.empty()
                                    ? bq::yaml.write(tree, text, native, {.flow_width = 100})
                                    : bq::yaml.write(tree, text, interop, {.flow_width = 100});
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST((yaml::write_errc::sink_full == result.error().code), count);
        }
    }
}
#endif

BOOST_AUTO_TEST_SUITE_END()
