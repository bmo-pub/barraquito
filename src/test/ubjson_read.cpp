#include <bq/doc.hpp>
#include <bq/format/ubjson.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "support.hpp"
#include "ubjson_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <initializer_list>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::ubjson::fails_at;
using bq::test::ubjson::reads_as;
using bq::test::ubjson::ub;

using errc = bq::format::ubjson::read_errc;

struct malformed {
    std::string_view input;
    errc expected;
    std::size_t offset;
};

template <class Tree>
void check_failures(std::initializer_list<malformed> cases,
                    bq::format::ubjson::read_options options = {}) {
    for (auto const& [input, expected, offset] : cases) {
        BOOST_TEST_INFO("input " << input);
        BOOST_TEST(fails_at<Tree>(ub(input), expected, offset, options));
    }
}

} // namespace

BOOST_AUTO_TEST_SUITE(ubjson_read)

// Spec "Native Profile": `S` is the Payload.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_string_is_the_payload, Tree, documents) {
    BOOST_TEST(reads_as(ub("Si<03>abc"), bq::make_tree<Tree>({{bq::self, "abc"}})));
    BOOST_TEST(reads_as(ub("Si<00>"), Tree()));
    BOOST_TEST(reads_as(ub("SU<03>abc"), bq::make_tree<Tree>({{bq::self, "abc"}})));
    BOOST_TEST(
        reads_as(ub("SL<00 00 00 00 00 00 00 01>a"), bq::make_tree<Tree>({{bq::self, "a"}})));
}

// Spec "Native Profile": `S` keeps its bytes, also when they are not UTF-8.
BOOST_AUTO_TEST_CASE_TEMPLATE(strings_keep_their_bytes_when_they_are_not_utf8, Tree, documents) {
    BOOST_TEST(reads_as(ub("Si<02><ff><fe>"), bq::make_tree<Tree>({{bq::self, "\xFF\xFE"}})));
    BOOST_TEST(reads_as(ub("{i<01><ff>Si<00>}"), bq::make_tree<Tree>({{"\xFF"}})));
}

// Spec "Native Profile": objects and arrays are Entries.
BOOST_AUTO_TEST_CASE_TEMPLATE(objects_are_entries_with_keys_and_arrays_entries_with_empty_keys,
                              Tree, documents) {
    auto const expected = bq::make_tree<Tree>({
        {"a", "1"},
        {"b", {{bq::append(""sv), "x"}, {bq::append(""sv), "y"}}},
    });
    BOOST_TEST(reads_as(ub("{i<01>aSi<01>1i<01>b[Si<01>xSi<01>y]}"), expected));
    BOOST_TEST(reads_as(ub("{#i<02>i<01>aSi<01>1i<01>b[#i<02>Si<01>xSi<01>y"), expected));
    BOOST_TEST(reads_as(ub("[$S#i<02>i<01>xi<01>y"),
                        bq::make_tree<Tree>({{bq::append(""sv), "x"}, {bq::append(""sv), "y"}})));
}

// Spec "Native Profile": `Z`, `""`, `{}` and `[]` are an empty Entry.
BOOST_AUTO_TEST_CASE_TEMPLATE(empty_strings_objects_and_arrays_are_empty_entries, Tree, documents) {
    BOOST_TEST(reads_as(ub("{i<01>aSi<00>i<01>b{}i<01>c[#i<00>}"),
                        bq::make_tree<Tree>({{"a"}, {"b"}, {"c"}})));
    BOOST_TEST(reads_as(ub("{}"), Tree()));
    BOOST_TEST(reads_as(ub("[]"), Tree()));
    BOOST_TEST(reads_as(ub("{#i<00>"), Tree()));
    BOOST_TEST(reads_as(ub("[#i<00>"), Tree()));
}

// Spec "Well-formedness and limits": repeated keys read as Entries in input order.
BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_keys_read_as_entries_in_input_order, Tree, documents) {
    BOOST_TEST(
        reads_as(ub("{i<01>kSi<01>1i<01>jSi<01>2i<01>kSi<01>3}"), bq::make_tree<Tree>({
                                                                      {bq::append("k"sv), "1"},
                                                                      {"j", "2"},
                                                                      {bq::append("k"sv), "3"},
                                                                  })));
}

