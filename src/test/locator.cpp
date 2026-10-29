#include <bq/doc.hpp>
#include <bq/ordered_multimap.hpp>
#include <bq/segment/locator.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <initializer_list>
#include <limits>
#include <memory_resource>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using bq::test::config_tree;
using bq::test::fails_with;

template <class Action>
bool syntax_error_at(Action action, std::size_t offset) {
    try {
        action();
    } catch (bq::locator_syntax_error const& error) {
        return error.offset() == offset;
    }
    return false;
}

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

using text = bq::locator_segment<std::string_view>;
using owned_text = bq::locator_segment<std::string>;
using wide_text = bq::locator_segment<std::wstring_view>;

template <class T>
using unique_forest = bq::ordered_map<std::string, T>;

template <class T>
using wide_unique_forest = bq::ordered_map<std::wstring, T>;

template <class T>
using view_unique_forest = bq::ordered_map<std::string_view, T>;

using unique_tree = bq::tree<int, unique_forest>;

using wide_tree = bq::assoc_tree<std::wstring, int>;
using pmr_tree = bq::pmr::assoc_tree<std::pmr::string, int>;

template <class Tree, class Path>
concept resolvable = requires(Tree& tree, Path const& p) {
    tree.at(p);
    tree.find(p);
    tree.find(p, nullptr);
};

template <class Tree, class Path>
concept modifiable = requires(Tree& tree, Path const& p) { tree[p]; };

template <class Tree, class Path>
concept erasable = requires(Tree& tree, Path const& p) { tree.erase(p); };

template <class Tree, class Path>
concept temporary_findable = requires(Tree&& tree, Path const& p) { std::move(tree).find(p); };

static_assert(resolvable<config_tree, text> && modifiable<config_tree, text> &&
              erasable<config_tree, text>);
static_assert(resolvable<config_tree const, owned_text>);
static_assert(resolvable<pmr_tree, text> && modifiable<pmr_tree, text>);
static_assert(resolvable<wide_tree, wide_text> && modifiable<wide_tree, wide_text>);
static_assert(!resolvable<wide_tree, text> && !modifiable<wide_tree, text>);
static_assert(!resolvable<config_tree, wide_text>);
static_assert(!resolvable<bq::test::list_tree, text> && !modifiable<bq::test::list_tree, text>);
static_assert(!resolvable<bq::test::map_tree, text> && !erasable<bq::test::map_tree, text>);
static_assert(resolvable<unique_tree, text> && modifiable<unique_tree, text> &&
              erasable<unique_tree, text>);
static_assert(resolvable<unique_tree const, owned_text>);
static_assert(!modifiable<unique_tree const, text> && !erasable<unique_tree const, text>);
static_assert(resolvable<bq::tree<int, wide_unique_forest>, wide_text>);
static_assert(!resolvable<bq::tree<int, wide_unique_forest>, text>);
static_assert(!resolvable<bq::tree<int, view_unique_forest>, text>);
static_assert(!resolvable<bq::assoc_tree<int, int>, text>);
static_assert(!resolvable<bq::assoc_tree<std::string_view, int>, text>);
static_assert(!resolvable<bq::test::list_tree, bq::path<bq::nth_segment, text>>);
static_assert(!modifiable<config_tree const, text> && !erasable<config_tree const, text>);
static_assert(!temporary_findable<config_tree, text>);
static_assert(!resolvable<config_tree, bq::path<text, bq::append_segment<>>>);
static_assert(!erasable<config_tree, bq::path<bq::prepend_segment<std::string_view>, text>>);
static_assert(modifiable<config_tree, bq::path<text, bq::append_segment<>, text>>);

template <class T>
concept locatable = requires(T&& text) { bq::locator(std::forward<T>(text)); };

static_assert(std::is_same_v<decltype(bq::locator("a")), text>);
static_assert(std::is_same_v<decltype(bq::locator(std::declval<char*>())), text>);
static_assert(std::is_same_v<decltype(bq::locator(std::declval<std::string_view>())), text>);
static_assert(std::is_same_v<decltype(bq::locator(std::declval<std::string&>())), owned_text>);
static_assert(std::is_same_v<decltype(bq::locator(std::declval<std::string>())), owned_text>);
static_assert(std::is_same_v<decltype(bq::locator(L"a")), wide_text>);
static_assert(
    std::is_same_v<decltype(bq::locator(u8"a")), bq::locator_segment<std::u8string_view>>);
