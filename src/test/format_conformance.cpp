#include <bq/doc.hpp>
#include <bq/format/bson.hpp>
#include <bq/format/cbor.hpp>
#include <bq/format/csv.hpp>
#include <bq/format/error.hpp>
#include <bq/format/json.hpp>
#include <bq/format/msgpack.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/toml.hpp>
#include <bq/format/ubjson.hpp>
#include <bq/format/ue_ini.hpp>
#include <bq/format/xml.hpp>
#include <bq/format/yaml.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>

namespace {

using namespace std::string_view_literals;
using bq::test::pmr_doc;
using bq::test::read_direct_and_streamed;

template <auto const& Format, bool Annotations>
struct adapter {
    static constexpr auto const& format = Format;
    static constexpr bool has_annotations = Annotations;
};

using adapters =
    std::tuple<adapter<bq::json, true>, adapter<bq::yaml, true>, adapter<bq::toml, true>,
               adapter<bq::xml, false>, adapter<bq::csv, false>, adapter<bq::ue_ini, false>,
               adapter<bq::cbor, true>, adapter<bq::msgpack, true>, adapter<bq::ubjson, true>,
               adapter<bq::bson, true>>;

template <class Adapter, class Tree>
struct subject {
    using tree = Tree;
    using format_type = std::remove_cvref_t<decltype(Adapter::format)>;
    using profiles = typename format_type::profiles;
    using read_options = typename format_type::read_options;
    static constexpr auto const& format = Adapter::format;
    static constexpr bool has_annotations = Adapter::has_annotations;
    static constexpr bool writes_bytes =
        requires(std::span<std::byte> out) { format.write(Tree(), out); };
    using buffer = std::conditional_t<writes_bytes, std::vector<std::byte>, std::string>;
};

template <class Adapter>
using subjects_of = std::tuple<subject<Adapter, bq::doc>, subject<Adapter, pmr_doc>>;

template <class Tuple>
struct all_subjects;

template <class... Adapter>
struct all_subjects<std::tuple<Adapter...>> {
    using type = decltype(std::tuple_cat(std::declval<subjects_of<Adapter>>()...));
};

template <template <class> class Keep, class Tuple>
struct filtered;

template <template <class> class Keep, class... Subject>
struct filtered<Keep, std::tuple<Subject...>> {
    using type = decltype(std::tuple_cat(
        std::declval<
            std::conditional_t<Keep<Subject>::value, std::tuple<Subject>, std::tuple<>>>()...));
};

using subjects = typename all_subjects<adapters>::type;

template <class S>
struct has_native : std::bool_constant<S::profiles::template contains<bq::profile::native_t>> {};

using native_subjects = typename filtered<has_native, subjects>::type;

template <class S>
struct annotated : std::bool_constant<S::has_annotations> {};

using annotated_subjects = typename filtered<annotated, subjects>::type;

template <class S>
    struct has_depth_limit : std::bool_constant < requires(typename S::read_options options) {
    options.max_depth = 1;
}>{};

using depth_limited_subjects = typename filtered<has_depth_limit, subjects>::type;

template <class S>
    struct has_entry_limit : std::bool_constant < requires(typename S::read_options options) {
    options.max_entries = 1;
}>{};

using entry_limited_subjects = typename filtered<has_entry_limit, subjects>::type;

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
    }(std::type_identity<typename profile_list<typename S::profiles>::type>());
}

template <class S, class Profile>
auto write_all(typename S::tree const& tree, Profile profile) {
    typename S::buffer out;
    auto const result = S::format.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel), profile);
    return std::pair(result.has_value(), out);
}

template <class Tree>
struct named_document {
    std::string_view name;
    Tree tree;
};

