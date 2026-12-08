#include <bq/doc.hpp>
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
#include <bq/format/error.hpp>
#include <bq/format/frontend.hpp>
#if BQ_FORMAT_JSON
#include <bq/format/json.hpp>
#endif
#if BQ_FORMAT_MSGPACK
#include <bq/format/msgpack.hpp>
#endif
#include <bq/format/profile.hpp>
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
#endif
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "stack_support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <ios>
#include <iterator>
#include <optional>
#include <ostream>
#include <ranges>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace std::string_view_literals;
using bq::test::read_direct_and_streamed;

struct reader_limits {
    std::size_t max_depth;
    std::size_t max_entries;
};

// ADR 0052: default reader limits by Format tier.
inline constexpr reader_limits bqd_data{.max_depth = 64, .max_entries = 4194304};
inline constexpr reader_limits configuration{.max_depth = 32, .max_entries = 16384};
inline constexpr reader_limits text_data{.max_depth = 64, .max_entries = 1048576};
inline constexpr reader_limits binary_data{.max_depth = 64, .max_entries = 4194304};

template <auto const& Format, bool Annotations, reader_limits const& Tier>
struct adapter {
    static constexpr auto const& format = Format;
    static constexpr bool has_annotations = Annotations;
    static constexpr reader_limits const& tier = Tier;
};

using adapters = decltype(std::tuple_cat(
#if BQ_FORMAT_BQD
    std::tuple<adapter<bq::bqd, false, bqd_data>>(),
#endif
#if BQ_FORMAT_BQZ
    std::tuple<adapter<bq::bqz, false, bqd_data>>(),
#endif
#if BQ_FORMAT_JSON
    std::tuple<adapter<bq::json, true, text_data>>(),
#endif
#if BQ_FORMAT_YAML
    std::tuple<adapter<bq::yaml, true, text_data>>(),
#endif
#if BQ_FORMAT_TOML
    std::tuple<adapter<bq::toml, true, configuration>>(),
#endif
#if BQ_FORMAT_XML
    std::tuple<adapter<bq::xml, false, text_data>>(),
#endif
#if BQ_FORMAT_CSV
    std::tuple<adapter<bq::csv, false, text_data>>(),
#endif
#if BQ_FORMAT_UE_INI
    std::tuple<adapter<bq::ue_ini, false, configuration>>(),
#endif
#if BQ_FORMAT_CBOR
    std::tuple<adapter<bq::cbor, true, binary_data>>(),
#endif
#if BQ_FORMAT_MSGPACK
    std::tuple<adapter<bq::msgpack, true, binary_data>>(),
#endif
#if BQ_FORMAT_UBJSON
    std::tuple<adapter<bq::ubjson, true, binary_data>>(),
#endif
#if BQ_FORMAT_BSON
    std::tuple<adapter<bq::bson, true, binary_data>>(),
#endif
    std::tuple<>()));

template <class Adapter, class Tree>
struct subject {
    using tree = Tree;
    using format_type = std::remove_cvref_t<decltype(Adapter::format)>;
    using profiles = typename format_type::profiles;
    using read_options = typename format_type::read_options;
    static constexpr auto const& format = Adapter::format;
    static constexpr bool has_annotations = Adapter::has_annotations;
    static constexpr reader_limits const& tier = Adapter::tier;
    static constexpr bool writes_bytes =
        requires(std::span<std::byte> out) { format.write(Tree(), out); };
    using buffer = std::conditional_t<writes_bytes, std::vector<std::byte>, std::string>;
};

template <class Adapter>
using subjects_of = std::tuple<subject<Adapter, bq::doc>, subject<Adapter, bq::pmr::doc>>;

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

// Boost.Test cannot take an empty tuple of test types (a build with few Formats), but takes an
// empty MPL list.
template <class Tuple>
struct test_types_of {
    using type = Tuple;
};

template <>
struct test_types_of<std::tuple<>> {
    using type = boost::mpl::list<>;
};

template <template <class> class Keep, class Tuple>
using test_types = typename test_types_of<typename filtered<Keep, Tuple>::type>::type;

using every_subject = typename all_subjects<adapters>::type;

template <class S>
struct any_subject : std::true_type {};

