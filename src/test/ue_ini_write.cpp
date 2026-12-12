#include <bq/doc.hpp>
#include <bq/format/ue_ini.hpp>
#include <bq/make_tree.hpp>

#include "ue_ini_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::ue_ini::write_text;

template <class Tree>
std::string ini_text(Tree const& tree) {
    auto const text = write_text(tree);
    BOOST_TEST_REQUIRE(text.has_value());
    return *text;
}

template <class Tree>
bool round_trips(Tree const& tree) {
    auto const text = ini_text(tree);
    auto const result = bq::ue_ini.read<Tree>(text);
    if (!result.has_value() || *result != tree) {
        BOOST_TEST_MESSAGE("read differs from\n" << text);
        return false;
    }
    return true;
}

template <class Tree>
bool fails_with(Tree const& tree, bq::format::ue_ini::write_errc errc, void const* failed_tree) {
    auto const result = write_text(tree);
    if (result.has_value()) {
        BOOST_TEST_MESSAGE("writes\n" << *result);
        return false;
    }
    BOOST_TEST_MESSAGE("error " << result.error().code.message());
    return result.error().code == errc && result.error().tree == failed_tree &&
           result.error().offset == 0;
}

template <class Tree>
Tree one_line(std::string_view value) {
    return bq::make_tree<Tree>({{"S", {{"K", value}}}});
}

using value_and_line = std::pair<std::string_view, std::string_view>;

std::initializer_list<value_and_line> const engine_quoting_cases = {
    {"\"a\"", R"("\"a\"")"}, {"a\\", R"("a\\")"},       {"a//b", R"("a//b")"}, {"{a", R"("{a")"},
    {"a}", R"("a}")"},       {"(A=x){", R"("(A=x){")"}, {" a", R"(" a")"},     {"a ", R"("a ")"},
    {"a\nb", R"("a\nb")"},   {"a\rb", R"("a\rb")"},
};

std::initializer_list<value_and_line> const added_quoting_cases = {
    {"\ta", R"("\ta")"},
    {"a\t", R"("a\t")"},
    {"a\v", R"("a\013")"},
    {"\fa", R"("\014a")"},
    {"\xC2\xA0"
     "a",
     "\"\xC2\xA0"
     "a\""},
    {"a\xE3\x80\x80", "\"a\xE3\x80\x80\""},
    {"\xC2\x85"
     "a",
     "\"\xC2\x85"
     "a\""},
    {"a\xE2\x80\xA9", "\"a\xE2\x80\xA9\""},
    {"a\0b"sv, R"("a\000b")"},
    {"a\x01"
     "b",
     R"("a\001b")"},
    {"a\x1F", R"("a\037")"},
    {"a\x7F", R"("a\177")"},
    {"a\xED\xA0\x80", R"("a\uD800")"},
    {"\xED\xBF\xBF"
     "a",
     R"("\uDFFFa")"},
    {"a\xEF\xBF\xBE", R"("a\uFFFE")"},
    {"a\xEF\xBF\xBF", R"("a\uFFFF")"},
};

std::initializer_list<std::string_view> const raw_values = {
    "(A=\"x//y\")",
    "(A=\"{\")",
    "a\"b",
    "a\"b//c",
    "a\\b",
    "a\tb",
    "a\xC2\xA0"
    "b",
    "(Name=\"Q\\\"{\")",
    "\xE2\x82\xAC",
    "a|b; c=d",
};

std::initializer_list<value_and_line> const escape_cases = {
    {" \\\"\n\r\t", R"(" \\\"\n\r\t")"},
    {" \x01"
     "1",
     R"(" \0011")"},
    {" \0"
     "7"sv,
     R"(" \0007")"},
    {" \x7F"
     "0",
     R"(" \1770")"},
    {" \xED\xA0\xBD"
     "x",
     R"(" \uD83Dx")"},
    {" 😀", "\" 😀\""},
};

std::initializer_list<std::string_view> const rejected_names = {
    "a\rb",
    "a\nb",
    "a\0b"sv,
    "a\"b",
    "a{b",
    "a}b",
    "a//b",
    "a\xED\xA0\x80",
    "\xED\xBF\xBF"
    "a",
    "a\xEF\xBF\xBE",
    "a\xEF\xBF\xBF",
};

std::initializer_list<std::string_view> const rejected_keys = {
    "a=b",
    ";K",
    "[K",
    " K",
    "K ",
    "\tK",
    "K\t",
    "\vK",
    "K\f",
    "\xC2\xA0"
    "K",
    "K\xE3\x80\x80",
    "\xC2\x85"
    "K",
    "K\xE2\x80\xA8",
};

std::initializer_list<std::string_view> const accepted_names = {
    "",
    " S ",
    "\tS\t",
    "a]b",
    "[S]",
    ";S",
    "a=b",
    "a/b/",
    "/a",
    "a\\",
    "a\tb",
    "a\x01"
    "b",
    "a\x7F",
    "\xC2\xA0"
    "S\xE3\x80\x80",
    "Level:Persistent.Actor_1 MyActor",
    "\xEF\xBF\xBD\xF0\x9F\x98\x80",
};

