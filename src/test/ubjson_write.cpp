#include <bq/doc.hpp>
#include <bq/format/ubjson.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "ubjson_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <expected>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::format::ubjson::optimization;
using bq::profile::interop_t;
using bq::test::documents;
using bq::test::ubjson::ub;
using bq::test::ubjson::written;

template <class Tree>
bool round_trips(Tree const& tree, bq::format::ubjson::write_options const& options) {
    auto const out = bq::test::ubjson::write_bytes(tree, options);
    BOOST_TEST_REQUIRE(out.has_value());
    auto const result = bq::ubjson.read<Tree>(*out);
    if (!result.has_value()) {
        BOOST_TEST_MESSAGE("read fails at " << result.error().offset << " in "
                                            << bq::test::ubjson::hex(*out));
        return false;
    }
    if (*result != tree) {
        BOOST_TEST_MESSAGE("read differs from " << bq::test::ubjson::hex(*out));
        return false;
    }
    return true;
}

template <class Tree>
bool round_trips(Tree const& tree, optimization style) {
    return round_trips(tree, bq::format::ubjson::write_options{.optimization = style});
}

template <class Tree>
Tree interop_tree(std::string_view data) {
    auto result = bq::test::ubjson::interop_read<Tree>(ub(data));
    BOOST_TEST_REQUIRE(result.has_value());
    return std::move(*result);
}

} // namespace

BOOST_AUTO_TEST_SUITE(ubjson_write)

// The empty Payload is `Si\x00`.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_tree_without_children_is_a_string, Tree, documents) {
    for (auto const style : {optimization::count, optimization::none}) {
        BOOST_TEST(written(Tree(), style) == ub("Si<00>"));
        BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "abc"}}), style) == ub("Si<03>abc"));
    }
}

// Children rule 1.
BOOST_AUTO_TEST_CASE_TEMPLATE(rule_1_is_an_array, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::append(""sv), "a"},
        {bq::append(""sv), {{bq::append(""sv), "b"}}},
        {bq::append(""sv)},
    });
    BOOST_TEST(written(tree) == ub("[#i<03>Si<01>a[#i<01>Si<01>bSi<00>"));
    BOOST_TEST(written(tree, optimization::none) == ub("[Si<01>a[Si<01>b]Si<00>]"));
}

// Children rule 2.
BOOST_AUTO_TEST_CASE_TEMPLATE(rule_2_is_an_object_with_the_payload_first, Tree, documents) {
    auto const plain = bq::make_tree<Tree>({{"a", "1"}, {"b", ""}});
    BOOST_TEST(written(plain) == ub("{#i<02>i<01>aSi<01>1i<01>bSi<00>"));
    BOOST_TEST(written(plain, optimization::none) == ub("{i<01>aSi<01>1i<01>bSi<00>}"));
    auto const with_payload = bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}});
    BOOST_TEST(written(with_payload) == ub("{#i<02>i<01>$Si<01>pi<01>aSi<01>1"));
    BOOST_TEST(written(with_payload, optimization::none) == ub("{i<01>$Si<01>pi<01>aSi<01>1}"));
}

// Children rule 3.
BOOST_AUTO_TEST_CASE_TEMPLATE(rule_3_is_an_object_of_payload_key_and_items, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::self, "p"},
        {bq::append("k"sv), "1"},
        {bq::append("k"sv), "2"},
    });
    BOOST_TEST(written(tree) ==
               ub("{#i<03>i<01>$Si<01>pi<04>$keySi<01>ki<06>$items[#i<02>Si<01>1Si<01>2"));
    BOOST_TEST(written(tree, optimization::none) ==
               ub("{i<01>$Si<01>pi<04>$keySi<01>ki<06>$items[Si<01>1Si<01>2]}"));
    auto const empty_keys = bq::make_tree<Tree>({
        {bq::append(""sv), "1"},
        {bq::append(""sv), "2"},
        {bq::self, "p"},
    });
    BOOST_TEST(written(empty_keys) == ub("{#i<02>i<01>$Si<01>pi<06>$items[#i<02>Si<01>1Si<01>2"));
}