// Spec "Native Profile": keys `$`, `$key`, `$items`, `$pairs` fit as in ADR 0012.
BOOST_AUTO_TEST_CASE_TEMPLATE(markers_that_fit_their_form_become_payloads_and_sequences, Tree,
                              documents) {
    BOOST_TEST(reads_as(ub("{i<01>$Si<01>pi<01>kSi<01>v}"),
                        bq::make_tree<Tree>({{bq::self, "p"}, {"k", "v"}})));
    BOOST_TEST(reads_as(ub("{i<04>$keySi<01>ki<06>$items[Si<01>1Si<01>2]}"),
                        bq::make_tree<Tree>({{bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}})));
    BOOST_TEST(reads_as(ub("{i<06>$pairs[{i<01>aSi<01>1}{i<01>aSi<01>2}]}"),
                        bq::make_tree<Tree>({{bq::append("a"sv), "1"}, {bq::append("a"sv), "2"}})));
    BOOST_TEST(reads_as(ub("{i<03>$$xSi<01>1i<01>$[Si<01>a]}"),
                        bq::make_tree<Tree>({{"$x", "1"}, {"$", {{bq::append(""sv), "a"}}}})));
}

// Spec "Wire format": in `$Z`, `$T`, `$F` containers the elements have no bytes.
BOOST_AUTO_TEST_CASE_TEMPLATE(zero_size_elements_have_no_bytes, Tree, documents) {
    BOOST_TEST(reads_as(
        ub("[$Z#i<03>"),
        bq::make_tree<Tree>({{bq::append(""sv)}, {bq::append(""sv)}, {bq::append(""sv)}})));
    BOOST_TEST(reads_as(ub("{$Z#i<02>i<01>ai<01>b"), bq::make_tree<Tree>({{"a"}, {"b"}})));
}

// Spec "Well-formedness and limits": stand-in for `[$Z#L` 2^62 without `max_entries`.
BOOST_AUTO_TEST_CASE_TEMPLATE(zero_size_elements_are_not_held_to_the_input_size, Tree, documents) {
    auto const result = bq::test::ubjson::read<Tree>(ub("[$Z#U<c8>"));
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(result->children().size() == 200u);
}

// Spec "Wire format": `$[` and `${` are type markers.
BOOST_AUTO_TEST_CASE_TEMPLATE(arrays_and_objects_can_be_the_element_type, Tree, documents) {
    auto const arrays = bq::make_tree<Tree>({
        {bq::append(""sv)},
        {bq::append(""sv), {{bq::append(""sv), "a"}}},
    });
    BOOST_TEST(reads_as(ub("[$[#i<02>#i<00>#i<01>Si<01>a"), arrays));
    BOOST_TEST(reads_as(ub("[$[#i<02>]Si<01>a]"), arrays));
    BOOST_TEST(reads_as(ub("[$[#i<02>$S#i<00>$S#i<01>i<01>a"), arrays));
    auto const objects = bq::make_tree<Tree>({
        {bq::append(""sv), {{"k", "v"}}},
        {bq::append(""sv)},
    });
    BOOST_TEST(reads_as(ub("[${#i<02>i<01>kSi<01>v}}"), objects));
    BOOST_TEST(reads_as(ub("{${#i<01>i<01>o#i<01>i<01>kSi<01>v"),
                        bq::make_tree<Tree>({{"o", {{"k", "v"}}}})));
}

// Spec "Native Profile": `[$U#n` is a binary Payload.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_uint8_packed_array_is_a_binary_payload, Tree, documents) {
    BOOST_TEST(
        reads_as(ub("[$U#i<03><00><01><ff>"), bq::make_tree<Tree>({{bq::self, "\x00\x01\xFF"sv}})));
    BOOST_TEST(reads_as(ub("[$U#i<00>"), Tree()));
    BOOST_TEST(reads_as(ub("{i<01>b[$U#i<02>ab}"), bq::make_tree<Tree>({{"b", "ab"}})));
    BOOST_TEST(reads_as(ub("[$[#i<01>$U#i<01>a"), bq::make_tree<Tree>({{bq::append(""sv), "a"}})));
}