static_assert(
    std::is_same_v<decltype(bq::locator(std::u32string())), bq::locator_segment<std::u32string>>);
static_assert(std::is_same_v<decltype(bq::locator(std::declval<std::pmr::u16string const&>())),
                             bq::locator_segment<std::pmr::u16string>>);
static_assert(!locatable<int>);
static_assert(!locatable<signed char const*>);
static_assert(!locatable<std::vector<char>>);
static_assert(!locatable<bq::single_segment<std::string_view>>);

config_tree with_created(config_tree root, std::initializer_list<std::string_view> paths) {
    for (auto const path : paths) {
        auto const split = path.rfind('/');
        auto& parent = split == path.npos ? root : root.at(bq::locator(path.substr(0, split)));
        parent.children().emplace_back(
            std::string(split == path.npos ? path : path.substr(split + 1)), 0);
    }
    return root;
}

unique_tree make_unique_sample() {
    unique_tree root(0);
    auto& net = root.children().emplace_back("net", 1).first->second;
    net.children().emplace_back("timeout", 30);
    net.children().emplace_back("port", 80);
    root.children().emplace_back("log", 2);
    root.children().emplace_back("item", 10);
    root.children().emplace_back("a/b", 3);
    root.children().emplace_back("~", 4);
    return root;
}

template <class CharT>
void check_character_type(std::basic_string_view<CharT> path, std::basic_string<CharT> first,
                          std::basic_string<CharT> second) {
    using tree = bq::assoc_tree<std::basic_string<CharT>, int>;
    tree root(0);
    auto& parent = root.children().emplace_back(first, 1).second;
    parent.children().emplace_back(second, 2);
    parent.children().emplace_back(second, 3);
    BOOST_TEST(root.at(bq::locator(path)).payload() == 3);
    root[bq::locator(path) / bq::locator(path.substr(0, 3))].payload() = 4;
    BOOST_TEST(root.at(bq::single(first) / bq::nth(second, 1) / bq::single(first.substr(0, 3)))
                   .payload() == 4);
    BOOST_TEST(root.erase(bq::locator(path)));
    BOOST_TEST(parent.children().size() == 1);
}

} // namespace

BOOST_AUTO_TEST_SUITE(locator)

BOOST_AUTO_TEST_CASE(a_bare_key_selects_the_single_entry_with_that_key) {
    auto root = make_config_sample();
    BOOST_TEST(&root.at(bq::locator("log")) == &root.at(bq::single("log")));
}

BOOST_AUTO_TEST_CASE(selection_operators_delegate_to_the_typed_segments) {
    auto root = make_config_sample();
    BOOST_TEST(&root.at(bq::locator("item#")) == &root.at(bq::any("item")));
    BOOST_TEST(root.at(bq::locator("item#1")).payload() == 11);
    BOOST_TEST(root.at(bq::locator("item#-1")).payload() == 12);
    BOOST_TEST(root.at(bq::locator("$2")).payload() == 2);
    BOOST_TEST(root.at(bq::locator("$-5")).payload() == 1);
    BOOST_TEST(root.at(bq::locator("item#0002")).payload() == 12);
    BOOST_TEST(root.at(bq::locator("$-0")).payload() == 1);
}

BOOST_AUTO_TEST_CASE(malformed_components_throw_a_syntax_error_at_their_offset) {
    static_assert(std::is_base_of_v<std::invalid_argument, bq::locator_syntax_error>);
    auto root = make_config_sample();
    auto const at = [&](std::string_view text) {
        return [&root, text] { (void)root.at(bq::locator(text)); };
    };
    BOOST_TEST(syntax_error_at(at("$"), 1));
    BOOST_TEST(syntax_error_at(at("$-"), 2));
    BOOST_TEST(syntax_error_at(at("net/$+1"), 5));
    BOOST_TEST(syntax_error_at(at("$ 1"), 1));
    BOOST_TEST(syntax_error_at(at("item#1x"), 6));
    BOOST_TEST(syntax_error_at(at("item#1,000"), 6));
    BOOST_TEST(syntax_error_at(at("item#--1"), 6));
    BOOST_TEST(syntax_error_at(at("item##"), 5));
    BOOST_TEST(syntax_error_at(at("item#1#2"), 6));
    BOOST_TEST(syntax_error_at(at("$1#"), 2));
    BOOST_TEST(syntax_error_at(at("$$1"), 1));
    BOOST_TEST(syntax_error_at(at("it$em"), 2));
    BOOST_TEST(syntax_error_at(at("item$#0"), 4));
    BOOST_TEST(syntax_error_at(at("item#$0"), 5));
    BOOST_TEST(syntax_error_at(at(std::string_view("$1\0", 3)), 2));
}

