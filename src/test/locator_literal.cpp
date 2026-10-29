#include <bq/ordered_multimap.hpp>
#include <bq/path.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace bq::literals;
using bq::test::config_tree;
using bq::test::fails_with;

template <class T>
using string_ordered_map = bq::ordered_map<std::string, T>;

config_tree make_config_sample() {
    config_tree root(0);
    auto& net = root.children().emplace_back("net", 1).second;
    net.children().emplace_back("timeout", 30);
    root.children().emplace_back("item", 10);
    root.children().emplace_back("log", 2);
    root.children().emplace_back("item", 11);
    root.children().emplace_back("item", 12);
    return root;
}

config_tree make_chain_sample() {
    config_tree root(0);
    auto& a = root.children().emplace_back("a", 1).second;
    auto& b = a.children().emplace_back("b", 2).second;
    auto& c = b.children().emplace_back("c", 3).second;
    c.children().emplace_back("d", 4);
    a.children().emplace_back("a/b", 5).second.children().emplace_back("", 6);
    return root;
}

template <class Tree, class Literal>
bool resolves_like_view(Tree& root, Literal const& literal) {
    using view = Literal::view_type;
    return &root.at(literal) == &root.at(bq::locator(view(literal.text())));
}

template <class CharT>
void check_character_type(bq::locator_segment<std::basic_string_view<CharT>> path,
                          std::basic_string<CharT> first, std::basic_string<CharT> second,
                          std::basic_string<CharT> created) {
    bq::assoc_tree<std::basic_string<CharT>, int> root(0);
    auto& parent = root.children().emplace_back(first, 1).second;
    parent.children().emplace_back(second, 2);
    parent.children().emplace_back(second, 3);
    BOOST_TEST(root.at(path).payload() == 3);
    BOOST_TEST(resolves_like_view(root, path));
    root[path / bq::single(created)].payload() = 4;
    BOOST_TEST(root.at(bq::single(first) / bq::nth(second, 1) / bq::single(created)).payload() ==
               4);
    BOOST_TEST(root.erase(path));
    BOOST_TEST(parent.children().size() == 1);
}

static_assert(std::is_same_v<decltype("a"_loc), bq::locator_segment<std::string_view>>);
static_assert(std::is_same_v<decltype(L"a"_loc), bq::locator_segment<std::wstring_view>>);
static_assert(std::is_same_v<decltype(u8"a"_loc), bq::locator_segment<std::u8string_view>>);
static_assert(std::is_same_v<decltype(u"a"_loc), bq::locator_segment<std::u16string_view>>);
static_assert(std::is_same_v<decltype(U"a"_loc), bq::locator_segment<std::u32string_view>>);

constexpr auto narrow = "users/alice"_loc;
constexpr auto wide = L"users/alice"_loc;
constexpr auto utf8 = u8"users/alice"_loc;
constexpr auto utf16 = u"users/alice"_loc;
constexpr auto utf32 = U"users/alice"_loc;
static_assert(narrow.text() == "users/alice");
static_assert(wide.text() == L"users/alice");
static_assert(utf8.text() == u8"users/alice");
static_assert(utf16.text() == u"users/alice");
static_assert(utf32.text() == U"users/alice");

constexpr auto empty = ""_loc;
static_assert(empty.text().empty());
static_assert("/"_loc.text() == "/");
static_assert("//key/"_loc.text() == "//key/");
static_assert("net/#"_loc.text() == "net/#");
static_assert("#1/#-1"_loc.text() == "#1/#-1");

static_assert("key/key#/key#0/key#-3/$0/$-1"_loc.text() == "key/key#/key#0/key#-3/$0/$-1");
static_assert("$0002/item#-0/$-0/$00000000000000000000000009223372036854775807"_loc.text() ==
              "$0002/item#-0/$-0/$00000000000000000000000009223372036854775807");
static_assert("$9223372036854775807/$-9223372036854775808/k#-9223372036854775808"_loc.text() ==
              "$9223372036854775807/$-9223372036854775808/k#-9223372036854775808");

static_assert("~0~1~2~3"_loc.text() == "~0~1~2~3");
static_assert("a~1b/~01/~20#1/x~3y#"_loc.text() == "a~1b/~01/~20#1/x~3y#");
static_assert("a-key-long-enough-to-leave-small-buffers~1~0~2~3/k~0#2"_loc.text() ==
              "a-key-long-enough-to-leave-small-buffers~1~0~2~3/k~0#2");
static_assert(L"a-key-long-enough-to-leave-small-buffers~1~0~2~3#-1"_loc.text() ==
              L"a-key-long-enough-to-leave-small-buffers~1~0~2~3#-1");