// Spec "Well-formedness and limits": a `[$U#n` array is one Entry.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_uint8_packed_array_is_one_entry_and_no_depth, Tree, documents) {
    auto const data = ub("[$U#i<03>abc");
    BOOST_TEST(bq::test::ubjson::read<Tree>(data, {.max_depth = 1, .max_entries = 1}).has_value());
    BOOST_TEST(fails_at<Tree>(ub("[$U#i<05>ab"), errc::unexpected_end, 8));
    BOOST_TEST(fails_at<Tree>(ub("[$U#L<00 00 01 00 00 00 00 00>a"), errc::unexpected_end, 14));
}

// Spec "Native Profile": folding of each marker.
BOOST_AUTO_TEST_CASE_TEMPLATE(each_value_marker_folds_to_text, Tree, documents) {
    struct folded {
        std::string_view input;
        std::string_view text;
    };
    for (auto const& [input, text] : {
             folded{"i<05>", "5"},
             folded{"i<ff>", "-1"},
             folded{"U<c8>", "200"},
             folded{"I<01 00>", "256"},
             folded{"l<ff ff ff ff>", "-1"},
             folded{"L<7f ff ff ff ff ff ff ff>", "9223372036854775807"},
             folded{"L<80 00 00 00 00 00 00 00>", "-9223372036854775808"},
             folded{"D<3f f0 00 00 00 00 00 00>", "1"},
             folded{"D<3f b9 99 99 99 99 99 9a>", "0.1"},
             folded{"d<3d cc cc cd>", "0.1"},
             folded{"d<7f 80 00 00>", "inf"},
             folded{"D<ff f0 00 00 00 00 00 00>", "-inf"},
             folded{"D<7f f8 00 00 00 00 00 00>", "nan"},
             folded{"T", "true"},
             folded{"F", "false"},
             folded{"Z", ""},
             folded{"Hi<04>-1.5", "-1.5"},
             folded{"Hi<14>18446744073709551616", "18446744073709551616"},
             folded{"Ca", "a"},
         }) {
        BOOST_TEST_INFO("input " << input);
        BOOST_TEST(reads_as(ub(input), bq::make_tree<Tree>({{bq::self, text}})));
    }
    BOOST_TEST(reads_as(ub("{i<01>$T}"), bq::make_tree<Tree>({{bq::self, "true"}})));
}

// Spec "Native Profile": other packed arrays fold to sequences of element texts.
BOOST_AUTO_TEST_CASE_TEMPLATE(other_packed_arrays_fold_to_sequences_of_element_texts, Tree,
                              documents) {
    auto const items = [](std::initializer_list<std::string_view> texts) {
        Tree tree;
        for (auto const text : texts) {
            tree.children()
                .emplace_back(std::string_view())
                .second.payload()
                .assign_range(std::as_bytes(std::span(text)));
        }
        return tree;
    };
    BOOST_TEST(reads_as(ub("[$I#i<03><00 01><ff ff><01 00>"), items({"1", "-1", "256"})));
    BOOST_TEST(reads_as(ub("[$i#i<02><05><80>"), items({"5", "-128"})));
    BOOST_TEST(reads_as(ub("[$l#i<01><00 00 00 07>"), items({"7"})));
    BOOST_TEST(reads_as(ub("[$L#i<01><ff ff ff ff ff ff ff fe>"), items({"-2"})));
    BOOST_TEST(reads_as(ub("[$d#i<02><3d cc cc cd><ff 80 00 00>"), items({"0.1", "-inf"})));
    BOOST_TEST(reads_as(ub("[$D#i<01><3f f0 00 00 00 00 00 00>"), items({"1"})));
    BOOST_TEST(reads_as(ub("[$C#i<02>ab"), items({"a", "b"})));
    BOOST_TEST(reads_as(ub("[$T#i<02>"), items({"true", "true"})));
    BOOST_TEST(reads_as(ub("[$F#i<01>"), items({"false"})));
    BOOST_TEST(reads_as(ub("[$H#i<02>i<01>1i<03>2.5"), items({"1", "2.5"})));
    auto const data = ub("[$I#i<03><00 01><ff ff><01 00>");
    BOOST_TEST(bq::test::ubjson::read<Tree>(data, {.max_entries = 4}).has_value());
    BOOST_TEST(fails_at<Tree>(data, errc::entry_limit, 0, {.max_entries = 3}));
}

