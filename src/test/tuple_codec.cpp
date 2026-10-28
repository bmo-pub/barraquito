#include <bq/doc.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>

template <class Tree>
using unordered_children = std::unordered_multimap<std::string, Tree>;

using unordered_tree = bq::tree<bq::flexarray<std::byte>, unordered_children>;

static_assert(!bq::test::readable_as<unordered_tree&, std::tuple<int>>);
static_assert(!bq::test::writable<unordered_tree&, std::tuple<int>>);

namespace app {

struct string_value {
    std::string text;
};

template <class Tree>
    requires std::same_as<typename std::remove_cvref_t<Tree>::payload_type, std::string>
auto decode_tree(Tree const& source, bq::type_tag<string_value>)
    -> std::expected<string_value, bq::conversion_failure> {
    return string_value{source.payload()};
}

template <class Tree>
    requires std::same_as<typename Tree::payload_type, std::string>
auto encode_tree(Tree& target, string_value const& value)
    -> std::expected<void, bq::conversion_failure> {
    target.payload() = value.text;
    return {};
}

struct move_number {
    std::unique_ptr<int> value;
};

template <class Tree>
auto decode_tree(Tree&& source, bq::type_tag<move_number>)
    -> std::expected<move_number, bq::conversion_failure>
    requires requires { std::forward<Tree>(source).template as<int>(); }
{
    return move_number{std::make_unique<int>(std::forward<Tree>(source).template as<int>())};
}

template <class Tree>
auto encode_tree(Tree& target, move_number&& number) -> std::expected<void, bq::conversion_failure>
    requires requires { target.put(*number.value); }
{
    target.put(*number.value);
    number.value.reset();
    return {};
}

struct rejected {};

template <class Tree>
auto encode_tree(Tree&, rejected const&) -> std::expected<void, bq::conversion_failure> {
    return std::unexpected(bq::conversion_failure{bq::conversion_reason::out_of_range});
}

struct mutable_value {
    int value;
};

template <class Tree>
auto encode_tree(Tree& target, mutable_value& source)
    -> std::expected<void, bq::conversion_failure> {
    target.put(source.value);
    return {};
}

struct throwing {};

template <class Tree>
auto encode_tree(Tree&, throwing const&) -> std::expected<void, bq::conversion_failure> {
    throw std::runtime_error("failed to encode");
}

} // namespace app

BOOST_AUTO_TEST_SUITE(tuple_codec)

BOOST_AUTO_TEST_CASE(positional_documents_round_trip_and_replace) {
    auto document = bq::make_doc({{"old", 13}});
    document.put("old payload");
    document.put(std::pair{42, std::string("hello")});
    BOOST_TEST(document.payload().empty());
    BOOST_TEST(document.children().size() == 2);
    for (auto const& entry : document.children()) {
        BOOST_TEST(entry.first.empty());
    }
    auto tuple = document.as<std::tuple<int, std::string>>();
    BOOST_TEST(std::get<0>(tuple) == 42);
    BOOST_TEST(std::get<1>(tuple) == "hello");

    document.put(std::tuple{true});
    BOOST_TEST(document.children().size() == 1);
    BOOST_TEST(std::get<0>(document.as<std::tuple<bool>>()) == true);
    document.put(std::tuple<>{});
    BOOST_TEST(document.children().empty());
    BOOST_TEST(document.as<std::tuple<>>(std::nullopt).has_value());

    document.put(std::tuple{bq::bin(17)});
    auto binary = document.as<std::tuple<bq::bin<int>>>();
    BOOST_TEST(std::get<0>(binary).value == 17);
}

BOOST_AUTO_TEST_CASE(nested_and_borrowed_elements) {
    bq::doc document;
    document.put(std::tuple{std::pair{3, std::string("value")}, 9});
    auto nested = document.as<std::tuple<std::pair<int, std::string>, int>>();
    BOOST_TEST(std::get<0>(nested).first == 3);
    BOOST_TEST(std::get<0>(nested).second == "value");
    BOOST_TEST(std::get<1>(nested) == 9);

    auto borrowed = document.as<std::tuple<std::pair<int, std::string_view>, int>>();
    BOOST_TEST(std::get<0>(borrowed).second == "value");
    static_assert(
        !bq::test::readable_as<bq::doc&&, std::tuple<std::pair<int, std::string_view>, int>>);
    static_assert(!bq::test::readable_as<bq::doc&, std::tuple<int&>>);
    static_assert(!bq::test::writable<bq::doc&, std::tuple<int&>>);
}

