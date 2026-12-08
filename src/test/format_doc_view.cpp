#include <bq/doc.hpp>
#include <bq/doc_view.hpp>
#if BQ_FORMAT_BQD
#include <bq/format/bqd.hpp>
#endif
#if BQ_FORMAT_BQZ
#include <bq/format/bqz.hpp>
#endif
#if BQ_FORMAT_BSON
#include <bq/format/bson.hpp>
#endif
#if BQ_FORMAT_CBOR
#include <bq/format/cbor.hpp>
#endif
#if BQ_FORMAT_CSV
#include <bq/format/csv.hpp>
#endif
#if BQ_FORMAT_JSON
#include <bq/format/json.hpp>
#endif
#if BQ_FORMAT_MSGPACK
#include <bq/format/msgpack.hpp>
#endif
#if BQ_FORMAT_TOML
#include <bq/format/toml.hpp>
#endif
#if BQ_FORMAT_UBJSON
#include <bq/format/ubjson.hpp>
#endif
#if BQ_FORMAT_UE_INI
#include <bq/format/ue_ini.hpp>
#endif
#if BQ_FORMAT_XML
#include <bq/format/xml.hpp>
#endif
#if BQ_FORMAT_YAML
#include <bq/format/yaml.hpp>
#include <bq/format/yaml/interop.hpp>
#endif
#include <bq/format/annotation.hpp>
#include <bq/make_tree.hpp>
#include <bq/segment/locator.hpp>

#include "format_support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <iterator>
#include <ranges>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <vector>

#if BQ_FORMAT_BQD

namespace {

using namespace std::string_view_literals;

template <auto const& Format>
struct subject {
    using format_type = std::remove_cvref_t<decltype(Format)>;
    static constexpr auto const& format = Format;
    static constexpr bool writes_bytes =
        requires(std::span<std::byte> out) { format.write(bq::doc(), out); };
    using buffer = std::conditional_t<writes_bytes, std::vector<std::byte>, std::string>;
};

using subjects = decltype(std::tuple_cat(std::tuple<subject<bq::bqd>>(),
#if BQ_FORMAT_BQZ
                                         std::tuple<subject<bq::bqz>>(),
#endif
#if BQ_FORMAT_BSON
                                         std::tuple<subject<bq::bson>>(),
#endif
#if BQ_FORMAT_CBOR
                                         std::tuple<subject<bq::cbor>>(),
#endif
#if BQ_FORMAT_CSV
                                         std::tuple<subject<bq::csv>>(),
#endif
#if BQ_FORMAT_JSON
                                         std::tuple<subject<bq::json>>(),
#endif
#if BQ_FORMAT_MSGPACK
                                         std::tuple<subject<bq::msgpack>>(),
#endif
#if BQ_FORMAT_TOML
                                         std::tuple<subject<bq::toml>>(),
#endif
#if BQ_FORMAT_UBJSON
                                         std::tuple<subject<bq::ubjson>>(),
#endif
#if BQ_FORMAT_UE_INI
                                         std::tuple<subject<bq::ue_ini>>(),
#endif
#if BQ_FORMAT_XML
                                         std::tuple<subject<bq::xml>>(),
#endif
#if BQ_FORMAT_YAML
                                         std::tuple<subject<bq::yaml>>(),
#endif
                                         std::tuple<>()));

template <class Profiles>
struct profile_list;

template <class Default, class... Other>
struct profile_list<bq::format::profiles<Default, Other...>> {
    using type = std::tuple<Default, Other...>;
};

template <class S, class Visit>
void for_each_profile(Visit visit) {
    [&]<class... Profile>(std::type_identity<std::tuple<Profile...>>) {
        (visit(bq::test::profile_value<Profile>()), ...);
    }(std::type_identity<typename profile_list<typename S::format_type::profiles>::type>());
}

struct named_document {
    std::string_view name;
    bq::doc tree;
};

std::vector<named_document> documents() {
    auto const large = std::string(20 * 1024, 'l');
    return {
        {"empty", bq::doc()},
        {"root payload", bq::make_tree<bq::doc>({{bq::self, "root"}})},
        {"array", bq::make_tree<bq::doc>({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}})},
        {"object", bq::make_tree<bq::doc>({{"a", "1"}, {"b", "2"}})},
        {"pairs",
         bq::make_tree<bq::doc>(
             {{bq::append("a"sv), "1"}, {bq::append("b"sv), "2"}, {bq::append("a"sv), "3"}})},
        {"payload beside children", bq::make_tree<bq::doc>({{bq::self, "p"}, {"a", "1"}})},
        {"nested", bq::make_tree<bq::doc>({{"a", {{"b", {{"c", {{"d", "deep"}}}}}}}})},
        {"section", bq::make_tree<bq::doc>({{"s", {{"b", "cd"}, {"e", "fgh"}}}})},
        {"rows", bq::make_tree<bq::doc>({{bq::append(""sv), {{"a", "1"}, {"b", "2"}}},
                                         {bq::append(""sv), {{"a", "3"}, {"b", "4"}}}})},
        {"marker keys",
         bq::make_tree<bq::doc>({{"$", "1"}, {"$$x", "2"}, {"$b64", "4"}, {"", "10"}})},
        {"binary keys and payloads",
         bq::make_tree<bq::doc>(
             {{"nul", "a\x00z"sv}, {"ill-formed", "\xFF\xC0\x80"}, {"\x01", {{"x", "y"}}}})},
        {"large text", bq::make_tree<bq::doc>({{"large", std::string_view(large)}})},
        {"typed scalar", bq::make_tree<bq::doc>({{"n", {{bq::self, "1"}, {"$bq:t", "num"}}}})},
        {"sequence descriptor",
         bq::make_tree<bq::doc>({{"a", {{bq::self, "$bq:[]"}, {bq::append(""sv), "x"}}}})},
        {"anchor and alias",
         bq::make_tree<bq::doc>({{"a", {{bq::self, "1"}, {"$bq:a", "s"}}}, {"b", "$bq:*s"}})},
        {"invalid annotation", bq::make_tree<bq::doc>({{"a", "x"}, {"$bq:#x", "y"}})},
    };
}