BOOST_AUTO_TEST_CASE(indices_cover_the_signed_range_and_reject_overflow) {
    auto root = make_config_sample();
    auto const at = [&](std::string_view text) {
        return [&root, text] { (void)root.at(bq::locator(text)); };
    };
    BOOST_TEST(fails_with(at("$9223372036854775807"), 0, bq::resolution_errc::out_of_range));
    BOOST_TEST(fails_with(at("$-9223372036854775808"), 0, bq::resolution_errc::out_of_range));
    BOOST_TEST(fails_with(at("item#-9223372036854775808"), 0, bq::resolution_errc::out_of_range));
    BOOST_TEST(syntax_error_at(at("$9223372036854775808"), 19));
    BOOST_TEST(syntax_error_at(at("$-9223372036854775809"), 20));
    BOOST_TEST(syntax_error_at(at("$99999999999999999999x"), 19));
    BOOST_TEST(root.at(bq::locator("$" + std::string(100, '0') + "1")).payload() == 10);
}

BOOST_AUTO_TEST_CASE(escaped_keys_are_decoded_once_after_operators_are_recognized) {
    config_tree root(0);
    for (auto [key, payload] : {std::pair{"a/b", 1}, {"~1", 2}, {"$0", 3}, {"x#y", 4}, {"~", 5}}) {
        root.children().emplace_back(key, payload);
    }
    root.children().emplace_back("x#y", 6);
    BOOST_TEST(root.at(bq::locator("a~1b")).payload() == 1);
    BOOST_TEST(root.at(bq::locator("~01")).payload() == 2);
    BOOST_TEST(root.at(bq::locator("~20")).payload() == 3);
    BOOST_TEST(root.at(bq::locator("x~3y#1")).payload() == 6);
    BOOST_TEST(root.at(bq::locator("~0")).payload() == 5);
    auto const at = [&](std::string_view text) {
        return [&root, text] { (void)root.at(bq::locator(text)); };
    };
    BOOST_TEST(syntax_error_at(at("a~"), 1));
    BOOST_TEST(syntax_error_at(at("ab~4"), 2));
    BOOST_TEST(syntax_error_at(at("~x#0"), 0));
    BOOST_TEST(syntax_error_at(at("a~#"), 1));
}

BOOST_AUTO_TEST_CASE(empty_components_select_empty_keys_and_never_the_tree_itself) {
    config_tree root(0);
    auto& blank = root.children().emplace_back("", 1).second;
    blank.children().emplace_back("", 2).second.children().emplace_back("key", 3);
    auto& net = root.children().emplace_back("net", 4).second;
    net.children().emplace_back("", 5);
    net.children().emplace_back("", 6);
    BOOST_TEST(root.at(bq::locator("")).payload() == 1);
    BOOST_TEST(root.at(bq::locator("/")).payload() == 2);
    BOOST_TEST(root.at(bq::locator("//key")).payload() == 3);
    BOOST_TEST(root.at(bq::locator("net/#1")).payload() == 6);
    BOOST_TEST(root.at(bq::locator("net/#-2")).payload() == 5);
    BOOST_TEST(&root.at(bq::locator("net/#")) == &root.at(bq::single("net") / bq::any("")));
    BOOST_TEST(
        fails_with([&] { (void)root.at(bq::locator("net/")); }, 1, bq::resolution_errc::ambiguous));
    BOOST_TEST(fails_with([&] { (void)root.at(bq::locator("net//")); }, 1,
                          bq::resolution_errc::ambiguous));
    BOOST_TEST(
        fails_with([&] { (void)net.at(bq::locator("")); }, 0, bq::resolution_errc::ambiguous));
}

BOOST_AUTO_TEST_CASE(locators_compose_with_typed_segments_paths_and_other_locators) {
    using namespace std::string_view_literals;
    auto root = make_chain_sample();
    BOOST_TEST(root.at(bq::single("a"sv) / bq::locator("b/c"sv) / bq::single("d"sv)).payload() ==
               4);
    BOOST_TEST(root.at(bq::locator("a/b") / bq::single("c")).payload() == 3);
    BOOST_TEST(root.at(bq::locator("a") / bq::locator("b/c") / bq::locator("d")).payload() == 4);
    BOOST_TEST(
        root.at((bq::single("a") / bq::locator("b")) / (bq::locator("c") / bq::nth(0))).payload() ==
        4);
    BOOST_TEST(root.at(bq::path{bq::locator("a"), bq::any("b"), bq::locator("c/d")}).payload() ==
               4);
}