std::initializer_list<std::string_view> const accepted_keys = {
    "",
    "a b",
    "a;b",
    "a[b",
    "K]",
    "a/",
    "/a",
    "a\\",
    "\\",
    "a\tb",
    "a\x01"
    "b",
    "a\xC2\xA0"
    "b",
    "~!Paths",
    "X[0]",
    "\xEF\xBF\xBD\xF0\x9F\x98\x80",
};

template <class Tree>
Tree const& first_child(Tree const& tree) {
    return tree.children().begin()->second;
}

} // namespace

BOOST_AUTO_TEST_SUITE(ue_ini_write)

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_root_writes_nothing, Tree, documents) {
    BOOST_TEST(ini_text(Tree()) == "");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_section_is_a_header_its_lines_and_a_blank_line, Tree, documents) {
    BOOST_TEST(ini_text(bq::make_tree<Tree>({{"S", {{"+Paths", "a"}, {"+Paths", "b"}}}})) ==
               "[S]\n+Paths=a\n+Paths=b\n\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(sections_are_written_in_order, Tree, documents) {
    BOOST_TEST(
        ini_text(bq::make_tree<Tree>({{"B", {{"K", "1"}}}, {"A", {{"!K", "ClearArray"}}}})) ==
        "[B]\nK=1\n\n[A]\n!K=ClearArray\n\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_section_is_its_header_and_a_blank_line, Tree, documents) {
    BOOST_TEST(ini_text(bq::make_tree<Tree>({{"Empty", {}}, {"S", {{"K", "V"}}}})) ==
               "[Empty]\n\n[S]\nK=V\n\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_empty_key_and_the_empty_value_are_written, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"S", {{"", "V"}, {"K", ""}}}});
    BOOST_TEST(ini_text(tree) == "[S]\n=V\nK=\n\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(sections_equal_under_case_folding_are_written_as_is, Tree,
                              documents) {
    BOOST_TEST(ini_text(bq::make_tree<Tree>({{"A", {{"K", "1"}}}, {"a", {{"K", "2"}}}})) ==
               "[A]\nK=1\n\n[a]\nK=2\n\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(utf8_in_names_keys_and_values_is_written_as_is, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"Café", {{"Ключ", "値 😀"}}}});
    BOOST_TEST(ini_text(tree) == "[Café]\nКлюч=値 😀\n\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(written_documents_read_back_equal, Tree, documents) {
    BOOST_TEST(round_trips(bq::make_tree<Tree>({
        {"/Script/Engine.Engine",
         {{"+ActiveClassRedirects", "(OldClassName=\"A\",NewClassName=\"B\")"},
          {"~!Paths", "ClearArray"},
          {"X[0]", "a|b; c=d"},
          {"Tab", "a\tb"}}},
        {"Level:Persistent.Actor_1 MyActor", {{"@A", "1"}}},
        {"", {}},
        {"a]b", {{"K", "V"}}},
    })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_root_payload_is_an_invalid_value, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "p"}, {"S", {{"K", "V"}}}});
    BOOST_TEST(fails_with(tree, bq::format::ue_ini::write_errc::invalid_value, &tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_section_payload_is_an_invalid_value, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"S", {{bq::self, "p"}, {"K", "V"}}}});
    BOOST_TEST(fails_with(tree, bq::format::ue_ini::write_errc::invalid_value, &first_child(tree)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_line_with_children_is_an_invalid_value, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"S", {{"K", {{"x", "y"}}}}}});
    BOOST_TEST(fails_with(tree, bq::format::ue_ini::write_errc::invalid_value,
                          &first_child(first_child(tree))));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ill_formed_utf8_is_invalid_text, Tree, documents) {
    using bq::format::ue_ini::write_errc;
    auto const in_value = bq::make_tree<Tree>({{"S", {{"K", "a\xC3"sv}}}});
    BOOST_TEST(fails_with(in_value, write_errc::invalid_text, &first_child(first_child(in_value))));
    auto const in_name = bq::make_tree<Tree>({{"S\xFF"sv, {{"K", "V"}}}});
    BOOST_TEST(fails_with(in_name, write_errc::invalid_text, &first_child(in_name)));
    auto const in_key = bq::make_tree<Tree>({{"S", {{"K\x80"sv, "V"}}}});
    BOOST_TEST(fails_with(in_key, write_errc::invalid_text, &first_child(first_child(in_key))));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_surrogate_pair_in_separate_three_byte_forms_is_invalid_text, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({{"S", {{"K", "\xED\xA0\xBD\xED\xB8\x80"sv}}}});
    BOOST_TEST(fails_with(tree, bq::format::ue_ini::write_errc::invalid_text,
                          &first_child(first_child(tree))));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_engine_quoting_triggers_quote_a_value, Tree, documents) {
    for (auto const& [value, line] : engine_quoting_cases) {
        BOOST_TEST(ini_text(one_line<Tree>(value)) == "[S]\nK=" + std::string(line) + "\n\n",
                   value);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(values_with_characters_that_read_back_differently_are_quoted, Tree,
                              documents) {
    for (auto const& [value, line] : added_quoting_cases) {
        BOOST_TEST(ini_text(one_line<Tree>(value)) == "[S]\nK=" + std::string(line) + "\n\n",
                   value);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(values_without_a_trigger_are_written_raw, Tree, documents) {
    for (auto const value : raw_values) {
        BOOST_TEST(ini_text(one_line<Tree>(value)) == "[S]\nK=" + std::string(value) + "\n\n",
                   value);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(escapes_cover_every_character_that_needs_one, Tree, documents) {
    for (auto const& [value, line] : escape_cases) {
        BOOST_TEST(ini_text(one_line<Tree>(value)) == "[S]\nK=" + std::string(line) + "\n\n",
                   value);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(every_value_case_reads_back_equal, Tree, documents) {
    for (auto const& cases : {engine_quoting_cases, added_quoting_cases, escape_cases}) {
        for (auto const& [value, line] : cases) {
            BOOST_TEST(round_trips(one_line<Tree>(value)), value);
        }
    }
    for (auto const value : raw_values) {
        BOOST_TEST(round_trips(one_line<Tree>(value)), value);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(canonical_text_round_trips_byte_exact, Tree, documents) {
    auto const text = "[/Script/Engine.Engine]\n"
                      "+ActiveClassRedirects=(OldClassName=\"A\",NewClassName=\"B\")\n"
                      "!Paths=ClearArray\n"
                      "K=\" padded \"\n"
                      "L=\"a\\nb\\t\\\\\\\"c\\000\\0011\\177\\uD800\"\n"
                      "M=\"x//y\"\n"
                      "N=a\"b\n"
                      "\n"
                      "[Empty]\n"
                      "\n"
                      "[Level:Persistent.Actor_1 MyActor]\n"
                      "=V\n"
                      "\n"sv;
    auto const tree = bq::ue_ini.read<Tree>(text);
    BOOST_TEST_REQUIRE(tree.has_value());
    BOOST_TEST(ini_text(*tree) == text);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(crlf_ends_every_line_with_cr_lf, Tree, documents) {
    auto const text =
        write_text(bq::make_tree<Tree>({{"Empty", {}}, {"S", {{"+Paths", "a"}, {"K", ""}}}}),
                   {.line_ending = bq::format::line_ending::crlf});
    BOOST_TEST_REQUIRE(text.has_value());
    BOOST_TEST(*text == "[Empty]\r\n\r\n[S]\r\n+Paths=a\r\nK=\r\n\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(crlf_text_reads_back_the_same, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"/Script/Engine.Engine",
         {{"+ActiveClassRedirects", "(OldClassName=\"A\",NewClassName=\"B\")"},
          {"Multiline", "a\r\nb\rc\nd"},
          {"Padded", " x "},
          {"", ""}}},
        {"", {}},
        {"Empty", {}},
    });
    auto const text = write_text(tree, {.line_ending = bq::format::line_ending::crlf});
    BOOST_TEST_REQUIRE(text.has_value());
    auto const back = bq::ue_ini.read<Tree>(*text);
    BOOST_TEST((back.has_value() && *back == tree), "read back from:\n" << *text);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_full_fixed_buffer_reports_the_bytes_written, Tree, documents) {
    std::array<char, 8> out{};
    auto const result = bq::ue_ini.write(bq::make_tree<Tree>({{"S", {{"Key", "Value"}}}}), out);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::format::ue_ini::write_errc::sink_full));
    BOOST_TEST(result.error().offset == 8u);
    BOOST_TEST(result.error().tree == nullptr);
    BOOST_TEST(std::string_view(out.data(), out.size()) == "[S]\nKey=");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_section_name_that_would_not_read_back_is_an_invalid_value, Tree,
                              documents) {
    for (auto const name : rejected_names) {
        auto const tree = bq::make_tree<Tree>({{"S", {}}, {name, {{"K", "V"}}}});
        BOOST_TEST(fails_with(tree, bq::format::ue_ini::write_errc::invalid_value,
                              &std::next(tree.children().begin())->second),
                   name);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_that_would_not_read_back_is_an_invalid_value, Tree, documents) {
    for (auto const& keys : {rejected_names, rejected_keys}) {
        for (auto const key : keys) {
            auto const tree = bq::make_tree<Tree>({{"S", {{"K", "V"}, {key, "V"}}}});
            BOOST_TEST(fails_with(tree, bq::format::ue_ini::write_errc::invalid_value,
                                  &std::next(first_child(tree).children().begin())->second),
                       key);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(every_accepted_name_and_key_reads_back_equal, Tree, documents) {
    for (auto const name : accepted_names) {
        BOOST_TEST(round_trips(bq::make_tree<Tree>({{name, {{"K", "V"}}}})), name);
    }
    for (auto const key : accepted_keys) {
        BOOST_TEST(round_trips(bq::make_tree<Tree>({{"S", {{key, "V"}, {key, ""}, {key, " v"}}}})),
                   key);
    }
}

BOOST_AUTO_TEST_SUITE_END()