// Spec "Native Profile": typed objects read as ordinary containers.
BOOST_AUTO_TEST_CASE_TEMPLATE(typed_objects_read_as_ordinary_objects, Tree, documents) {
    BOOST_TEST(reads_as(ub("{$i#i<02>i<01>a<01>i<01>b<ff>"),
                        bq::make_tree<Tree>({{"a", "1"}, {"b", "-1"}})));
    BOOST_TEST(reads_as(ub("{$T#i<01>i<01>a"), bq::make_tree<Tree>({{"a", "true"}})));
    BOOST_TEST(reads_as(ub("{$S#i<01>i<01>ai<01>x"), bq::make_tree<Tree>({{"a", "x"}})));
    BOOST_TEST(reads_as(ub("{$U#i<01>i<01>a<c8>"), bq::make_tree<Tree>({{"a", "200"}})));
}

// Spec "Native Profile": `$b64:` keys and `{"$b64": "…"}` fit as binary.
BOOST_AUTO_TEST_CASE_TEMPLATE(binary_markers_fit_as_binary_keys_and_payloads, Tree, documents) {
    BOOST_TEST(reads_as(ub("{i<07>$b64:/wSi<01>1}"), bq::make_tree<Tree>({{"\xFF", "1"}})));
    // {"$b64": "/w"}, the JSON spelling of a binary Payload.
    BOOST_TEST(reads_as(ub("{i<04>$b64Si<02>/w}"), bq::make_tree<Tree>({{bq::self, "\xFF"}})));
    // {"$b64": "!"}: not base64, so a Key.
    BOOST_TEST(reads_as(ub("{i<04>$b64Si<01>!}"), bq::make_tree<Tree>({{"$b64", "!"}})));
}

// Spec "Wire format": `N` is skipped and does not count toward `#`.
BOOST_AUTO_TEST_CASE_TEMPLATE(no_ops_are_skipped_and_not_counted, Tree, documents) {
    auto const one = bq::make_tree<Tree>({{bq::append(""sv), "a"}});
    BOOST_TEST(reads_as(ub("N[NSi<01>aN]N"), one));
    BOOST_TEST(reads_as(ub("[#i<01>NNSi<01>a"), one));
    BOOST_TEST(reads_as(ub("NNSi<01>aNN"), bq::make_tree<Tree>({{bq::self, "a"}})));
    auto const member = bq::make_tree<Tree>({{"k", "v"}});
    BOOST_TEST(reads_as(ub("{Ni<01>kNSi<01>vN}"), member));
    BOOST_TEST(reads_as(ub("{#i<01>Ni<01>kNSi<01>v"), member));
}

// Spec "Well-formedness and limits": one case per `syntax` kind with its offset.
BOOST_AUTO_TEST_CASE_TEMPLATE(each_syntax_error_reports_its_offset, Tree, documents) {
    check_failures<Tree>({
        // Unknown markers.
        {"A", errc::syntax, 0},
        {"[A]", errc::syntax, 1},
        {"$", errc::syntax, 0},
        // An end marker where a value is expected, or the wrong one.
        {"]", errc::syntax, 0},
        {"}", errc::syntax, 0},
        {"[#i<01>]", errc::syntax, 4},
        {"[}", errc::syntax, 1},
        {"{i<01>a]", errc::syntax, 4},
        {"{i<01>a}", errc::syntax, 4},
        {"{#i<01>}", errc::syntax, 4},
        // A key position that holds anything but a length.
        {"{]", errc::syntax, 1},
        {"{Si<01>aSi<00>}", errc::syntax, 1},
        {"{#i<01>ZSi<00>", errc::syntax, 4},
        {"{$Z#i<01>Si<01>a", errc::syntax, 6},
        // A length or a count with a non-integer marker or a negative value.
        {"SZ", errc::syntax, 1},
        {"Sd<00 00 00 00>", errc::syntax, 1},
        {"Si<ff>", errc::syntax, 1},
        {"Hi<ff>", errc::syntax, 1},
        {"{i<ff>", errc::syntax, 1},
        {"{I<ff ff>", errc::syntax, 1},
        {"[#S", errc::syntax, 2},
        {"[#i<ff>", errc::syntax, 2},
        // `$` without `#`, and `$N`.
        {"[$Si<01>a]", errc::syntax, 3},
        {"[$N#i<01>", errc::syntax, 2},
        {"[$]", errc::syntax, 2},
        // `H` text that is not a JSON number.
        {"Hi<02>01", errc::syntax, 0},
        {"Hi<02>1.", errc::syntax, 0},
        {"Hi<01>+", errc::syntax, 0},
        {"Hi<00>", errc::syntax, 0},
        {"[$H#i<01>i<03>1e+", errc::syntax, 6},
        // A `C` byte above 127.
        {"C<80>", errc::syntax, 0},
        {"[$C#i<02>a<ff>", errc::syntax, 7},
    });
}