BOOST_AUTO_TEST_CASE(failure_depth_counts_segments_as_in_the_equivalent_typed_path) {
    auto root = make_chain_sample();
    auto const fails = [&](auto const& p, std::size_t depth, bq::resolution_errc reason) {
        return fails_with([&] { (void)root.at(p); }, depth, reason);
    };
    BOOST_TEST(fails(bq::locator("a/x/y"), 1, bq::resolution_errc::missing));
    BOOST_TEST(fails(bq::single("a") / bq::locator("b/x/y") / bq::single("z"), 2,
                     bq::resolution_errc::missing));
    BOOST_TEST(fails(bq::locator("a/b") / bq::locator("c/q"), 3, bq::resolution_errc::missing));
    BOOST_TEST(fails(bq::locator("a/b") / bq::single("c") / bq::single("d") / bq::nth(0), 4,
                     bq::resolution_errc::out_of_range));
    BOOST_TEST(fails(bq::locator("a") / bq::locator("a~1b") / bq::locator("") / bq::single("x"), 3,
                     bq::resolution_errc::missing));
    BOOST_TEST(fails(bq::locator("a/a~1b/x"), 2, bq::resolution_errc::missing));
}

BOOST_AUTO_TEST_CASE(find_returns_null_or_the_fallback_but_throws_on_syntax_errors) {
    auto root = make_chain_sample();
    config_tree fallback(-1);
    BOOST_TEST(root.find(bq::locator("a/b/c")) == &root.at(bq::locator("a/b/c")));
    BOOST_TEST(root.find(bq::locator("a/x")) == nullptr);
    BOOST_TEST(root.find(bq::locator("a/x"), &fallback) == &fallback);
    static_assert(
        std::is_same_v<decltype(std::as_const(root).find(bq::locator("a"))), config_tree const*>);
    BOOST_TEST(syntax_error_at([&] { (void)root.find(bq::locator("a/b#x")); }, 4));
    BOOST_TEST(root.find(bq::locator("x/b#x")) == nullptr);
}

BOOST_AUTO_TEST_CASE(erase_removes_the_entry_from_its_actual_parent) {
    auto root = make_chain_sample();
    BOOST_TEST(root.erase(bq::locator("a/b/c/d")));
    BOOST_TEST(root.at(bq::locator("a/b/c")).children().empty());
    BOOST_TEST(root.erase(bq::single("a") / bq::locator("a~1b/")));
    BOOST_TEST(root.at(bq::locator("a/a~1b")).children().empty());
    BOOST_TEST(root.erase(bq::locator("a/b") / bq::nth(0)));
    BOOST_TEST(root.at(bq::locator("a/b")).children().empty());
    BOOST_TEST(!root.erase(bq::locator("a/b/c")));
    BOOST_TEST(!root.erase(bq::locator("x/y")));
    BOOST_TEST(root.erase(bq::locator("a")));
    BOOST_TEST(root.children().empty());
}