using subjects = test_types<any_subject, every_subject>;

template <class S>
struct has_native : std::bool_constant<S::profiles::template contains<bq::profile::native_t>> {};

using native_subjects = test_types<has_native, every_subject>;

template <class S>
struct annotated : std::bool_constant<S::has_annotations> {};

using annotated_subjects = test_types<annotated, every_subject>;

template <class S>
    struct has_depth_limit : std::bool_constant < requires(typename S::read_options options) {
    options.max_depth = 1;
}>{};

using depth_limited_subjects = test_types<has_depth_limit, every_subject>;

template <class S>
    struct has_entry_limit : std::bool_constant < requires(typename S::read_options options) {
    options.max_entries = 1;
}>{};

using entry_limited_subjects = test_types<has_entry_limit, every_subject>;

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

// bqd has no Interop Profile.
template <class S>
constexpr auto const& interop_if_any() noexcept {
    if constexpr (S::profiles::template contains<bq::profile::interop_t>) {
        return bq::profile::interop;
    } else {
        return bq::test::profile_value<typename S::profiles::default_profile>();
    }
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

#if BQ_FORMAT_CSV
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
#endif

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

template <class Buffer>
std::string as_characters(Buffer const& buffer) {
    std::string characters(buffer.size(), '\0');
    std::ranges::transform(buffer, characters.begin(),
                           [](auto element) { return static_cast<char>(element); });
    return characters;
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_stream_write_gives_the_bytes_of_a_range_write, S, subjects) {
    using Tree = typename S::tree;
    auto documents = native_documents<Tree>();
    documents.push_back({"sink-full document", documents_of<S>::template sink_full<Tree>()});
    for_each_profile<S>([&](auto profile) {
        for (auto const& [name, tree] : documents) {
            BOOST_TEST_CONTEXT(name << ", profile " << decltype(profile)::name) {
                auto const [written, out] = write_all<S>(tree, profile);
                bq::test::limited_streambuf buffer;
                auto const to_buffer = S::format.write(tree, buffer, profile);
                std::ostringstream stream;
                auto const to_stream = S::format.write(tree, stream, profile);
                BOOST_TEST(to_buffer.has_value() == written);
                BOOST_TEST(to_stream.has_value() == written);
                if (written) {
                    BOOST_TEST(buffer.text() == as_characters(out));
                    BOOST_TEST(stream.str() == as_characters(out));
                    BOOST_TEST(stream.good());
                }
            }
        }
    });
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_short_stream_write_fails_with_sink_full_at_what_the_stream_took, S,
                              subjects) {
    using Tree = typename S::tree;
    auto const tree = documents_of<S>::template sink_full<Tree>();
    for_each_profile<S>([&](auto profile) {
        auto const [written, full] = write_all<S>(tree, profile);
        BOOST_TEST_REQUIRE(written);
        BOOST_TEST_REQUIRE(!full.empty());
        for (auto const size : {std::size_t{0}, full.size() - 1}) {
            BOOST_TEST_CONTEXT("stream capacity " << size) {
                bq::test::limited_streambuf buffer(size);
                std::ostream stream(&buffer);
                auto const result = S::format.write(tree, stream, profile);
                BOOST_TEST_REQUIRE(!result.has_value());
                BOOST_TEST(
                    bq::test::matches_only(result.error().code, bq::format::errc::sink_full));
                BOOST_TEST(result.error().offset == size);
                BOOST_TEST(buffer.text() == as_characters(full).substr(0, size));
                BOOST_TEST(stream.bad());
            }
        }
    });
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_stream_read_gives_the_document_of_a_view_read, S, subjects) {
    using Tree = typename S::tree;
    auto documents = native_documents<Tree>();
    documents.push_back({"sink-full document", documents_of<S>::template sink_full<Tree>()});
    for_each_profile<S>([&](auto profile) {
        for (auto const& [name, tree] : documents) {
            BOOST_TEST_CONTEXT(name << ", profile " << decltype(profile)::name) {
                auto const [written, out] = write_all<S>(tree, profile);
                if (!written) {
                    continue;
                }
                auto const from_view = S::format.template read<Tree>(out, profile);
                BOOST_TEST_REQUIRE(from_view.has_value());
                std::istringstream stream(as_characters(out));
                BOOST_TEST((S::format.template read<Tree>(stream, profile) == from_view));
                BOOST_TEST(stream.rdstate() == std::ios_base::eofbit);
                std::stringbuf buffer(as_characters(out));
                BOOST_TEST((S::format.template read<Tree>(buffer, profile) == from_view));
            }
        }
    });
}

// Unreal INI fails only on its entry limit, always at offset 0.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_stream_read_error_counts_from_the_stream_start_position, S,
                              subjects) {
    using Tree = typename S::tree;
    auto const [written, out] =
        write_all<S>(documents_of<S>::template sink_full<Tree>(), interop_if_any<S>());
    BOOST_TEST_REQUIRE(written);
    auto trailing = out;
    for (char const garbage : "\x01\xFF{"sv) {
        trailing.push_back(static_cast<typename S::buffer::value_type>(garbage));
    }
    typename S::read_options one_entry;
    one_entry.max_entries = 1;
    std::pair<typename S::buffer, typename S::read_options> const cases[] = {{trailing, {}},
                                                                             {out, one_entry}};
    bool some_offset_after_the_start = false;
    for (auto const& [input, options] : cases) {
        auto const from_view = S::format.template read<Tree>(input, options);
        std::istringstream stream("prefix" + as_characters(input));
        stream.seekg(6);
        BOOST_TEST((S::format.template read<Tree>(stream, options) == from_view));
        BOOST_TEST(stream.rdstate() == std::ios_base::eofbit);
        some_offset_after_the_start |= !from_view.has_value() && from_view.error().offset > 0;
    }
    BOOST_TEST((some_offset_after_the_start || S::format_type::name == "ue_ini"));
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

BOOST_AUTO_TEST_CASE_TEMPLATE(default_read_options_have_the_limits_of_the_format_tier, S,
                              subjects) {
    typename S::read_options const options;
    if constexpr (has_depth_limit<S>::value) {
        BOOST_TEST(options.max_depth == S::tier.max_depth);
    }
    if constexpr (has_entry_limit<S>::value) {
        BOOST_TEST(options.max_entries == S::tier.max_entries);
    }
}

template <class Tree>
Tree chain_of_depth(std::size_t depth) {
    Tree root;
    Tree* node = &root;
    for (std::size_t level = 1; level < depth; ++level) {
        node = &node->children().emplace_back("k").second;
    }
    node->children().emplace_back("k").second = bq::make_tree<Tree>({{bq::self, "v"}});
    return root;
}

struct small_stack_outcome {
    bool written = false;
    bool read_back = false;
    std::optional<std::error_code> read_error;
};

template <class S>
small_stack_outcome write_read_and_destroy_on_a_small_stack(std::size_t depth) {
    small_stack_outcome outcome;
    auto work = [&]() noexcept {
        using Tree = typename S::tree;
        auto const tree = chain_of_depth<Tree>(depth);
        auto const [written, out] =
            write_all<S>(tree, bq::test::profile_value<typename S::profiles::default_profile>());
        outcome.written = written;
        if (!written) {
            return;
        }
        auto const back = S::format.template read<Tree>(out);
        if (back.has_value()) {
            outcome.read_back = *back == tree;
        } else {
            outcome.read_error = back.error().code;
        }
    };
    bq::test::run_with_stack(bq::test::small_stack_bytes, work);
    return outcome;
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_document_at_the_default_depth_limit_reads_on_a_1_mib_stack, S,
                              depth_limited_subjects) {
    auto const at_limit = write_read_and_destroy_on_a_small_stack<S>(S::tier.max_depth);
    BOOST_TEST(at_limit.written);
    BOOST_TEST(at_limit.read_back);
    BOOST_TEST(!at_limit.read_error.has_value());

    auto const deeper = write_read_and_destroy_on_a_small_stack<S>(S::tier.max_depth + 1);
    BOOST_TEST(deeper.written);
    BOOST_TEST_REQUIRE(deeper.read_error.has_value());
    BOOST_TEST(bq::test::matches_only(*deeper.read_error, bq::format::errc::depth_limit));
}

BOOST_AUTO_TEST_SUITE_END()