static_assert(u8"caf\u00E9~2/~3#1"_loc.text() == u8"caf\u00E9~2/~3#1");
static_assert(u"\U0001F600~1#-1"_loc.text() == u"\U0001F600~1#-1");
static_assert(U"k\u0301~0/$3"_loc.text() == U"k\u0301~0/$3");

constexpr auto embedded_null = "a\0b"_loc;
static_assert(embedded_null.text().size() == 3);
static_assert(embedded_null.text() == std::string_view("a\0b", 3));
static_assert("\0/\0#0"_loc.text().size() == 5);

} // namespace

BOOST_AUTO_TEST_SUITE(locator_literal)

BOOST_AUTO_TEST_CASE(selectors_resolve_like_explicit_view_locators) {
    auto root = make_config_sample();
    BOOST_TEST(root.at("log"_loc).payload() == 2);
    BOOST_TEST(root.at("item#1"_loc).payload() == 11);
    BOOST_TEST(root.at("$-5"_loc).payload() == 1);
    BOOST_TEST(resolves_like_view(root, "log"_loc));
    BOOST_TEST(resolves_like_view(root, "item#"_loc));
    BOOST_TEST(resolves_like_view(root, "item#-1"_loc));
    BOOST_TEST(resolves_like_view(root, "item#0002"_loc));
    BOOST_TEST(resolves_like_view(root, "$2"_loc));
    BOOST_TEST(resolves_like_view(root, "$-0"_loc));
    BOOST_TEST(resolves_like_view(root, "net/timeout"_loc));
}

BOOST_AUTO_TEST_CASE(escaped_keys_resolve_like_explicit_view_locators) {
    config_tree root(0);
    std::string const long_key = "a-key-long-enough-to-leave-small-buffers/~$#";
    for (auto [key, payload] : {std::pair<std::string, int>{"a/b", 1},
                                {"~1", 2},
                                {"$0", 3},
                                {"x#y", 4},
                                {"x#y", 5},
                                {long_key, 6}}) {
        root.children().emplace_back(key, payload);
    }
    BOOST_TEST(root.at("a~1b"_loc).payload() == 1);
    BOOST_TEST(root.at("~01"_loc).payload() == 2);
    BOOST_TEST(root.at("~20"_loc).payload() == 3);
    BOOST_TEST(root.at("x~3y#1"_loc).payload() == 5);
    BOOST_TEST(root.at("a-key-long-enough-to-leave-small-buffers~1~0~2~3"_loc).payload() == 6);
    BOOST_TEST(resolves_like_view(root, "x~3y#-2"_loc));
}

BOOST_AUTO_TEST_CASE(empty_text_and_components_select_empty_keys) {
    config_tree root(0);
    auto& blank = root.children().emplace_back("", 1).second;
    blank.children().emplace_back("", 2).second.children().emplace_back("key", 3);
    auto& net = root.children().emplace_back("net", 4).second;
    net.children().emplace_back("", 5);
    net.children().emplace_back("", 6);
    BOOST_TEST(root.at(""_loc).payload() == 1);
    BOOST_TEST(&root.at(""_loc) != &root);
    BOOST_TEST(root.at("/"_loc).payload() == 2);
    BOOST_TEST(root.at("//key"_loc).payload() == 3);
    BOOST_TEST(root.at("net/#1"_loc).payload() == 6);
    BOOST_TEST(resolves_like_view(root, "net/#"_loc));
    BOOST_TEST(fails_with([&] { (void)root.at("net/"_loc); }, 1, bq::resolution_errc::ambiguous));
}

BOOST_AUTO_TEST_CASE(embedded_nulls_are_key_content) {
    config_tree root(0);
    root.children().emplace_back(std::string("a\0b", 3), 1);
    root.children().emplace_back("a", 2);
    BOOST_TEST(root.at("a\0b"_loc).payload() == 1);
    BOOST_TEST(&root.at("a\0b"_loc) == &root.at(bq::locator(std::string_view("a\0b", 3))));
    BOOST_TEST(root.at(bq::locator("a\0b")).payload() == 2);
}

BOOST_AUTO_TEST_CASE(literals_compose_with_typed_segments_and_other_locators) {
    auto root = make_chain_sample();
    BOOST_TEST(root.at(bq::single("a") / "b/c"_loc / bq::single("d")).payload() == 4);
    BOOST_TEST(root.at("a/b"_loc / bq::single("c")).payload() == 3);
    BOOST_TEST(root.at("a"_loc / bq::locator("b/c") / "d"_loc).payload() == 4);
    BOOST_TEST(root.at(bq::path{"a"_loc, bq::any("b"), "c/d"_loc}).payload() == 4);
    BOOST_TEST(root.at("a"_loc / "a~1b"_loc / ""_loc).payload() == 6);
    static constexpr auto named = bq::single("a") / "b/c"_loc;
    BOOST_TEST(root.at(named).payload() == 3);
}