// Children rule 4.
BOOST_AUTO_TEST_CASE_TEMPLATE(rule_4_is_an_object_of_payload_and_pairs, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::append("a"sv), "1"},
        {"b", "2"},
        {bq::append("a"sv), "3"},
    });
    BOOST_TEST(written(tree) == ub("{#i<01>i<06>$pairs[#i<03>{#i<01>i<01>aSi<01>1"
                                   "{#i<01>i<01>bSi<01>2{#i<01>i<01>aSi<01>3"));
    BOOST_TEST(written(tree, optimization::none) ==
               ub("{i<06>$pairs[{i<01>aSi<01>1}{i<01>bSi<01>2}{i<01>aSi<01>3}]}"));
}

// `$` escape.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_that_starts_with_a_dollar_gets_one_more, Tree, documents) {
    BOOST_TEST(written(bq::make_tree<Tree>({{"$x", "1"}})) == ub("{#i<01>i<03>$$xSi<01>1"));
}

// The 4 KiB threshold.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_of_4096_bytes_is_a_string_and_of_4097_bytes_binary, Tree,
                              documents) {
    auto const head_of = [](std::size_t size) {
        return written(bq::make_tree<Tree>({{bq::self, std::string(size, 'a')}})).substr(0, 8);
    };
    BOOST_TEST(head_of(4096) == ub("SI<10 00>aaaa"));
    BOOST_TEST(head_of(4097) == ub("[$U#I<10 01>a"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_limit_moves_the_string_and_binary_boundary, Tree, documents) {
    auto const at_limit = bq::make_tree<Tree>({{bq::self, "aaaaaaaaaa"}});
    auto const above = bq::make_tree<Tree>({{bq::self, "aaaaaaaaaaa"}});
    BOOST_TEST(written(at_limit, {.text_limit = 10}) == ub("Si<0a>aaaaaaaaaa"));
    BOOST_TEST(written(above, {.text_limit = 10}) == ub("[$U#i<0b>aaaaaaaaaaa"));
    BOOST_TEST(round_trips(at_limit, {.text_limit = 10}));
    BOOST_TEST(round_trips(above, {.text_limit = 10}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_text_limit_of_0_keeps_a_1_mib_text_as_a_string, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, std::string(1 << 20, 'a')}});
    BOOST_TEST(written(tree, {.text_limit = 0}).substr(0, 7) == ub("Sl<00 10 00 00>a"));
    BOOST_TEST(round_trips(tree, {.text_limit = 0}));
}

// The `$key` value follows the Payload rule.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_dollar_key_value_of_4097_bytes_is_binary, Tree, documents) {
    auto const key = std::string(4097, 'k');
    auto const tree = bq::make_tree<Tree>({
        {bq::append(std::string_view(key)), "1"},
        {bq::append(std::string_view(key)), "2"},
    });
    BOOST_TEST(written(tree).substr(0, 18) == ub("{#i<02>i<04>$key[$U#I<10 01>k"));
    BOOST_TEST(round_trips(tree, optimization::count));
}

// Text with a control byte is `[$U#`.
BOOST_AUTO_TEST_CASE_TEMPLATE(payloads_that_fail_the_text_check_are_uint8_packed_arrays, Tree,
                              documents) {
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "a\x01"}})) == ub("[$U#i<02>a<01>"));
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "\x00\xFF"sv}})) == ub("[$U#i<02><00><ff>"));
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, "a\tb"}})) == ub("Si<03>a\tb"));
    for (auto const style : {optimization::count, optimization::none}) {
        BOOST_TEST(written(bq::make_tree<Tree>({{"k", "\x7F"}}), style) ==
                   (style == optimization::count ? ub("{#i<01>i<01>k[$U#i<01><7f>")
                                                 : ub("{i<01>k[$U#i<01><7f>}")));
    }
}