// Spec "Wire format": a negative count is `syntax`.
BOOST_AUTO_TEST_CASE_TEMPLATE(negative_counts_are_syntax_errors, Tree, documents) {
    check_failures<Tree>({
        {"[#I<ff ff>", errc::syntax, 2},
        {"[#l<80 00 00 00>", errc::syntax, 2},
        {"[#L<ff ff ff ff ff ff ff ff>", errc::syntax, 2},
        {"{#I<ff ff>", errc::syntax, 2},
        {"{#l<ff ff ff ff>", errc::syntax, 2},
        {"{#L<80 00 00 00 00 00 00 00>", errc::syntax, 2},
        {"[$S#i<fe>", errc::syntax, 4},
    });
}

// Spec "Well-formedness and limits": `H` text that is a JSON number reads.
BOOST_AUTO_TEST_CASE_TEMPLATE(well_formed_numbers_and_high_precision_text_read, Tree, documents) {
    BOOST_TEST(reads_as(ub("Hi<08>-1.5e+10"), bq::make_tree<Tree>({{bq::self, "-1.5e+10"}})));
    BOOST_TEST(reads_as(ub("Hi<01>0"), bq::make_tree<Tree>({{bq::self, "0"}})));
}

// Spec "Well-formedness and limits": truncation inside a number, a length, a string and a
// container.
BOOST_AUTO_TEST_CASE_TEMPLATE(truncation_inside_a_value_is_an_unexpected_end, Tree, documents) {
    check_failures<Tree>({
        {"", errc::unexpected_end, 0},
        {"N", errc::unexpected_end, 1},
        {"I<01>", errc::unexpected_end, 2},
        {"D<00 00>", errc::unexpected_end, 3},
        {"S", errc::unexpected_end, 1},
        {"SI<00>", errc::unexpected_end, 3},
        {"Si<03>ab", errc::unexpected_end, 5},
        {"C", errc::unexpected_end, 1},
        {"[", errc::unexpected_end, 1},
        {"[Si<00>", errc::unexpected_end, 4},
        {"[$", errc::unexpected_end, 2},
        {"[$S", errc::unexpected_end, 3},
        {"[#", errc::unexpected_end, 2},
        {"[#i<02>Z", errc::unexpected_end, 5},
        {"{i<01>a", errc::unexpected_end, 4},
        {"{i<02>a", errc::unexpected_end, 4},
    });
}

// Spec "Well-formedness and limits": a size beyond the sized input fails at once.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_size_beyond_the_input_fails_at_once, Tree, documents) {
    check_failures<Tree>(
        {
            {"[#L<00 00 01 00 00 00 00 00>", errc::unexpected_end, 11},
            {"SL<00 00 01 00 00 00 00 00>a", errc::unexpected_end, 11},
            {"{#L<00 00 01 00 00 00 00 00>", errc::unexpected_end, 11},
            // A typed object whose count is larger than the input.
            {"{$i#i<05>i<01>a<01>", errc::unexpected_end, 10},
            {"[$D#i<02><00 00 00 00 00 00 00 00>", errc::unexpected_end, 14},
        },
        // The input-size check, not the default `max_entries`, rejects the size.
        {.max_entries = 0});
}