BOOST_AUTO_TEST_CASE(erase_delegates_a_final_selection_operator_to_its_segment) {
    config_tree root(0);
    auto& net = root.children().emplace_back("net", 1).second;
    for (auto [key, payload] : {std::pair{"host", 10}, {"port", 20}, {"host", 11}, {"host", 12}}) {
        net.children().emplace_back(key, payload);
    }
    auto const payloads = [&] {
        std::vector<int> result;
        for (auto const& [key, child] : net.children()) {
            result.push_back(child.payload());
        }
        return result;
    };
    BOOST_TEST(root.erase(bq::locator("net/host#1")));
    BOOST_TEST(payloads() == (std::vector{10, 20, 12}), boost::test_tools::per_element());
    BOOST_TEST(root.erase(bq::locator("net/$-1")));
    BOOST_TEST(payloads() == (std::vector{10, 20}), boost::test_tools::per_element());
    BOOST_TEST(root.erase(bq::locator("net/host#")));
    BOOST_TEST(payloads() == (std::vector{20}), boost::test_tools::per_element());
    BOOST_TEST(!root.erase(bq::locator("net/port#1")));
    BOOST_TEST(!root.erase(bq::locator("net/$-2")));
    BOOST_TEST(payloads() == (std::vector{20}), boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(erase_with_malformed_text_removes_nothing) {
    auto root = make_chain_sample();
    auto const original = root;
    BOOST_TEST(syntax_error_at([&] { (void)root.erase(bq::locator("a/b#x")); }, 4));
    BOOST_TEST(syntax_error_at([&] { (void)root.erase(bq::locator("a/b/$")); }, 5));
    BOOST_TEST(
        syntax_error_at([&] { (void)root.erase(bq::locator("a/b") / bq::locator("c~")); }, 1));
    BOOST_TEST((root == original));
    BOOST_TEST(!root.erase(bq::locator("x/$")));
}

BOOST_AUTO_TEST_CASE(subscript_resolves_or_creates_through_locators) {
    auto root = make_chain_sample();
    root[bq::locator("a/b/c/d")].payload() = 40;
    BOOST_TEST(
        root.at(bq::single("a") / bq::single("b") / bq::single("c") / bq::single("d")).payload() ==
        40);
    root[bq::locator("a/b/x/y")].payload() = 7;
    BOOST_TEST(root.at(bq::locator("a/b")).children().size() == 2);
    BOOST_TEST(
        root.at(bq::single("a") / bq::single("b") / bq::single("x") / bq::single("y")).payload() ==
        7);
    root[bq::locator("new~1key#") / bq::single("leaf")].payload() = 8;
    BOOST_TEST(root.at(bq::single("new/key") / bq::single("leaf")).payload() == 8);
    root[bq::single("p") / bq::locator("q") / bq::locator("") / bq::locator("r")].payload() = 9;
    BOOST_TEST(root.at(bq::locator("p/q//r")).payload() == 9);
    BOOST_TEST(root.children().size() == 3);
}

BOOST_AUTO_TEST_CASE(typed_creating_segments_compose_with_locators) {
    config_tree root(0);
    root[bq::locator("net/servers") / bq::append("server") / bq::locator("port")].payload() = 80;
    root[bq::locator("net/servers") / bq::append("server") / bq::locator("port")].payload() = 81;
    root[bq::locator("net/servers") / bq::prepend("server") / bq::locator("port/number")]
        .payload() = 79;
    BOOST_TEST(root.at(bq::locator("net/servers/server#0/port/number")).payload() == 79);
    BOOST_TEST(root.at(bq::locator("net/servers/server#1/port")).payload() == 80);
    BOOST_TEST(root.at(bq::locator("net/servers/server#-1/port")).payload() == 81);
}

BOOST_AUTO_TEST_CASE(indexed_components_never_create_and_report_their_depth) {
    auto root = make_chain_sample();
    BOOST_TEST(
        fails_with([&] { root[bq::locator("a/b/z/q#0")]; }, 3, bq::resolution_errc::missing));
    BOOST_TEST((root == with_created(make_chain_sample(), {"a/b/z"})));
    root = make_chain_sample();
    BOOST_TEST(fails_with([&] { root[bq::locator("a/z") / bq::locator("y/$0")]; }, 3,
                          bq::resolution_errc::out_of_range));
    BOOST_TEST((root == with_created(make_chain_sample(), {"a/z", "a/z/y"})));
    root = make_chain_sample();
    BOOST_TEST(
        fails_with([&] { root[bq::locator("a/b/$1")]; }, 2, bq::resolution_errc::out_of_range));
    BOOST_TEST(
        fails_with([&] { root[bq::locator("a/b/c#2/x")]; }, 2, bq::resolution_errc::out_of_range));
    BOOST_TEST((root == make_chain_sample()));
}

BOOST_AUTO_TEST_CASE(failing_suffixes_keep_the_created_prefix) {
    auto const sample = [] {
        auto root = make_chain_sample();
        root.children().emplace_back("dup", 0);
        root.children().emplace_back("dup", 0);
        return root;
    };
    auto root = sample();
    BOOST_TEST(syntax_error_at([&] { root[bq::locator("n/x/$")]; }, 5));
    BOOST_TEST((root == with_created(sample(), {"n", "n/x"})));
    root = sample();
    BOOST_TEST(syntax_error_at([&] { root[bq::locator("a/n") / bq::locator("m/k~9")]; }, 3));
    BOOST_TEST((root == with_created(sample(), {"a/n", "a/n/m"})));
    root = sample();
    BOOST_TEST(fails_with([&] { root[bq::locator("a/n/m") / bq::nth(0)]; }, 3,
                          bq::resolution_errc::out_of_range));
    BOOST_TEST((root == with_created(sample(), {"a/n", "a/n/m"})));
    root = sample();
    BOOST_TEST(fails_with([&] { root[bq::single("n") / bq::locator("m/k#1")]; }, 2,
                          bq::resolution_errc::missing));
    BOOST_TEST((root == with_created(sample(), {"n", "n/m"})));
    root = sample();
    BOOST_TEST(fails_with([&] { root[bq::locator("dup/x")]; }, 0, bq::resolution_errc::ambiguous));
    BOOST_TEST((root == sample()));
}

BOOST_AUTO_TEST_CASE(failing_locators_after_typed_creating_segments_keep_the_created_prefix) {
    auto root = make_chain_sample();
    BOOST_TEST(fails_with([&] { root[bq::locator("a/n") / bq::append("y") / bq::locator("z/$0")]; },
                          4, bq::resolution_errc::out_of_range));
    BOOST_TEST((root == with_created(make_chain_sample(), {"a/n", "a/n/y", "a/n/y/z"})));
    root = make_chain_sample();
    BOOST_TEST(syntax_error_at(
        [&] { root[bq::locator("a/b") / bq::prepend("y") / bq::locator("z/k~9")]; }, 3));
    auto expected = make_chain_sample();
    auto& b = expected.at(bq::locator("a/b"));
    b.children().emplace(b.children().begin(), "y", 0)->second.children().emplace_back("z", 0);
    BOOST_TEST((root == expected));
    root = make_chain_sample();
    BOOST_TEST(fails_with([&] { root[bq::single("n") / bq::append() / bq::locator("x#1")]; }, 2,
                          bq::resolution_errc::missing));
    BOOST_TEST((root == with_created(make_chain_sample(), {"n", "n/"})));
}

BOOST_AUTO_TEST_CASE(creation_reports_wide_syntax_errors_and_keeps_the_created_prefix) {
    wide_tree root(0);
    root.children().emplace_back(L"a", 1);
    auto const original = root;
    BOOST_TEST(syntax_error_at([&] { root[bq::locator(L"a/b~9")]; }, 3));
    BOOST_TEST((root == original));
    BOOST_TEST(syntax_error_at([&] { root[bq::locator(L"n/$")]; }, 3));
    auto expected = original;
    expected.children().emplace_back(L"n", 0);
    BOOST_TEST((root == expected));
}

BOOST_AUTO_TEST_CASE(creation_stops_at_an_indexed_miss_before_later_malformed_text) {
    auto root = make_chain_sample();
    auto const original = root;
    BOOST_TEST(
        fails_with([&] { root[bq::locator("a/b/$5/k~9")]; }, 2, bq::resolution_errc::out_of_range));
    BOOST_TEST(syntax_error_at([&] { root[bq::locator("a/b/$0/k~9")]; }, 8));
    BOOST_TEST((root == original));
}

BOOST_AUTO_TEST_CASE(every_character_type_keeps_non_syntax_code_units) {
    check_character_type<char>("caf\xC3\xA9~1x/k~3#1", "caf\xC3\xA9/x", "k#");
    check_character_type<wchar_t>(L"\u00E9t\u00E9~0/\u4E2D#-1", L"\u00E9t\u00E9~", L"\u4E2D");
    check_character_type<char8_t>(u8"caf\u00E9~2/~3#1", u8"caf\u00E9$", u8"#");
    check_character_type<char16_t>(u"\U0001F600ab/\U0001F600#1", u"\U0001F600ab", u"\U0001F600");
    check_character_type<char32_t>(U"\U0001F600ab/k\u0301#1", U"\U0001F600ab", U"k\u0301");
    bq::assoc_tree<std::u32string, int> wide;
    BOOST_TEST(syntax_error_at([&] { (void)wide.find(bq::locator(U"\u00E9~9")); }, 1));
}

BOOST_AUTO_TEST_CASE(null_code_units_are_key_content_in_explicit_views) {
    config_tree root(0);
    root.children().emplace_back(std::string("a\0b", 3), 1);
    root.children().emplace_back("a", 2);
    BOOST_TEST(root.at(bq::locator(std::string_view("a\0b", 3))).payload() == 1);
    BOOST_TEST(root.at(bq::locator(std::string("a\0b", 3))).payload() == 1);
    char const array[] = "a\0b";
    BOOST_TEST(root.at(bq::locator(array)).payload() == 2);
}

BOOST_AUTO_TEST_CASE(owned_text_is_independent_of_its_source_string) {
    auto root = make_config_sample();
    std::string storage = "log";
    auto const copied = bq::locator(storage);
    storage = "net";
    BOOST_TEST(root.at(copied).payload() == 2);
}

BOOST_AUTO_TEST_CASE(borrowed_text_follows_its_storage) {
    auto root = make_config_sample();
    std::string storage = "log";
    auto const borrowed = bq::locator(std::string_view(storage));
    storage = "net";
    BOOST_TEST(root.at(borrowed).payload() == 1);
}

BOOST_AUTO_TEST_CASE(moved_and_copied_locators_keep_their_own_text) {
    auto root = make_config_sample();
    std::string const long_text(100, 'k');
    root.children().emplace_back(long_text, 7);
    auto short_source = bq::locator(std::string("net/timeout"));
    auto long_source = bq::locator(std::string(long_text));
    auto const short_moved = std::move(short_source);
    auto const long_moved = std::move(long_source);
    auto copy = short_moved;
    copy = bq::locator(std::string("log"));
    BOOST_TEST(root.at(short_moved).payload() == 30);
    BOOST_TEST(root.at(long_moved).payload() == 7);
    BOOST_TEST(root.at(copy).payload() == 2);
}

BOOST_AUTO_TEST_CASE(paths_storing_owned_locators_survive_moves) {
    auto root = make_config_sample();
    auto stored = bq::locator(std::string("net")) / bq::locator(std::string("timeout"));
    auto const path = std::move(stored);
    auto stored_after = bq::single("net") / bq::locator(std::string("timeout"));
    auto const path_after = std::move(stored_after);
    BOOST_TEST(root.at(path).payload() == 30);
    BOOST_TEST(root.at(path_after).payload() == 30);
}

BOOST_AUTO_TEST_CASE(created_entries_use_the_parent_allocator) {
    bq::test::counting_resource resource;
    pmr_tree root(0, &resource);
    root[bq::locator("a/b~1c") / bq::append("d") / bq::locator("e#")].payload() = 5;
    auto const& leaf = root.at(bq::locator("a/b~1c/d/e"));
    BOOST_TEST(leaf.payload() == 5);
    BOOST_TEST(leaf.get_allocator().resource() == &resource);
    BOOST_TEST(root.at(bq::locator("a")).children().begin()->first.get_allocator().resource() ==
               &resource);
    BOOST_TEST(root.erase(bq::locator("a/b~1c")));
    BOOST_TEST(root.at(bq::locator("a")).children().empty());
}

BOOST_AUTO_TEST_CASE(ordered_map_selects_existing_keys_by_every_keyed_form) {
    auto root = make_unique_sample();
    auto const& view = std::as_const(root);
    auto* const log = &root.at(bq::single("log"));
    for (auto const form : {"log", "log#", "log#0", "log#-1"}) {
        BOOST_TEST(&root.at(bq::locator(form)) == log);
        BOOST_TEST(&view.at(bq::locator(std::string(form))) == log);
    }
    auto const fails = [&](std::string_view text, bq::resolution_errc reason) {
        return fails_with([&] { (void)view.at(bq::locator(text)); }, 0, reason);
    };
    BOOST_TEST(fails("log#1", bq::resolution_errc::out_of_range));
    BOOST_TEST(fails("log#-2", bq::resolution_errc::out_of_range));
    for (auto const form : {"dns", "dns#", "dns#0", "dns#-1", "dns#1"}) {
        BOOST_TEST(fails(form, bq::resolution_errc::missing));
    }
    BOOST_TEST(view.find(bq::locator("dns")) == nullptr);
}

BOOST_AUTO_TEST_CASE(ordered_map_positions_follow_sequence_order) {
    auto root = make_unique_sample();
    BOOST_TEST(root.at(bq::locator("$0")).payload() == 1);
    BOOST_TEST(root.at(bq::locator("$1")).payload() == 2);
    BOOST_TEST(root.at(bq::locator("$2")).payload() == 10);
    BOOST_TEST(root.at(bq::locator("$-1")).payload() == 4);
    BOOST_TEST(root.at(bq::locator("$-5")).payload() == 1);
    BOOST_TEST(fails_with([&] { (void)root.at(bq::locator("$5")); }, 0,
                          bq::resolution_errc::out_of_range));
}

BOOST_AUTO_TEST_CASE(ordered_map_nested_locators_report_logical_depths) {
    auto root = make_unique_sample();
    BOOST_TEST(root.at(bq::locator("net/$1")).payload() == 80);
    BOOST_TEST(root.at(bq::locator("$0/port#-1")).payload() == 80);
    BOOST_TEST(root.at(bq::locator("net") / bq::locator("$-2")).payload() == 30);
    BOOST_TEST(root.at(bq::single("net") / bq::locator("timeout")).payload() == 30);
    auto const fails = [&](auto const& p, std::size_t depth, bq::resolution_errc reason) {
        return fails_with([&] { (void)root.at(p); }, depth, reason);
    };
    BOOST_TEST(fails(bq::locator("net/x"), 1, bq::resolution_errc::missing));
    BOOST_TEST(fails(bq::locator("net/$2"), 1, bq::resolution_errc::out_of_range));
    BOOST_TEST(fails(bq::locator("net/port#1"), 1, bq::resolution_errc::out_of_range));
    BOOST_TEST(
        fails(bq::locator("net") / bq::locator("port/$0"), 2, bq::resolution_errc::out_of_range));
    BOOST_TEST(fails(bq::single("log") / bq::locator("a/b"), 1, bq::resolution_errc::missing));
}

BOOST_AUTO_TEST_CASE(ordered_map_decodes_escaped_keys) {
    auto root = make_unique_sample();
    BOOST_TEST(root.at(bq::locator("a~1b")).payload() == 3);
    BOOST_TEST(root.at(bq::locator("~0#0")).payload() == 4);
    root[bq::locator("x~3y/~2z")].payload() = 5;
    BOOST_TEST(root.at(bq::single("x#y") / bq::single("$z")).payload() == 5);
    BOOST_TEST(syntax_error_at([&] { (void)root.at(bq::locator("a~")); }, 1));
}

BOOST_AUTO_TEST_CASE(ordered_map_subscript_creates_only_through_unindexed_keys) {
    auto root = make_unique_sample();
    root[bq::locator("net/port")].payload() = 81;
    BOOST_TEST(root.at(bq::single("net") / bq::single("port")).payload() == 81);
    root[bq::locator("dns/host")].payload() = 6;
    root[bq::locator("dns#/port#")].payload() = 7;
    BOOST_TEST(root.at(bq::locator("dns/host")).payload() == 6);
    BOOST_TEST(root.at(bq::locator("dns/$-1")).payload() == 7);
    BOOST_TEST(root.at(bq::locator("$-1")).children().size() == 2u);
    auto const before = root;
    BOOST_TEST(fails_with([&] { root[bq::locator("z#0")]; }, 0, bq::resolution_errc::missing));
    BOOST_TEST(fails_with([&] { root[bq::locator("z#-1")]; }, 0, bq::resolution_errc::missing));
    BOOST_TEST(
        fails_with([&] { root[bq::locator("log#1")]; }, 0, bq::resolution_errc::out_of_range));
    BOOST_TEST((root == before));
    BOOST_TEST(fails_with([&] { root[bq::locator("q/r/s#1")]; }, 2, bq::resolution_errc::missing));
    auto expected = before;
    expected.children().emplace_back("q", 0).first->second.children().emplace_back("r", 0);
    BOOST_TEST((root == expected));
    BOOST_TEST(syntax_error_at([&] { root[bq::locator("q/t/$")]; }, 5));
    expected.at(bq::single("q")).children().emplace_back("t", 0);
    BOOST_TEST((root == expected));
}

BOOST_AUTO_TEST_CASE(ordered_map_erase_removes_the_selected_entry) {
    auto root = make_unique_sample();
    BOOST_TEST(root.erase(bq::locator("net/timeout#-1")));
    BOOST_TEST(root.at(bq::locator("net/$0")).payload() == 80);
    BOOST_TEST(!root.erase(bq::locator("net/timeout")));
    BOOST_TEST(!root.erase(bq::locator("net/port#1")));
    BOOST_TEST(root.erase(bq::locator("$-1")));
    BOOST_TEST(root.erase(bq::locator("a~1b")));
    BOOST_TEST(!root.erase(bq::locator("$3")));
    BOOST_TEST(root.children().size() == 3u);
    BOOST_TEST(syntax_error_at([&] { (void)root.erase(bq::locator("log#x")); }, 4));
    BOOST_TEST(root.children().size() == 3u);
}

BOOST_AUTO_TEST_SUITE_END()