// Binary Key as `$b64:`.
BOOST_AUTO_TEST_CASE_TEMPLATE(keys_that_fail_the_text_check_are_b64_keys, Tree, documents) {
    // `$b64:` + the standard base64 of the Key bytes.
    BOOST_TEST(written(bq::make_tree<Tree>({{"\xFF", "1"}})) == ub("{#i<01>i<07>$b64:/wSi<01>1"));
    BOOST_TEST(written(bq::make_tree<Tree>({{"$\x01", "1"}}), optimization::none) ==
               ub("{i<08>$b64:JAESi<01>1}"));
    BOOST_TEST(written(bq::make_tree<Tree>({
                   {bq::append("\xFF"sv), "1"},
                   {bq::append("\xFF"sv), "2"},
               })) == ub("{#i<02>i<04>$key[$U#i<01><ff>i<06>$items[#i<02>Si<01>1Si<01>2"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(lengths_and_counts_use_the_shortest_integer_marker, Tree, documents) {
    auto const head_of = [](std::size_t size) {
        return written(bq::make_tree<Tree>({{bq::self, std::string(size, 'a')}})).substr(0, 4);
    };
    BOOST_TEST(head_of(127) == ub("Si<7f>a"));
    BOOST_TEST(head_of(128) == ub("SU<80>a"));
    BOOST_TEST(head_of(255) == ub("SU<ff>a"));
    BOOST_TEST(head_of(256) == ub("SI<01 00>"));
    BOOST_TEST(head_of(4096) == ub("SI<10 00>"));
    auto const key = std::string(200, 'k');
    BOOST_TEST(written(bq::make_tree<Tree>({{std::string_view(key), "v"}})) ==
               ub("{#i<01>U<c8>") + key + ub("Si<01>v"));
    Tree many;
    for (int i = 0; i < 300; ++i) {
        many.children().emplace_back(std::string_view());
    }
    BOOST_TEST(written(many).substr(0, 5) == ub("[#I<01 2c>"));
}

// Both `optimization` values for each container in each Profile.
BOOST_AUTO_TEST_CASE_TEMPLATE(
    both_optimizations_write_arrays_objects_and_empty_containers_in_interop, Tree, documents) {
    struct styled {
        std::string_view counted;
        std::string_view marked;
    };
    for (auto const& [counted, marked] : {
             styled{"[#i<00>", "[]"},
             styled{"{#i<00>", "{}"},
             styled{"[#i<02>Si<01>a[#i<00>", "[Si<01>a[]]"},
             styled{"{#i<02>i<01>aSi<01>bi<01>c{#i<00>", "{i<01>aSi<01>bi<01>c{}}"},
         }) {
        BOOST_TEST_CONTEXT(counted) {
            for (auto const& tree : {interop_tree<Tree>(counted), interop_tree<Tree>(marked)}) {
                BOOST_TEST(written<interop_t>(tree, optimization::count) == ub(counted));
                BOOST_TEST(written<interop_t>(tree, optimization::none) == ub(marked));
            }
        }
    }
}

// Native round trip of the JSON test Documents.
BOOST_AUTO_TEST_CASE_TEMPLATE(text_documents_survive_a_native_round_trip_in_both_styles, Tree,
                              documents) {
    auto const trees = {
        Tree(),
        bq::make_tree<Tree>({{bq::self, "plain"}}),
        bq::make_tree<Tree>({{"a", "1"}, {"b", {{"c", "2"}, {bq::self, "p"}}}, {"$d", ""}}),
        bq::make_tree<Tree>({{bq::append(""sv), "x"}, {bq::append(""sv), {{"y", "z"}}}}),
        bq::make_tree<Tree>({{bq::self, "p"}, {bq::append("k"sv), "1"}, {bq::append("k"sv)}}),
        bq::make_tree<Tree>({{bq::append("a"sv), "1"}, {"b", "2"}, {bq::append("a"sv), "3"}}),
        bq::make_tree<Tree>({{"$", "dollar"}, {"$key", "k"}, {"$$items", "i"}}),
    };
    for (auto const& tree : trees) {
        BOOST_TEST(round_trips(tree, optimization::count));
        BOOST_TEST(round_trips(tree, optimization::none));
    }
}

// The JSON test Documents (json_read.cpp), with the 4 KiB limit of the binary Formats.
BOOST_AUTO_TEST_CASE_TEMPLATE(binary_payloads_and_keys_survive_a_native_round_trip, Tree,
                              documents) {
    auto const longest_text = std::string(4096, 'a');
    auto const long_text = longest_text + 'a';
    auto const trees = {
        bq::make_tree<Tree>({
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
        }),
        bq::make_tree<Tree>({{bq::self, "\x00"sv}}),
    };
    for (auto const& tree : trees) {
        BOOST_TEST(round_trips(tree, optimization::count));
        BOOST_TEST(round_trips(tree, optimization::none));
    }
}

// Native round trip of the JSON test Documents.
BOOST_AUTO_TEST_CASE_TEMPLATE(text_only_documents_survive_a_native_round_trip, Tree, documents) {
    auto const longest_text = std::string(4096, 'a');
    auto const trees = {
        bq::make_tree<Tree>({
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
        }),
        bq::make_tree<Tree>({
            {"name", "barraquito"},
            {"$schema", "$$"},
            {"$", "dollar"},
            {"a$b", {{bq::self, "beside"}, {bq::append(""sv), "x"}, {bq::append(""sv), "y"}}},
            {"list", {{bq::append(""sv), "1"}, {bq::append(""sv), {{bq::append(""sv), "2"}}}}},
            {"text", "\"quoted\"\\\b\f\n\r\t caf\xC3\xA9 \xE2\x80\xA8 \xEF\xBB\xBF"},
            {"empty"},
            {"", "empty key"},
            {"longest", std::string_view(longest_text)},
            {std::string(1100, 'k'), "long key"},
            {"pairs",
             {{bq::append("a"sv), "1"}, {bq::append("b"sv), "2"}, {bq::append("a"sv), "3"}}},
            {"items", {{bq::self, "p"}, {bq::append("$k"sv), "1"}, {bq::append("$k"sv), "2"}}},
            {"nested", {{"deeper", bq::make_tree<Tree>({{bq::self, "p"}, {"leaf", ""}})}}},
        }),
        bq::make_tree<Tree>({{bq::self, "p"}}),
        Tree(),
    };
    for (auto const& tree : trees) {
        BOOST_TEST(round_trips(tree, optimization::count));
        BOOST_TEST(round_trips(tree, optimization::none));
    }
}

// Writer output is an output range.
BOOST_AUTO_TEST_CASE(output_elements_follow_the_output_range) {
    auto const tree = bq::make_doc({{"a", "b"}});
    auto const expected = ub("{#i<01>i<01>aSi<01>b");
    std::vector<unsigned char> sized(expected.size());
    auto const sized_end = bq::ubjson.write(tree, sized);
    BOOST_TEST_REQUIRE(sized_end.has_value());
    BOOST_TEST((*sized_end == sized.end()));
    BOOST_TEST((std::string(sized.begin(), sized.end()) == expected));

    std::vector<std::byte> byte_out;
    auto const byte_end = bq::ubjson.write(
        tree, std::ranges::subrange(std::back_inserter(byte_out), std::unreachable_sentinel),
        bq::profile::native, {.optimization = optimization::none});
    BOOST_TEST_REQUIRE(byte_end.has_value());
    auto const marked = ub("{i<01>aSi<01>b}");
    BOOST_TEST(bq::test::ubjson::hex(byte_out) ==
               bq::test::ubjson::hex(std::as_bytes(std::span(marked))));

    std::array<char, 16> chars{};
    auto const char_end = bq::ubjson.write(tree, chars);
    BOOST_TEST_REQUIRE(char_end.has_value());
    BOOST_TEST(std::string_view(chars.begin(), *char_end) == expected);
}

BOOST_AUTO_TEST_CASE(a_full_output_fails_with_sink_full_at_its_offset) {
    auto const tree = bq::make_doc({{"a", "bcd"}});
    std::array<std::byte, 8> small{};
    BOOST_TEST(
        (bq::ubjson.write(tree, small) == std::unexpected(bq::format::ubjson::write_error{
                                              {bq::format::ubjson::write_errc::sink_full, 8}})));
    std::array<std::byte, 2> tiny{};
    BOOST_TEST((bq::ubjson.write(tree, tiny, {.optimization = optimization::none}) ==
                std::unexpected(bq::format::ubjson::write_error{
                    {bq::format::ubjson::write_errc::sink_full, 2}})));
    std::array<std::byte, 9> no_end{};
    BOOST_TEST((bq::ubjson.write(tree, no_end, {.optimization = optimization::none}) ==
                std::unexpected(bq::format::ubjson::write_error{
                    {bq::format::ubjson::write_errc::sink_full, 9}})));
    BOOST_TEST((bq::ubjson.write(tree, no_end, bq::profile::interop,
                                 {.optimization = optimization::none}) ==
                std::unexpected(bq::format::ubjson::write_error{
                    {bq::format::ubjson::write_errc::sink_full, 9}})));
}

BOOST_AUTO_TEST_SUITE_END()