template <class Tree>
std::vector<named_document<Tree>> native_documents() {
    auto const small = std::string(200, 's');
    auto const large = std::string(20 * 1024, 'l');
    return {
        {"empty", Tree()},
        {"root payload", bq::make_tree<Tree>({{bq::self, "root"}})},
        {"array", bq::make_tree<Tree>({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}})},
        {"object", bq::make_tree<Tree>({{"a", "1"}, {"b", "2"}})},
        {"items with the empty key",
         bq::make_tree<Tree>({{bq::self, "p"}, {bq::append(""sv), "a"}, {bq::append(""sv), "b"}})},
        {"items with a key",
         bq::make_tree<Tree>({{bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}})},
        {"pairs",
         bq::make_tree<Tree>(
             {{bq::append("a"sv), "1"}, {bq::append("b"sv), "2"}, {bq::append("a"sv), "3"}})},
        {"payload beside children", bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}})},
        {"nested", bq::make_tree<Tree>({{"a", {{"b", {{"c", {{"d", "deep"}}}}}}}})},
        {"marker keys", bq::make_tree<Tree>({{"$", "1"},
                                             {"$$x", "2"},
                                             {"$schema", "3"},
                                             {"$b64", "4"},
                                             {"$key", "5"},
                                             {"$items", "6"},
                                             {"$pairs", "7"},
                                             {"$b64:AQ", "8"},
                                             {"$b64:!!", "9"},
                                             {"", "10"}})},
        {"binary keys and payloads", bq::make_tree<Tree>({{"nul", "a\x00z"sv},
                                                          {"ill-formed", "\xFF\xC0\x80"},
                                                          {"controls", "\x01\x1F\x7F"},
                                                          {"\x00k"sv, "v"},
                                                          {"\xFE", "v"},
                                                          {"\x01", {{"x", "y"}}}})},
        {"small text", bq::make_tree<Tree>({{"small", std::string_view(small)}})},
        {"large text", bq::make_tree<Tree>({{"large", std::string_view(large)}})},
    };
}

// CSV gives its own (a list of rows).
template <class Format>
struct limit_documents {
    template <class Tree>
    static Tree sink_full() {
        return bq::make_tree<Tree>({{"a", {{"b", "cd"}, {"e", "fgh"}}}});
    }

    template <class Tree>
    static Tree depth() {
        return bq::make_tree<Tree>({{"a", {{"b", {{"c", "d"}}}}}});
    }

    template <class Tree>
    static Tree entries() {
        return bq::make_tree<Tree>({{"a", {{"b", "1"}}}, {"c", {{"d", "2"}, {"e", "3"}}}});
    }
};

template <>
struct limit_documents<std::remove_cvref_t<decltype(bq::csv)>> {
    template <class Tree>
    static Tree sink_full() {
        return bq::make_tree<Tree>({{bq::append(""sv), {{"a", "bcd"}, {"e", "fgh"}}}});
    }

    template <class Tree>
    static Tree entries() {
        return bq::make_tree<Tree>({{bq::append(""sv), {{"a", "1"}, {"b", "2"}}},
                                    {bq::append(""sv), {{"a", "3"}, {"b", "4"}}}});
    }
};

template <class S>
using documents_of = limit_documents<typename S::format_type>;

template <class Tree>
std::vector<named_document<Tree>> invalid_annotations() {
    return {
        {"unknown attribute", bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"$bq:q", "v"}}}})},
        {"unassigned start byte", bq::make_tree<Tree>({{"a", "x"}, {"$bq:#x", "y"}})},
        {"typed value as a payload", bq::make_tree<Tree>({{"a", "$bq:(int)1"}})},
        {"malformed container descriptor", bq::make_tree<Tree>({{"a", "$bq:[x"}})},
        {"unknown type",
         bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"$bq:t", "no_such_type"}}}})},
        {"attribute with children",
         bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"$bq:t", {{"b", "c"}}}}}})},
    };
}

} // namespace

BOOST_AUTO_TEST_SUITE(format_conformance)