// Spec "Well-formedness and limits": the count check runs only for sized input.
BOOST_AUTO_TEST_CASE_TEMPLATE(truncated_and_ill_formed_input_fails_by_input_kind, Tree, documents) {
    auto const data = ub("[#i<05>A");
    auto const sized = bq::ubjson.read<Tree>(data);
    auto const streamed =
        bq::ubjson.read<Tree>(bq::test::input_only(std::as_bytes(std::span(data))));
    BOOST_TEST_REQUIRE(!sized.has_value());
    BOOST_TEST_REQUIRE(!streamed.has_value());
    BOOST_TEST((sized.error() == bq::format::ubjson::read_error{errc::unexpected_end, 5}));
    BOOST_TEST((streamed.error() == bq::format::ubjson::read_error{errc::syntax, 4}));
}

// Spec "Wire format": bytes after the root, other than `N`, are `trailing_data`.
BOOST_AUTO_TEST_CASE_TEMPLATE(bytes_after_the_root_are_trailing_data, Tree, documents) {
    check_failures<Tree>({
        {"ZZ", errc::trailing_data, 1},
        {"[]Z", errc::trailing_data, 2},
        {"ZNNZ", errc::trailing_data, 3},
        {"Z]", errc::trailing_data, 1},
    });
}

// Spec "Well-formedness and limits": `max_depth` at and above the limit.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_depth_limit_counts_nested_containers, Tree, documents) {
    auto const nested = ub("[[Z]]");
    BOOST_TEST(bq::test::ubjson::read<Tree>(nested, {.max_depth = 2}).has_value());
    BOOST_TEST(fails_at<Tree>(nested, errc::depth_limit, 1, {.max_depth = 1}));
    auto const typed = ub("[$[#i<01>]");
    BOOST_TEST(bq::test::ubjson::read<Tree>(typed, {.max_depth = 2}).has_value());
    BOOST_TEST(fails_at<Tree>(typed, errc::depth_limit, 6, {.max_depth = 1}));
    BOOST_TEST(fails_at<Tree>(ub("{i<01>a{}}"), errc::depth_limit, 4, {.max_depth = 1}));
}

// Spec "Well-formedness and limits": `max_entries` at and above the limit.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_entry_limit_counts_the_root_and_each_entry, Tree, documents) {
    auto const counted = ub("[#i<02>ZZ");
    BOOST_TEST(bq::test::ubjson::read<Tree>(counted, {.max_entries = 3}).has_value());
    BOOST_TEST(fails_at<Tree>(counted, errc::entry_limit, 0, {.max_entries = 2}));
    auto const marked = ub("[ZZ]");
    BOOST_TEST(bq::test::ubjson::read<Tree>(marked, {.max_entries = 3}).has_value());
    BOOST_TEST(fails_at<Tree>(marked, errc::entry_limit, 2, {.max_entries = 2}));
    auto const object = ub("{i<01>aZi<01>bZ}");
    BOOST_TEST(bq::test::ubjson::read<Tree>(object, {.max_entries = 3}).has_value());
    BOOST_TEST(fails_at<Tree>(object, errc::entry_limit, 5, {.max_entries = 2}));
}

// Spec "Well-formedness and limits": a count over `max_entries` fails before anything is reserved.
BOOST_AUTO_TEST_CASE(a_huge_count_fails_with_entry_limit_before_any_entry) {
    BOOST_TEST(fails_at<bq::doc>(ub("[#L<00 00 01 00 00 00 00 00>Z"), errc::entry_limit, 0,
                                 {.max_entries = 100}));
    BOOST_TEST(fails_at<bq::doc>(ub("[$Z#L<40 00 00 00 00 00 00 00>"), errc::entry_limit, 0,
                                 {.max_entries = 100}));
}