BOOST_AUTO_TEST_CASE(resolution_outcomes_still_depend_on_the_tree) {
    auto root = make_chain_sample();
    config_tree fallback(-1);
    BOOST_TEST(root.find("a/b/c"_loc) == &root.at("a/b/c"_loc));
    BOOST_TEST(root.find("a/x"_loc) == nullptr);
    BOOST_TEST(root.find("a/x"_loc, &fallback) == &fallback);
    BOOST_TEST(fails_with([&] { (void)root.at("a/x/y"_loc); }, 1, bq::resolution_errc::missing));
    BOOST_TEST(fails_with([&] { (void)root.at(bq::single("a") / "b/x/y"_loc / bq::single("z")); },
                          2, bq::resolution_errc::missing));
    BOOST_TEST(
        fails_with([&] { (void)root.at("a/b/$1"_loc); }, 2, bq::resolution_errc::out_of_range));
}

BOOST_AUTO_TEST_CASE(subscript_creates_through_literals) {
    auto root = make_chain_sample();
    root["a/b/x/y"_loc].payload() = 7;
    BOOST_TEST(
        root.at(bq::single("a") / bq::single("b") / bq::single("x") / bq::single("y")).payload() ==
        7);
    root["net/servers"_loc / bq::append("server") / "port"_loc].payload() = 80;
    root["net/servers"_loc / bq::append("server") / "port"_loc].payload() = 81;
    BOOST_TEST(root.at("net/servers/server#-1/port"_loc).payload() == 81);
    auto expected = root;
    BOOST_TEST(
        fails_with([&] { root["a/n/m"_loc / bq::nth(0)]; }, 3, bq::resolution_errc::out_of_range));
    expected.at("a"_loc).children().emplace_back("n", 0).second.children().emplace_back("m", 0);
    BOOST_TEST((root == expected));
}

BOOST_AUTO_TEST_CASE(erase_removes_the_entry_a_literal_selects) {
    auto root = make_chain_sample();
    BOOST_TEST(root.erase("a/b/c/d"_loc));
    BOOST_TEST(root.at("a/b/c"_loc).children().empty());
    BOOST_TEST(root.erase(bq::single("a") / "a~1b/"_loc));
    BOOST_TEST(root.at("a/a~1b"_loc).children().empty());
    BOOST_TEST(!root.erase("x/y"_loc));
}

BOOST_AUTO_TEST_CASE(every_character_type_resolves_in_its_matching_tree) {
    check_character_type<char>("caf\xC3\xA9~1x/k~3#1"_loc, "caf\xC3\xA9/x", "k#", "n");
    check_character_type<wchar_t>(L"\u00E9t\u00E9~0/\u4E2D#-1"_loc, L"\u00E9t\u00E9~", L"\u4E2D",
                                  L"n");
    check_character_type<char8_t>(u8"caf\u00E9~2/~3#1"_loc, u8"caf\u00E9$", u8"#", u8"n");
    check_character_type<char16_t>(u"\U0001F600ab/\U0001F600#1"_loc, u"\U0001F600ab", u"\U0001F600",
                                   u"n");
    check_character_type<char32_t>(U"\U0001F600ab/k\u0301#1"_loc, U"\U0001F600ab", U"k\u0301",
                                   U"n");
}

BOOST_AUTO_TEST_CASE(literals_resolve_create_and_erase_on_an_ordered_map) {
    using unique_tree = bq::tree<int, string_ordered_map>;
    unique_tree root(0);
    root.children().emplace_back("net", 1).first->second.children().emplace_back("a/b", 2);
    root.children().emplace_back("log", 3);
    BOOST_TEST(std::as_const(root).at("net/a~1b#-1"_loc).payload() == 2);
    BOOST_TEST(root.at("$-1"_loc).payload() == 3);
    BOOST_TEST(resolves_like_view(root, "$0/$0"_loc));
    BOOST_TEST(
        fails_with([&] { (void)root.at("log#1"_loc); }, 0, bq::resolution_errc::out_of_range));
    root["net/x/y"_loc].payload() = 4;
    BOOST_TEST(root.at(bq::single("net") / bq::single("x") / bq::single("y")).payload() == 4);
    BOOST_TEST(root.erase("net/$1"_loc));
    BOOST_TEST(root.at("net"_loc).children().size() == 1u);
}

BOOST_AUTO_TEST_SUITE_END()