BOOST_AUTO_TEST_CASE_TEMPLATE(every_native_document_reads_back_unchanged, S, native_subjects) {
    using Tree = typename S::tree;
    for (auto const& [name, tree] : native_documents<Tree>()) {
        BOOST_TEST_CONTEXT(name) {
            auto const [written, out] = write_all<S>(tree, bq::profile::native);
            BOOST_TEST_REQUIRE(written);
            auto const back = read_direct_and_streamed<Tree>(S::format, out, bq::profile::native);
            BOOST_TEST_REQUIRE(back.has_value());
            BOOST_TEST((*back == tree));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_invalid_annotation_fails_to_write_as_invalid_value, S,
                              annotated_subjects) {
    using Tree = typename S::tree;
    for (auto const& [name, tree] : invalid_annotations<Tree>()) {
        BOOST_TEST_CONTEXT(name) {
            typename S::buffer out;
            auto const result = S::format.write(
                tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel),
                bq::profile::interop);
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST(
                bq::test::matches_only(result.error().code, bq::format::errc::invalid_value));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_full_output_fails_with_sink_full_at_its_size, S, subjects) {
    using Tree = typename S::tree;
    auto const tree = documents_of<S>::template sink_full<Tree>();
    for_each_profile<S>([&](auto profile) {
        auto const [written, full] = write_all<S>(tree, profile);
        BOOST_TEST_REQUIRE(written);
        BOOST_TEST_REQUIRE(!full.empty());
        for (auto const size : {std::size_t{0}, full.size() - 1}) {
            BOOST_TEST_CONTEXT("output size " << size) {
                auto out = full;
                out.resize(size);
                std::ranges::fill(out, typename S::buffer::value_type{});
                auto const result = S::format.write(tree, std::span(out), profile);
                BOOST_TEST_REQUIRE(!result.has_value());
                BOOST_TEST(
                    bq::test::matches_only(result.error().code, bq::format::errc::sink_full));
                BOOST_TEST(result.error().offset == size);
                BOOST_TEST(std::ranges::equal(out, std::span(full).first(size)));
            }
        }
    });
}

template <class S, class SetLimit>
void the_smallest_limit_reads_and_one_less_fails(typename S::tree const& tree, SetLimit set_limit,
                                                 bq::format::errc condition) {
    using Tree = typename S::tree;
    auto const [written, out] =
        write_all<S>(tree, bq::test::profile_value<typename S::profiles::default_profile>());
    BOOST_TEST_REQUIRE(written);
    constexpr std::size_t search_limit = 64;
    std::size_t smallest = 1;
    for (; smallest <= search_limit; ++smallest) {
        typename S::read_options options;
        set_limit(options, smallest);
        if (read_direct_and_streamed<Tree>(S::format, out, options).has_value()) {
            break;
        }
    }
    BOOST_TEST_REQUIRE(smallest <= search_limit);
    BOOST_TEST_REQUIRE(smallest > 1);
    typename S::read_options options;
    set_limit(options, smallest);
    BOOST_TEST((read_direct_and_streamed<Tree>(S::format, out, options) == tree));
    set_limit(options, smallest - 1);
    auto const result = read_direct_and_streamed<Tree>(S::format, out, options);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST(bq::test::matches_only(result.error().code, condition));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(one_level_less_than_needed_fails_with_depth_limit, S,
                              depth_limited_subjects) {
    using Tree = typename S::tree;
    the_smallest_limit_reads_and_one_less_fails<S>(
        documents_of<S>::template depth<Tree>(),
        [](auto& options, std::size_t limit) { options.max_depth = limit; },
        bq::format::errc::depth_limit);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(one_entry_less_than_needed_fails_with_entry_limit, S,
                              entry_limited_subjects) {
    using Tree = typename S::tree;
    the_smallest_limit_reads_and_one_less_fails<S>(
        documents_of<S>::template entries<Tree>(),
        [](auto& options, std::size_t limit) { options.max_entries = limit; },
        bq::format::errc::entry_limit);
}

BOOST_AUTO_TEST_SUITE_END()