// Spec "Public API": reader input is any `byte_element_range`.
BOOST_AUTO_TEST_CASE(input_is_any_range_of_byte_elements) {
    auto const expected = bq::make_doc({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}});
    auto const data = ub("[Si<01>aSi<01>b]");
    auto const as_bytes = std::as_bytes(std::span(data));
    BOOST_TEST((bq::ubjson.read(data) == expected));
    BOOST_TEST((bq::ubjson.read(std::string_view(data)) == expected));
    BOOST_TEST((bq::ubjson.read(as_bytes) == expected));
    BOOST_TEST(
        (bq::ubjson.read(std::vector<std::byte>(as_bytes.begin(), as_bytes.end())) == expected));
    BOOST_TEST((bq::ubjson.read(std::vector<unsigned char>(data.begin(), data.end())) == expected));
    BOOST_TEST((bq::ubjson.read(std::vector<signed char>(data.begin(), data.end())) == expected));
    BOOST_TEST((bq::ubjson.read(bq::test::input_only(as_bytes)) == expected));
    BOOST_TEST((bq::ubjson.read(bq::test::input_only(std::string_view(data))) == expected));
    BOOST_TEST((bq::ubjson.read(data, bq::profile::native, {.max_entries = 3}) == expected));
    BOOST_TEST((bq::ubjson.read(data, bq::profile::interop).has_value()));
}

// Spec "Public API": ADR 0019, a string literal gives `trailing_data`.
BOOST_AUTO_TEST_CASE(a_bounded_array_is_read_whole_and_a_string_literal_has_trailing_data) {
    unsigned char const array[] = {'S', 'i', 0x01, 'a'};
    BOOST_TEST((bq::ubjson.read(array) == bq::make_doc({{bq::self, "a"}})));
    auto const literal = bq::ubjson.read("Si\x01"
                                         "a");
    BOOST_TEST_REQUIRE(!literal.has_value());
    BOOST_TEST((literal.error() == bq::format::ubjson::read_error{errc::trailing_data, 4}));
}

// Spec "Public API": allocator overloads.
BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_and_reaches_every_entry) {
    std::string const key = "a key too long for the small string buffer";
    std::string const payload = "a payload too long for the inline buffer";
    auto const data = ub("{i<2a>") + key + ub("[Si<28>") + payload + "]}";
    bq::test::counting_resource counting;
    std::pmr::monotonic_buffer_resource arena(&counting);
    std::optional<bq::test::pmr_doc> result;
    std::pmr::polymorphic_allocator<> const allocator(&arena);
    result = bq::ubjson.read<bq::test::pmr_doc>(data, {}, allocator).value();
    BOOST_TEST((bq::ubjson.read<bq::test::pmr_doc>(data, allocator).value() == *result));
    BOOST_TEST((bq::ubjson.read<bq::test::pmr_doc>(data, bq::profile::native, allocator).value() ==
                *result));
    BOOST_TEST(
        (bq::ubjson.read<bq::test::pmr_doc>(data, bq::profile::native, {}, allocator).value() ==
         *result));
    BOOST_TEST(
        bq::ubjson.read<bq::test::pmr_doc>(data, bq::profile::interop, allocator).has_value());
    BOOST_TEST(
        bq::ubjson.read<bq::test::pmr_doc>(data, bq::profile::interop, {}, allocator).has_value());
    BOOST_TEST(!counting.allocations.empty());
    BOOST_TEST(result->get_allocator().resource() == &arena);
    auto const& [read_key, list] = *result->children().begin();
    BOOST_TEST(read_key.get_allocator().resource() == &arena);
    BOOST_TEST(list.get_allocator().resource() == &arena);
    BOOST_TEST(
        (*result == bq::make_tree<bq::test::pmr_doc>({
                        {std::string_view(key), {{bq::append(""sv), std::string_view(payload)}}},
                    })));
}

// Spec "Public API": only allocator exceptions propagate.
BOOST_AUTO_TEST_CASE(allocator_exceptions_pass_through) {
    auto const data = ub("[Si<28>") + std::string(40, 'p') + "]";
    bq::test::switchable_resource failing;
    failing.failing = true;
    std::pmr::polymorphic_allocator<> const allocator(&failing);
    BOOST_CHECK_THROW((void)bq::ubjson.read<bq::test::pmr_doc>(data, {}, allocator),
                      std::bad_alloc);
}

BOOST_AUTO_TEST_SUITE_END()
