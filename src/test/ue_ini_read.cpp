#include <bq/doc.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/ue_ini.hpp>
#include <bq/make_tree.hpp>

#include "support.hpp"
#include "ue_ini_support.hpp"

#include <boost/test/unit_test.hpp>

#include <bit>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace {

using namespace std::string_literals;
using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::ue_ini::reads_as;
using bq::test::ue_ini::utf16;

template <class Tree>
bool fails_at(std::string_view text, std::size_t offset, std::size_t line,
              bq::format::ue_ini::read_options options) {
    auto const result = bq::ue_ini.read<Tree>(text, options);
    if (result.has_value()) {
        return false;
    }
    auto const& error = result.error();
    BOOST_TEST_MESSAGE("error " << error.code.message() << " at " << error.offset << " "
                                << error.line << ":" << error.column);
    return error == bq::format::ue_ini::read_error{
                        {bq::format::ue_ini::read_errc::entry_limit, offset}, line, 1};
}

template <class Tree>
Tree one_section(std::string_view key, std::string_view value) {
    return bq::make_tree<Tree>({{"S", {{key, value}}}});
}

// One Profile (Interop): it may be named; the Native Profile does not compile.
template <class Profile>
concept reads_and_writes_with =
    requires(bq::doc const& tree, std::span<char> out, Profile profile) {
        bq::ue_ini.read(std::string_view(), profile);
        bq::ue_ini.write(tree, out, profile);
    };

static_assert(reads_and_writes_with<bq::profile::interop_t>);
static_assert(!reads_and_writes_with<bq::profile::native_t>);

} // namespace

BOOST_AUTO_TEST_SUITE(ue_ini_read)

BOOST_AUTO_TEST_CASE(the_interop_profile_can_be_named) {
    BOOST_TEST((bq::ue_ini.read("[S]\nK=V", bq::profile::interop).value() ==
                bq::make_doc({{"S", {{"K", "V"}}}})));
}

BOOST_AUTO_TEST_CASE(a_string_literal_reads) {
    BOOST_TEST((bq::ue_ini.read("[S]\nK=V").value() == bq::make_doc({{"S", {{"K", "V"}}}})));
}

BOOST_AUTO_TEST_CASE(a_character_array_without_a_trailing_nul_loses_nothing) {
    char const text[] = {'[', 'S', ']', '\n', 'K', '=', 'V'};
    BOOST_TEST((bq::ue_ini.read(text).value() == bq::make_doc({{"S", {{"K", "V"}}}})));
}

BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_and_reaches_every_entry) {
    auto const text = "[a section name too long for the small string buffer]\n"
                      "K=a payload too long for the inline buffer of the tree\n"sv;
    bq::test::counting_resource counting;
    std::pmr::monotonic_buffer_resource arena(&counting);
    std::pmr::polymorphic_allocator<> const allocator(&arena);
    std::optional<bq::test::pmr_doc> result;
    result = bq::ue_ini.read<bq::test::pmr_doc>(text, {}, allocator).value();
    BOOST_TEST((bq::ue_ini.read<bq::test::pmr_doc>(text, allocator).value() == *result));
    BOOST_TEST(!counting.allocations.empty());
    BOOST_TEST(result->get_allocator().resource() == &arena);
    auto const& [name, section] = *result->children().begin();
    BOOST_TEST(name.get_allocator().resource() == &arena);
    BOOST_TEST(section.get_allocator().resource() == &arena);
    BOOST_TEST(
        (*result == bq::make_tree<bq::test::pmr_doc>(
                        {{"a section name too long for the small string buffer",
                          {{"K", "a payload too long for the inline buffer of the tree"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(max_entries_counts_the_root_new_sections_and_lines, Tree, documents) {
    auto const text = "; c\n[A]\nK=1\n\n[a]\nL=2\n"sv;
    auto const expected = bq::make_tree<Tree>({{"A", {{"K", "1"}, {"L", "2"}}}});
    BOOST_TEST((bq::ue_ini.read<Tree>(text, {.max_entries = 4}).value() == expected));
    BOOST_TEST(fails_at<Tree>(text, 17, 6, {.max_entries = 3}));
    BOOST_TEST(fails_at<Tree>(text, 4, 2, {.max_entries = 1}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(error_lines_count_physical_lines_in_every_line_break_style, Tree,
                              documents) {
    BOOST_TEST(fails_at<Tree>("; c\r\n[A]\r\nK=1\r\n\r\n[a]\r\nL=2", 22, 6, {.max_entries = 3}));
    BOOST_TEST(fails_at<Tree>("[S]\rK={a\r\nb}\n\rL=1", 14, 4, {.max_entries = 3}));
    BOOST_TEST(fails_at<Tree>("[S]\nK=a\\\nb\n\nL=1", 12, 5, {.max_entries = 3}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(every_line_break_style_reads_the_same, Tree, documents) {
    auto const expected = bq::make_tree<Tree>({{"S", {{"A", "1"}, {"B", "2"}}}});
    BOOST_TEST(reads_as("[S]\nA=1\nB=2\n", expected));
    BOOST_TEST(reads_as("[S]\r\nA=1\r\nB=2\r\n", expected));
    BOOST_TEST(reads_as("[S]\rA=1\rB=2\r", expected));
    BOOST_TEST(reads_as("[S]\n\rA=1\n\rB=2\n\r", expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(blank_lines_are_skipped, Tree, documents) {
    BOOST_TEST(reads_as("\n\r\n[S]\n\n\nA=1\r\n\r\n\n", one_section<Tree>("A", "1")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_unquoted_double_slash_drops_the_rest_of_the_line, Tree,
                              documents) {
    BOOST_TEST(reads_as("[S]\n// A=1\nB=2", one_section<Tree>("B", "2")));
    BOOST_TEST(reads_as("[S]\nURL=https://x", one_section<Tree>("URL", "https:")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_double_slash_inside_quotes_is_text, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=(A=\"x//y\")", one_section<Tree>("K", "(A=\"x//y\")")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(joins_after_a_comment_still_consume_lines, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=a // {\nB=2\n}\nC=3",
                        bq::make_tree<Tree>({{"S", {{"K", "a"}, {"C", "3"}}}})));
    BOOST_TEST(reads_as("[S]\nK=a // x\\\nB=2\nC=3",
                        bq::make_tree<Tree>({{"S", {{"K", "a"}, {"C", "3"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(braces_join_lines_with_spaces_and_are_removed, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK={a,\nb,\r\nc}\nL=1",
                        bq::make_tree<Tree>({{"S", {{"K", "a, b, c"}, {"L", "1"}}}})));
    BOOST_TEST(reads_as("[S]\nK=(A={x})", one_section<Tree>("K", "(A=x)")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_brace_inside_quotes_is_text, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=(A=\"{\")\nL=1",
                        bq::make_tree<Tree>({{"S", {{"K", "(A=\"{\")"}, {"L", "1"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_unmatched_closing_brace_is_text, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=a}b", one_section<Tree>("K", "a}b")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(braces_open_at_the_end_of_input_end_the_line, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK={a\nb", one_section<Tree>("K", "a b")));
    BOOST_TEST(reads_as("[S]\nK={a\n\n", one_section<Tree>("K", "a")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_backslash_before_a_line_break_joins_with_a_space, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=a\\\nb", one_section<Tree>("K", "a b")));
    BOOST_TEST(reads_as("[S]\nK=a\\\r\nb", one_section<Tree>("K", "a b")));
    BOOST_TEST(reads_as("[S]\nK=(A=\"x\\\ny\")", one_section<Tree>("K", "(A=\"x y\")")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_escaped_backslash_inside_quotes_before_a_line_break_is_no_join,
                              Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=(A=\"x\\\\\nL=1",
                        bq::make_tree<Tree>({{"S", {{"K", "(A=\"x\\\\"}, {"L", "1"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_pipe_is_text, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=a|b", one_section<Tree>("K", "a|b")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(trailing_ascii_white_space_is_trimmed, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=V\t\n", one_section<Tree>("K", "V")));
    BOOST_TEST(reads_as("[S] \t\nK=V \v\f", one_section<Tree>("K", "V")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(headers_equal_under_ascii_case_folding_merge_into_the_first, Tree,
                              documents) {
    BOOST_TEST(
        reads_as("[A]\nK=1\n[B]\nK=2\n[a]\nL=3\n",
                 bq::make_tree<Tree>({{"A", {{"K", "1"}, {"L", "3"}}}, {"B", {{"K", "2"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(header_names_are_kept_as_written, Tree, documents) {
    BOOST_TEST(reads_as("[Level:Persistent.Actor_1 MyActor]\nK=V",
                        bq::make_tree<Tree>({{"Level:Persistent.Actor_1 MyActor", {{"K", "V"}}}})));
    BOOST_TEST(reads_as("[a]b]\nK=V", bq::make_tree<Tree>({{"a]b", {{"K", "V"}}}})));
    BOOST_TEST(reads_as("[]\nK=V", bq::make_tree<Tree>({{"", {{"K", "V"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_header_without_entries_is_an_empty_section, Tree, documents) {
    auto const result = bq::ue_ini.read<Tree>("[A]\n[B]\nK=V"sv).value();
    BOOST_TEST(result.children().size() == 2u);
    BOOST_TEST(std::ranges::empty(result.children().begin()->second.children()));
    BOOST_TEST(result.children().begin()->second.payload().empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(skipped_lines_add_no_entry, Tree, documents) {
    auto const expected = one_section<Tree>("K", "V");
    BOOST_TEST(reads_as("[S]\n   \nK=V", expected));
    BOOST_TEST(reads_as("[S]\n;K=X\nK=V", expected));
    BOOST_TEST(reads_as(";METADATA=(Diff=true, UseCommands=true)\n[S]\nK=V", expected));
    BOOST_TEST(reads_as("[S]\n;METADATA=(Diff=true)\nK=V", expected));
    BOOST_TEST(reads_as("[S]\nno equals sign\nK=V", expected));
    BOOST_TEST(reads_as("[S]\n [T]\nK=V", expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(lines_before_the_first_header_are_dropped, Tree, documents) {
    BOOST_TEST(reads_as("A=1\nB=2\n[S]\nK=V", one_section<Tree>("K", "V")));
    BOOST_TEST(reads_as("A=1\n", Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keys_keep_their_tilde_and_operator, Tree, documents) {
    BOOST_TEST(reads_as("[S]\n+Paths=a\n~!Paths=ClearArray\n.X=1\n@A=2\n*A=3\n^A=4\n-X=5\nX[0]=6",
                        bq::make_tree<Tree>({{"S",
                                              {{"+Paths", "a"},
                                               {"~!Paths", "ClearArray"},
                                               {".X", "1"},
                                               {"@A", "2"},
                                               {"*A", "3"},
                                               {"^A", "4"},
                                               {"-X", "5"},
                                               {"X[0]", "6"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keys_and_values_lose_surrounding_ascii_white_space, Tree, documents) {
    BOOST_TEST(reads_as("[S]\n K = V ", one_section<Tree>("K", "V")));
    BOOST_TEST(reads_as("[S]\n\tK\t=\tV\t", one_section<Tree>("K", "V")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_line_starting_with_equals_has_the_empty_key, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=1\n=V", bq::make_tree<Tree>({{"S", {{"K", "1"}, {"", "V"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_keys_are_separate_entries_in_order, Tree, documents) {
    BOOST_TEST(reads_as(
        "[S]\n+P=a\nQ=x\n+P=b\n+P=a",
        bq::make_tree<Tree>({{"S", {{"+P", "a"}, {"Q", "x"}, {"+P", "b"}, {"+P", "a"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(values_are_the_text_after_the_first_equals_sign, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=", one_section<Tree>("K", "")));
    BOOST_TEST(reads_as("[S]\nK=a=b", one_section<Tree>("K", "a=b")));
    BOOST_TEST(reads_as("[S]\nK=(Name=\"Q\")", one_section<Tree>("K", "(Name=\"Q\")")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keys_are_compared_exactly, Tree, documents) {
    BOOST_TEST(
        reads_as("[S]\nFoo=1\nfoo=2", bq::make_tree<Tree>({{"S", {{"Foo", "1"}, {"foo", "2"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_quoted_value_ends_at_its_closing_quote, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=\"a b\"", one_section<Tree>("K", "a b")));
    BOOST_TEST(reads_as("[S]\nK=\"ab\"cd", one_section<Tree>("K", "ab")));
    BOOST_TEST(reads_as("[S]\nK=\"ab", one_section<Tree>("K", "ab")));
    BOOST_TEST(reads_as("[S]\nK=\"\"", one_section<Tree>("K", "")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(short_escapes_decode_in_a_quoted_value, Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K="a\\b\"c\'d\ne\rf\tg")",
                        one_section<Tree>("K", "a\\b\"c'd\ne\rf\tg")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_unknown_escape_keeps_both_characters, Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K="\q\z")",
                        one_section<Tree>("K", R"(\q\z)")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(octal_escapes_take_one_to_three_digits, Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K="\101")",
                        one_section<Tree>("K", "A")));
    BOOST_TEST(reads_as(R"([S]
K="\1018")",
                        one_section<Tree>("K", "A8")));
    BOOST_TEST(reads_as(R"([S]
K="\7x\12")",
                        one_section<Tree>("K", "\ax\n")));
    BOOST_TEST(reads_as(R"([S]
K="\777")",
                        one_section<Tree>("K", "ǿ")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_escaped_nul_is_kept, Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K="a\0b")",
                        one_section<Tree>("K", "a\0b"sv)));
    BOOST_TEST(reads_as(R"([S]
K="\0001")",
                        one_section<Tree>("K", "\000"
                                               "1"sv)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_hex_escape_takes_every_following_hex_digit, Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K="\x41")",
                        one_section<Tree>("K", "A")));
    BOOST_TEST(reads_as(R"([S]
K="\x0041g")",
                        one_section<Tree>("K", "Ag")));
    BOOST_TEST(reads_as(R"([S]
K="\x41FF")",
                        one_section<Tree>("K", "䇿")));
    BOOST_TEST(reads_as(R"([S]
K="\x10041")",
                        one_section<Tree>("K", "A")));
    BOOST_TEST(reads_as(R"([S]
K="\x123456789")",
                        one_section<Tree>("K", "\xEF\xBF\xBF"sv)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_hex_escape_saturates_at_the_32_bit_long_maximum_then_keeps_16_bits,
                              Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K="\x000000041")",
                        one_section<Tree>("K", "A")));
    BOOST_TEST(reads_as(R"([S]
K="\x80000041")",
                        one_section<Tree>("K", "\xEF\xBF\xBF"sv)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_hex_escape_without_a_digit_keeps_both_characters, Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K="\xg\x")",
                        one_section<Tree>("K", R"(\xg\x)")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_u_escape_takes_one_to_four_hex_digits, Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K="\u00E9")",
                        one_section<Tree>("K", "é")));
    BOOST_TEST(reads_as(R"([S]
K="\u41g\u00411")",
                        one_section<Tree>("K", "AgA1")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(escaped_surrogate_halves_join_into_one_code_point, Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K="\uD83D\uDE00")",
                        one_section<Tree>("K", "😀")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_lone_escaped_surrogate_is_stored_as_wtf8, Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K="\uD800")",
                        one_section<Tree>("K", "\xED\xA0\x80"sv)));
    BOOST_TEST(reads_as(R"([S]
K="\uDE00\uD83Dx")",
                        one_section<Tree>("K", "\xED\xB8\x80\xED\xA0\xBDx"sv)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_big_u_escape_takes_one_to_eight_hex_digits, Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K="\U0001F600")",
                        one_section<Tree>("K", "😀")));
    BOOST_TEST(reads_as(R"([S]
K="\U41\U000000411")",
                        one_section<Tree>("K", "AA1")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_big_u_escape_outside_the_code_points_gives_a_question_mark, Tree,
                              documents) {
    BOOST_TEST(reads_as(R"([S]
K="\U00110000\UD800\UFFFFFFFF")",
                        one_section<Tree>("K", "???")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(unicode_escapes_without_a_digit_keep_both_characters, Tree,
                              documents) {
    BOOST_TEST(reads_as(R"([S]
K="\u\Ug")",
                        one_section<Tree>("K", R"(\u\Ug)")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(comments_and_braces_inside_a_quoted_value_are_text, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=\"a//b {c} d\"", one_section<Tree>("K", "a//b {c} d")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(escapes_outside_a_leading_quote_are_raw_text, Tree, documents) {
    BOOST_TEST(reads_as(R"([S]
K=a"\n")",
                        one_section<Tree>("K", R"(a"\n")")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(utf8_with_and_without_a_bom_read_the_same, Tree, documents) {
    BOOST_TEST(reads_as("\xEF\xBB\xBF[S]\nK=V", one_section<Tree>("K", "V")));
    BOOST_TEST(reads_as("[S]\nK=V", one_section<Tree>("K", "V")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(utf16_with_a_bom_reads_as_the_utf8_text, Tree, documents) {
    auto const text = "[S]\r\nK=V\r\nL=\"x\"\r\n"sv;
    auto const expected = bq::make_tree<Tree>({{"S", {{"K", "V"}, {"L", "x"}}}});
    BOOST_TEST(reads_as(utf16(text, std::endian::little), expected));
    BOOST_TEST(reads_as(utf16(text, std::endian::big), expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(utf16_units_become_utf8, Tree, documents) {
    BOOST_TEST(reads_as(utf16("[S]\nK=", std::endian::little) + "\xE9\x00\xAC\x20"s,
                        one_section<Tree>("K", "é€")));
    BOOST_TEST(reads_as(utf16("[S]\nK=", std::endian::big) + "\x00\xE9\x20\xAC"s,
                        one_section<Tree>("K", "é€")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_utf16_surrogate_pair_joins_into_one_code_point, Tree, documents) {
    BOOST_TEST(reads_as(utf16("[S]\nK=", std::endian::little) + "\x3D\xD8\x00\xDE"s,
                        one_section<Tree>("K", "😀")));
    BOOST_TEST(reads_as(utf16("[S]\nK=", std::endian::big) + "\xD8\x3D\xDE\x00"s,
                        one_section<Tree>("K", "😀")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_lone_utf16_surrogate_is_stored_as_wtf8, Tree, documents) {
    BOOST_TEST(reads_as(utf16("[S]\nK=", std::endian::little) + "\x3D\xD8x\x00"s,
                        one_section<Tree>("K", "\xED\xA0\xBDx"sv)));
    BOOST_TEST(reads_as(utf16("[S]\nK=", std::endian::little) + "\x00\xDE\x3D\xD8"s,
                        one_section<Tree>("K", "\xED\xB8\x80\xED\xA0\xBD"sv)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_utf16_bom_with_an_odd_size_reads_as_utf8, Tree, documents) {
    BOOST_TEST(reads_as("\xFF\xFE\n[S]\nK=V\n"sv, one_section<Tree>("K", "V")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(utf16_without_a_bom_reads_as_utf8, Tree, documents) {
    auto const text = utf16("[S]\nK=V", std::endian::little).substr(2);
    BOOST_TEST(reads_as(text, bq::make_tree<Tree>({})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_stray_continuation_byte_gives_one_question_mark_each, Tree,
                              documents) {
    BOOST_TEST(reads_as("[S]\nK=a\x80\xBF"
                        "b"sv,
                        one_section<Tree>("K", "a??b")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_bad_trailing_byte_is_consumed_with_its_sequence, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=\xC3\x41"
                        "b"sv,
                        one_section<Tree>("K", "?b")));
    BOOST_TEST(reads_as("[S]\nK=\xE2\x82\x41"
                        "b"sv,
                        one_section<Tree>("K", "?b")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_sequence_cut_by_the_end_of_input_gives_one_question_mark, Tree,
                              documents) {
    BOOST_TEST(reads_as("[S]\nK=a\xE2\x82"sv, one_section<Tree>("K", "a?")));
    BOOST_TEST(reads_as("[S]\nK=a\xF0\x9F\x98"sv, one_section<Tree>("K", "a?")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(overlong_forms_give_one_question_mark_each, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=\xC0\xAF\xC1\xBF\xE0\x80\xAF\xE0\x9F\xBF\xF0\x80\x80\xAF"
                        "\xF0\x8F\xBF\xBFx"sv,
                        one_section<Tree>("K", "??????x")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(utf8_surrogates_give_one_question_mark_per_sequence, Tree,
                              documents) {
    BOOST_TEST(reads_as("[S]\nK=\xED\xA0\x80x\xED\xA0\xBD\xED\xB8\x80"
                        "y"sv,
                        one_section<Tree>("K", "?x??y")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(u_fffe_and_u_ffff_give_a_question_mark, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=\xEF\xBF\xBE\xEF\xBF\xBF\xEF\xBF\xBD"sv,
                        one_section<Tree>("K", "??\xEF\xBF\xBD")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(code_points_above_u_10ffff_give_a_question_mark_after_four_bytes,
                              Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=\xF4\x90\x80\x80\xF5\x80\x80\x80\xF7\xBF\xBF\xBF\xF4\x8F\xBF\xBF"sv,
                        one_section<Tree>("K", "???\xF4\x8F\xBF\xBF")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(five_and_six_byte_leads_give_one_question_mark, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=\xF8\x88\x80\x80\x80x\xFC\x84\x80\x80\x80\x80y"sv,
                        one_section<Tree>("K", "?x?y")));
    BOOST_TEST(reads_as("[S]\nK=\xFB\x80\x41\x42\x43\x44\x45"sv, one_section<Tree>("K", "?BCDE")));
    BOOST_TEST(reads_as("[S]\nK=\xFF\x41\x42\x43\x44\x45\x46"sv, one_section<Tree>("K", "?BCDEF")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_raw_nul_in_a_value_is_kept, Tree, documents) {
    BOOST_TEST(reads_as("[S]\nK=a\0b"sv, one_section<Tree>("K", "a\0b"sv)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(error_offsets_count_input_bytes, Tree, documents) {
    auto const text = "[A]\nK=1\n"sv;
    BOOST_TEST(fails_at<Tree>("\xEF\xBB\xBF"s + std::string(text), 7, 2, {.max_entries = 2}));
    BOOST_TEST(fails_at<Tree>(utf16(text, std::endian::little), 10, 2, {.max_entries = 2}));
    BOOST_TEST(fails_at<Tree>(utf16(text, std::endian::big), 10, 2, {.max_entries = 2}));
    BOOST_TEST(fails_at<Tree>(utf16("[A]\n", std::endian::little) + "\x3D\xD8\x00\xDE\n\x00"s +
                                  utf16("K=1", std::endian::little).substr(2),
                              16, 3, {.max_entries = 2}));
    BOOST_TEST(fails_at<Tree>("[\xC3\x41]\nK=1"sv, 5, 2, {.max_entries = 2}));
}

BOOST_AUTO_TEST_CASE(a_utf16_character_array_loses_its_last_nul_and_reads_as_utf8) {
    char const text[] = {'\xFF', '\xFE', '[', 0, 'S', 0, ']', 0, '\n', 0, 'K', 0, '=', 0, 'V', 0};
    BOOST_TEST((bq::ue_ini.read(text).value() == bq::make_doc({})));
    BOOST_TEST((bq::ue_ini.read(std::span(text)).value() == bq::make_doc({{"S", {{"K", "V"}}}})));
}

BOOST_AUTO_TEST_SUITE_END()