std::vector<std::byte> bqd_bytes(bq::doc const& tree) {
    std::vector<std::byte> bytes;
    auto const written = bq::bqd.write(
        tree, std::ranges::subrange(std::back_inserter(bytes), std::unreachable_sentinel));
    BOOST_TEST_REQUIRE(written.has_value());
    return bytes;
}

template <class S, class Tree, class Profile>
auto write_range(Tree const& tree, Profile profile) {
    typename S::buffer out;
    auto const result = S::format.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel), profile);
    return std::pair(result ? std::error_code() : result.error().code, out);
}

template <class S, class Tree, class Profile>
auto write_stream(Tree const& tree, Profile profile) {
    std::ostringstream out;
    auto const result = S::format.write(tree, out, profile);
    return std::pair(result ? std::error_code() : result.error().code, out.str());
}

namespace format_detail = bq::format::detail;
static_assert(format_detail::is_char_text<std::string_view>);
static_assert(format_detail::is_char_text<std::string>);
static_assert(!format_detail::is_char_text<std::wstring_view>);
static_assert(format_detail::source_document<bq::doc_view>);
static_assert(format_detail::source_document<bq::doc_view_node>);
static_assert(format_detail::source_document<bq::doc>);
static_assert(!format_detail::document<bq::doc_view>);
static_assert(!format_detail::document<bq::doc_view_node>);
static_assert(format_detail::document<bq::doc>);
static_assert(format_detail::document<bq::pmr::doc>);

template <auto const& Format, class Tree>
constexpr bool reads_into = requires { Format.template read<Tree>(std::string_view()); };

static_assert(reads_into<bq::bqd, bq::doc>);
static_assert(!reads_into<bq::bqd, bq::doc_view>);
static_assert(!reads_into<bq::bqd, bq::doc_view_node>);

using test_subjects =
    std::conditional_t<std::tuple_size_v<subjects> == 0, boost::mpl::list<>, subjects>;

} // namespace

BOOST_AUTO_TEST_SUITE(format_doc_view)

BOOST_AUTO_TEST_CASE_TEMPLATE(writing_a_doc_view_gives_the_bytes_of_its_owning_copy, S,
                              test_subjects) {
    for_each_profile<S>([&](auto profile) {
        std::size_t successes = 0;
        for (auto const& [name, tree] : documents()) {
            BOOST_TEST_CONTEXT(name << ", profile " << decltype(profile)::name) {
                auto const bytes = bqd_bytes(tree);
                auto const view = bq::bqd.view(bytes);
                BOOST_TEST_REQUIRE(view.has_value());
                auto const owning = bq::doc(*view);
                auto const from_view = write_range<S>(*view, profile);
                auto const from_owning = write_range<S>(owning, profile);
                BOOST_TEST(from_view.first == from_owning.first);
                BOOST_TEST(from_view.second == from_owning.second);
                BOOST_TEST((write_stream<S>(*view, profile) == write_stream<S>(owning, profile)));
                if (!view->children().empty()) {
                    auto const& child = view->children().begin()->second;
                    BOOST_TEST((write_range<S>(child, profile) ==
                                write_range<S>(bq::doc(child), profile)));
                }
                successes += !from_view.first;
            }
        }
        BOOST_TEST(successes > 0u);
    });
}

BOOST_AUTO_TEST_CASE(annotation_queries_read_a_doc_view) {
    auto const tree =
        bq::make_tree<bq::doc>({{"n", {{bq::self, "1"}, {"$bq:t", "num"}}}, {"s", "$bq:[omap]"}});
    auto const bytes = bqd_bytes(tree);
    auto const view = bq::bqd.view(bytes);
    BOOST_TEST_REQUIRE(view.has_value());
    auto const& number = view->at(bq::locator("n"sv));
    auto const& sequence = view->at(bq::locator("s"sv));
    BOOST_TEST((bq::annotation::kind(number) == bq::annotation::node_kind::scalar));
    BOOST_TEST(bq::annotation::qualifier(number) == "num");
    BOOST_TEST((bq::annotation::kind(sequence) == bq::annotation::node_kind::sequence));
    BOOST_TEST(bq::annotation::qualifier(sequence) == "omap");
    BOOST_TEST((bq::annotation::kind(*view) == bq::annotation::node_kind::mapping));
}

#if BQ_FORMAT_YAML
BOOST_AUTO_TEST_CASE(yaml_anchor_and_alias_queries_read_a_doc_view) {
    auto const tree = bq::make_tree<bq::doc>({{"a", {{bq::self, "1"}, {"$bq:a", "s"}}},
                                              {"m", {{bq::self, "$bq:{}&t"}, {"k", "v"}}},
                                              {"b", "$bq:*s"}});
    auto const bytes = bqd_bytes(tree);
    auto const view = bq::bqd.view(bytes);
    BOOST_TEST_REQUIRE(view.has_value());
    BOOST_TEST(bq::format::yaml::anchor(view->at(bq::locator("a"sv))) == "s");
    BOOST_TEST(bq::format::yaml::anchor(view->at(bq::locator("m"sv))) == "t");
    BOOST_TEST(bq::format::yaml::alias(view->at(bq::locator("b"sv))) == "s");
    BOOST_TEST(bq::format::yaml::alias(view->at(bq::locator("a"sv))).empty());
}
#endif

BOOST_AUTO_TEST_SUITE_END()

#endif