BOOST_AUTO_TEST_CASE(invalid_shape_and_nested_failures) {
    bq::doc document;
    auto invalid = [](bq::doc const& source) {
        try {
            (void)source.as<std::pair<int, int>>();
            BOOST_FAIL("expected invalid structure");
        } catch (bq::conversion_error const& error) {
            BOOST_TEST(static_cast<int>(error.reason()) ==
                       static_cast<int>(bq::conversion_reason::invalid_structure));
        }
    };
    invalid(document);
    document.put(bq::append("named"), 1);
    document.put(bq::append(), 2);
    invalid(document);
    document = bq::make_doc({{"", 1}, {"", 2}});
    document.put("stale");
    invalid(document);
    document.payload().clear();
    BOOST_TEST((document.as<std::pair<int, int>>().first == 1));
    document.put(bq::append(), 3);
    invalid(document);

    document.put(std::pair{1, std::string("bad")});
    try {
        (void)document.as<std::pair<int, int>>();
        BOOST_FAIL("expected nested conversion failure");
    } catch (bq::conversion_error const& error) {
        BOOST_TEST(static_cast<int>(error.reason()) ==
                   static_cast<int>(bq::conversion_reason::invalid_text));
    }
}

BOOST_AUTO_TEST_CASE(failed_replacement_leaves_target_unchanged) {
    auto document = bq::make_doc({{"keep", 8}});
    auto before = document;
    BOOST_CHECK_THROW(document.put(std::tuple{1, app::rejected{}}), bq::conversion_error);
    BOOST_TEST((document == before));

    auto input = std::tuple{app::move_number{std::make_unique<int>(7)}, app::rejected{}};
    BOOST_CHECK_THROW(document.put(std::move(input)), bq::conversion_error);
    BOOST_TEST((document == before));
    BOOST_TEST(std::get<0>(input).value == nullptr);

    BOOST_CHECK_THROW(document.put(std::pair{1, app::throwing{}}), std::runtime_error);
    BOOST_TEST((document == before));

    document.put(std::tuple{app::move_number{std::make_unique<int>(19)}});
    auto decoded = std::move(document).as<std::tuple<app::move_number>>();
    BOOST_TEST(*std::get<0>(decoded).value == 19);
}

BOOST_AUTO_TEST_CASE(mutable_lvalue_elements_compose) {
    bq::doc document;
    auto pair = std::pair{app::mutable_value{1}, app::mutable_value{2}};
    document.put(pair);
    BOOST_TEST((document.as<std::pair<int, int>>().second == 2));

    auto nested =
        std::tuple{std::pair{app::mutable_value{3}, app::mutable_value{4}}, app::mutable_value{5}};
    document.put(nested);
    auto values = document.as<std::pair<std::pair<int, int>, int>>();
    BOOST_TEST(values.first.second == 4);
    BOOST_TEST(values.second == 5);

    static_assert(!bq::test::writable<bq::doc&, std::tuple<app::mutable_value> const&>);
}

BOOST_AUTO_TEST_CASE(generic_sequence_and_pmr_documents) {
    bq::tree<bq::flexarray<std::byte>> sequence;
    sequence.put(std::tuple{5, std::string("six")});
    BOOST_TEST(std::get<0>(sequence.as<std::tuple<int, std::string>>()) == 5);

    bq::test::counting_resource resource;
    bq::test::pmr_doc document(&resource);
    document.put(std::pair{11, 12});
    BOOST_TEST((document.as<std::pair<int, int>>().second == 12));
    BOOST_TEST(document.get_allocator().resource() == &resource);
    for (auto const& entry : document.children()) {
        BOOST_TEST(entry.second.get_allocator().resource() == &resource);
    }
}

BOOST_AUTO_TEST_CASE(non_byte_payload_with_application_element_codecs) {
    bq::tree<std::string> tree;
    tree.payload() = "old payload";
    tree.put(bq::append(), app::string_value{"old child"});
    tree.put(std::tuple{app::string_value{"first"},
                        std::pair{app::string_value{"second"}, app::string_value{"third"}}});

    BOOST_TEST(tree.payload().empty());
    auto values =
        tree.as<std::tuple<app::string_value, std::pair<app::string_value, app::string_value>>>();
    BOOST_TEST(std::get<0>(values).text == "first");
    BOOST_TEST(std::get<1>(values).first.text == "second");
    BOOST_TEST(std::get<1>(values).second.text == "third");

    auto before = tree;
    BOOST_CHECK_THROW(tree.put(std::pair{app::string_value{"new"}, app::rejected{}}),
                      bq::conversion_error);
    BOOST_TEST((tree == before));
    tree.payload() = "unexpected";
    BOOST_TEST(
        (!tree.as<std::tuple<app::string_value, std::pair<app::string_value, app::string_value>>>(
            std::nullopt)));
}

BOOST_AUTO_TEST_SUITE_END()
