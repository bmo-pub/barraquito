#include <bq/doc.hpp>
#include <bq/format/annotation.hpp>
#include <bq/format/ubjson.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "ubjson_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

// The spec's UBJSON sources are not available offline; each case names its spec rule instead.

namespace {

using namespace std::string_view_literals;

using bq::format::ubjson::optimization;
using bq::profile::interop_t;
using bq::test::documents;
using bq::test::ubjson::interop_reads_as;
using bq::test::ubjson::interop_round_trips;
using bq::test::ubjson::interop_write_fails_at;
using bq::test::ubjson::ub;
using bq::test::ubjson::written;

using cases = std::initializer_list<std::pair<std::string_view, std::string_view>>;

template <class Tree>
Tree typed(std::string_view payload, std::string_view type) {
    return bq::make_tree<Tree>({{bq::self, payload}, {"$bq:t", type}});
}

template <class Tree>
Tree untyped(std::string_view payload) {
    return bq::make_tree<Tree>({{bq::self, payload}});
}

template <class Tree>
bool reads_typed(std::string_view input, std::string_view payload, std::string_view type) {
    return interop_reads_as(ub(input), typed<Tree>(payload, type));
}

} // namespace

BOOST_AUTO_TEST_SUITE(ubjson_interop)

// Spec rule: `H` is `highprec`, also within int64; `C` is `char`.
BOOST_AUTO_TEST_CASE_TEMPLATE(high_precision_numbers_and_chars_name_their_type, Tree, documents) {
    BOOST_TEST(reads_typed<Tree>("Hi<01>5", "5", "highprec"));
    BOOST_TEST(reads_typed<Tree>("Hi<13>9223372036854775808", "9223372036854775808", "highprec"));
    BOOST_TEST(reads_typed<Tree>("Hi<06>-1.5e3", "-1.5e3", "highprec"));
    BOOST_TEST(reads_typed<Tree>("Ca", "a", "char"));
    for (auto const input : {"Hi<01>5", "Hi<13>9223372036854775808", "Hi<06>-1.5e3", "Ca"}) {
        BOOST_TEST_CONTEXT(input) {
            BOOST_TEST(interop_round_trips<Tree>(ub(input)));
        }
    }
}

// Spec rule: fixed-width packed arrays are one binary Payload of the elements' big-endian bytes.
BOOST_AUTO_TEST_CASE_TEMPLATE(packed_arrays_are_typed_binary_payloads_as_written, Tree, documents) {
    BOOST_TEST(reads_typed<Tree>("[$U#i<03><01 02 ff>", "\x01\x02\xff", "bin"));
    BOOST_TEST(reads_typed<Tree>("[$i#i<02><ff 05>", "\xff\x05", "[int8]"));
    BOOST_TEST(reads_typed<Tree>("[$I#i<02><00 01 ff fe>", "\x00\x01\xff\xfe"sv, "[int16]"));
    BOOST_TEST(reads_typed<Tree>("[$l#i<01><00 00 01 00>", "\x00\x00\x01\x00"sv, "[int32]"));
    BOOST_TEST(reads_typed<Tree>("[$L#i<01><00 00 00 00 00 00 00 07>",
                                 "\x00\x00\x00\x00\x00\x00\x00\x07"sv, "[int64]"));
    BOOST_TEST(reads_typed<Tree>("[$d#i<01><3f 80 00 00>", "\x3f\x80\x00\x00"sv, "[float32]"));
    BOOST_TEST(reads_typed<Tree>("[$D#i<01><3f f0 00 00 00 00 00 00>",
                                 "\x3f\xf0\x00\x00\x00\x00\x00\x00"sv, "[float64]"));
    BOOST_TEST(reads_typed<Tree>("[$C#i<03>abc", "abc", "[char]"));
    BOOST_TEST(reads_typed<Tree>("[$I#i<00>", "", "[int16]"));
    for (auto const input :
         {"[$U#i<03><01 02 ff>", "[$i#i<02><ff 05>", "[$I#i<02><00 01 ff fe>",
          "[$l#i<01><00 00 01 00>", "[$L#i<01><00 00 00 00 00 00 00 07>", "[$d#i<01><3f 80 00 00>",
          "[$D#i<01><3f f0 00 00 00 00 00 00>", "[$C#i<03>abc", "[$I#i<00>", "[$U#i<00>"}) {
        BOOST_TEST_CONTEXT(input) {
            BOOST_TEST(interop_round_trips<Tree>(ub(input)));
            BOOST_TEST(interop_round_trips<Tree>(ub(input), optimization::none));
        }
    }
}

// Spec rule: a packed array is one Entry in Interop; `[$C#` keeps the `C` > 127 check.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_packed_array_is_one_entry_and_checks_its_chars, Tree, documents) {
    auto const input = ub("[$I#i<03><00 01 00 02 00 03>");
    BOOST_TEST(bq::test::ubjson::interop_read<Tree>(input, {0, 2}).has_value());
    auto const limited = bq::test::ubjson::interop_read<Tree>(input, {0, 1});
    BOOST_TEST_REQUIRE(!limited.has_value());
    BOOST_TEST(limited.error().code == bq::format::ubjson::read_errc::entry_limit);
    BOOST_TEST(bq::test::ubjson::interop_read<Tree>(input, {1, 0}).has_value());
    auto const high = bq::test::ubjson::interop_read<Tree>(ub("[$C#i<03>a<80>c"));
    BOOST_TEST_REQUIRE(!high.has_value());
    BOOST_TEST(
        (high.error() == bq::format::ubjson::read_error{bq::format::ubjson::read_errc::syntax, 7}));
    auto const truncated = bq::test::ubjson::interop_read<Tree>(ub("[$l#i<02><00 00 00 01>"));
    BOOST_TEST_REQUIRE(!truncated.has_value());
    BOOST_TEST((truncated.error() ==
                bq::format::ubjson::read_error{bq::format::ubjson::read_errc::unexpected_end, 10}));
}

// Spec rule: `int` for the shortest marker; else the marker's width name.
BOOST_AUTO_TEST_CASE_TEMPLATE(shortest_integers_are_int_and_others_name_their_marker, Tree,
                              documents) {
    BOOST_TEST(reads_typed<Tree>("i<05>", "5", "int"));
    BOOST_TEST(reads_typed<Tree>("i<80>", "-128", "int"));
    BOOST_TEST(reads_typed<Tree>("U<c8>", "200", "int"));
    BOOST_TEST(reads_typed<Tree>("I<01 00>", "256", "int"));
    BOOST_TEST(reads_typed<Tree>("I<ff 7f>", "-129", "int"));
    BOOST_TEST(reads_typed<Tree>("l<00 00 80 00>", "32768", "int"));
    BOOST_TEST(reads_typed<Tree>("L<7f ff ff ff ff ff ff ff>", "9223372036854775807", "int"));
    BOOST_TEST(reads_typed<Tree>("L<80 00 00 00 00 00 00 00>", "-9223372036854775808", "int"));
    BOOST_TEST(reads_typed<Tree>("U<05>", "5", "uint8"));
    BOOST_TEST(reads_typed<Tree>("i<05>", "5", "int"));
    BOOST_TEST(reads_typed<Tree>("I<00 05>", "5", "int16"));
    BOOST_TEST(reads_typed<Tree>("I<ff ff>", "-1", "int16"));
    BOOST_TEST(reads_typed<Tree>("l<00 00 00 05>", "5", "int32"));
    BOOST_TEST(reads_typed<Tree>("L<00 00 00 00 00 00 00 05>", "5", "int64"));
    for (auto const input :
         {"i<05>", "i<80>", "U<c8>", "I<01 00>", "I<ff 7f>", "l<00 00 80 00>",
          "L<7f ff ff ff ff ff ff ff>", "L<80 00 00 00 00 00 00 00>", "U<05>", "I<00 05>",
          "I<ff ff>", "l<00 00 00 05>", "L<00 00 00 00 00 00 00 05>"}) {
        BOOST_TEST_CONTEXT(input) {
            BOOST_TEST(interop_round_trips<Tree>(ub(input)));
        }
    }
}

// Spec rule: `int` writes the shortest marker; a width name writes that marker.
BOOST_AUTO_TEST_CASE_TEMPLATE(int_writes_the_shortest_marker_and_a_width_name_that_marker, Tree,
                              documents) {
    BOOST_TEST(written<interop_t>(typed<Tree>("127", "int")) == ub("i<7f>"));
    BOOST_TEST(written<interop_t>(typed<Tree>("128", "int")) == ub("U<80>"));
    BOOST_TEST(written<interop_t>(typed<Tree>("-129", "int")) == ub("I<ff 7f>"));
    BOOST_TEST(written<interop_t>(typed<Tree>("300", "int")) == ub("I<01 2c>"));
    BOOST_TEST(written<interop_t>(typed<Tree>("5", "int8")) == ub("i<05>"));
    BOOST_TEST(written<interop_t>(typed<Tree>("5", "uint8")) == ub("U<05>"));
    BOOST_TEST(written<interop_t>(typed<Tree>("5", "int32")) == ub("l<00 00 00 05>"));
    BOOST_TEST(written<interop_t>(typed<Tree>("-1", "int64")) == ub("L<ff ff ff ff ff ff ff ff>"));
}

// Spec rule: a value that does not fit its name is `invalid_value`; `int` is int64 at most.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_value_outside_its_type_is_an_invalid_value, Tree, documents) {
    for (auto const& [payload, type] : cases{{"300", "uint8"},
                                             {"-1", "uint8"},
                                             {"128", "int8"},
                                             {"-129", "int8"},
                                             {"32768", "int16"},
                                             {"2147483648", "int32"},
                                             {"9223372036854775808", "int64"},
                                             {"9223372036854775808", "int"},
                                             {"-9223372036854775809", "int"},
                                             {"1.0", "int"},
                                             {"", "int"},
                                             {"05", "int"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

// Spec rule: `highprec` and `char` are checked on write.
BOOST_AUTO_TEST_CASE_TEMPLATE(highprec_and_char_write_their_markers_and_are_checked, Tree,
                              documents) {
    BOOST_TEST(written<interop_t>(typed<Tree>("5", "highprec")) == ub("Hi<01>5"));
    BOOST_TEST(written<interop_t>(typed<Tree>("1e400", "highprec")) == ub("Hi<05>1e400"));
    BOOST_TEST(written<interop_t>(typed<Tree>("z", "char")) == ub("Cz"));
    for (auto const& [payload, type] : cases{{"", "highprec"},
                                             {"01", "highprec"},
                                             {"1.", "highprec"},
                                             {"+1", "highprec"},
                                             {"nan", "highprec"},
                                             {"1e", "highprec"},
                                             {"", "char"},
                                             {"ab", "char"},
                                             {"\x80", "char"},
                                             {"\xc3\xa9", "char"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

// Spec rule: invalid `H` text and a `C` above 127 are `syntax` on read.
BOOST_AUTO_TEST_CASE_TEMPLATE(invalid_highprec_text_and_high_chars_fail_to_read, Tree, documents) {
    for (auto const input : {"Hi<02>01", "Hi<03>1.e", "Hi<01>-", "Hi<03>nan", "C<80>"}) {
        BOOST_TEST_CONTEXT(input) {
            auto const result = bq::test::ubjson::interop_read<Tree>(ub(input));
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST((result.error() ==
                        bq::format::ubjson::read_error{bq::format::ubjson::read_errc::syntax, 0}));
        }
    }
}

// Spec rule: `d` is `float32`, `D` is `float64`, shortest text at the source width.
BOOST_AUTO_TEST_CASE_TEMPLATE(floats_name_their_width_and_write_back_byte_for_byte, Tree,
                              documents) {
    BOOST_TEST(reads_typed<Tree>("d<3d cc cc cd>", "0.1", "float32"));
    BOOST_TEST(reads_typed<Tree>("D<3f b9 99 99 99 99 99 9a>", "0.1", "float64"));
    BOOST_TEST(reads_typed<Tree>("D<3f f0 00 00 00 00 00 00>", "1", "float64"));
    BOOST_TEST(reads_typed<Tree>("d<7f 80 00 00>", "inf", "float32"));
    BOOST_TEST(reads_typed<Tree>("D<ff f0 00 00 00 00 00 00>", "-inf", "float64"));
    BOOST_TEST(reads_typed<Tree>("D<7f f8 00 00 00 00 00 01>", "nan", "float64"));
    BOOST_TEST(reads_typed<Tree>("d<7f c0 00 01>", "nan", "float32"));
    for (auto const input : {"d<3d cc cc cd>", "D<3f b9 99 99 99 99 99 9a>", "d<7f 80 00 00>",
                             "d<ff 80 00 00>", "d<7f c0 00 00>", "D<7f f0 00 00 00 00 00 00>",
                             "D<7f f8 00 00 00 00 00 00>", "d<80 00 00 00>"}) {
        BOOST_TEST_CONTEXT(input) {
            BOOST_TEST(interop_round_trips<Tree>(ub(input)));
        }
    }
    BOOST_TEST(written<interop_t>(typed<Tree>("nan", "float32")) == ub("d<7f c0 00 00>"));
    BOOST_TEST(written<interop_t>(typed<Tree>("-inf", "float64")) ==
               ub("D<ff f0 00 00 00 00 00 00>"));
    for (auto const& [payload, type] :
         cases{{"1e39", "float32"}, {"1e309", "float64"}, {"", "float64"}, {"x", "float32"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

// Spec rule: `T`, `F` are `bool`; `Z` is `null`.
BOOST_AUTO_TEST_CASE_TEMPLATE(constants_are_bool_and_null, Tree, documents) {
    BOOST_TEST(reads_typed<Tree>("T", "true", "bool"));
    BOOST_TEST(reads_typed<Tree>("F", "false", "bool"));
    BOOST_TEST(interop_reads_as(ub("Z"), bq::make_tree<Tree>({{"$bq:t", "null"}})));
    for (auto const input : {"T", "F", "Z"}) {
        BOOST_TEST_CONTEXT(input) {
            BOOST_TEST(interop_round_trips<Tree>(ub(input)));
        }
    }
    for (auto const& [payload, type] : cases{{"yes", "bool"}, {"null", "null"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

// Spec rule: `S` is untyped text and keys are the key bytes; ill-formed UTF-8 is kept.
BOOST_AUTO_TEST_CASE_TEMPLATE(strings_and_keys_keep_ill_formed_utf8, Tree, documents) {
    BOOST_TEST(interop_reads_as(ub("Si<02><ff fe>"), untyped<Tree>("\xff\xfe")));
    BOOST_TEST(interop_reads_as(ub("{#i<01>i<01><c3>Si<00>"), bq::make_tree<Tree>({{"\xc3", ""}})));
    for (auto const input : {"Si<02><ff fe>", "{#i<01>i<01><c3>Si<00>", "Si<00>"}) {
        BOOST_TEST_CONTEXT(input) {
            BOOST_TEST(interop_round_trips<Tree>(ub(input)));
        }
    }
    BOOST_TEST(written<interop_t>(typed<Tree>("abc", "str")) == ub("Si<03>abc"));
}

// Spec rule: a Key or text Payload `$`ⁿ`bq:…` gets one more `$`.
BOOST_AUTO_TEST_CASE_TEMPLATE(reserved_text_gets_one_more_dollar, Tree, documents) {
    auto const input = ub("{#i<01>i<05>$bq:aSi<06>$$bq:x");
    BOOST_TEST(interop_reads_as(input, bq::make_tree<Tree>({{"$$bq:a", "$$$bq:x"}})));
    BOOST_TEST(interop_round_trips<Tree>(input));
}

// Spec rule: `bin` and each `[X]` name write `[$X#n`; the size must be a multiple of the width.
BOOST_AUTO_TEST_CASE_TEMPLATE(packed_names_write_their_header_and_check_the_size, Tree, documents) {
    BOOST_TEST(written<interop_t>(typed<Tree>("\x01\x02", "bin")) == ub("[$U#i<02><01 02>"));
    BOOST_TEST(written<interop_t>(typed<Tree>("\x01\x02", "[int16]")) == ub("[$I#i<01><01 02>"));
    BOOST_TEST(written<interop_t>(typed<Tree>("abcd", "[float32]")) == ub("[$d#i<01>abcd"));
    BOOST_TEST(written<interop_t>(typed<Tree>("ab", "[char]"), optimization::none) ==
               ub("[$C#i<02>ab"));
    for (auto const& [payload, type] : cases{{"abc", "[int16]"},
                                             {"abc", "[int32]"},
                                             {"abcdefg", "[int64]"},
                                             {"ab", "[float32]"},
                                             {"abcdefghi", "[float64]"},
                                             {"a\x80", "[char]"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

// Spec rule: an array of vec3 is `[$[#n` with a header on each child.
BOOST_AUTO_TEST_CASE_TEMPLATE(an_array_of_packed_arrays_is_a_sequence_of_packed_payloads, Tree,
                              documents) {
    auto const input = ub("[$[#i<02>$d#i<03><3f 80 00 00 40 00 00 00 40 40 00 00>"
                          "$d#i<03><00 00 00 00 00 00 00 00 00 00 00 00>");
    BOOST_TEST(interop_reads_as(
        input, bq::make_tree<Tree>({
                   {bq::self, "$bq:[]"},
                   {bq::append(""sv),
                    {{bq::self, "\x3f\x80\x00\x00\x40\x00\x00\x00\x40\x40\x00\x00"sv},
                     {"$bq:t", "[float32]"}}},
                   {bq::append(""sv),
                    {{bq::self, std::string_view("\0\0\0\0\0\0\0\0\0\0\0\0", 12)},
                     {"$bq:t", "[float32]"}}},
               })));
    BOOST_TEST(written<interop_t>(*bq::test::ubjson::interop_read<Tree>(input)) ==
               ub("[#i<02>[$d#i<03><3f 80 00 00 40 00 00 00 40 40 00 00>"
                  "[$d#i<03><00 00 00 00 00 00 00 00 00 00 00 00>"));
}

// Spec rule: other typed containers are ordinary containers.
BOOST_AUTO_TEST_CASE_TEMPLATE(other_typed_containers_are_ordinary_containers, Tree, documents) {
    auto const strings = bq::test::ubjson::interop_read<Tree>(ub("[$S#i<02>i<01>ai<01>b"));
    BOOST_TEST_REQUIRE(strings.has_value());
    BOOST_TEST((*strings ==
                bq::make_tree<Tree>(
                    {{bq::self, "$bq:[]"}, {bq::append(""sv), "a"}, {bq::append(""sv), "b"}})));
    BOOST_TEST(written<interop_t>(*strings) == ub("[#i<02>Si<01>aSi<01>b"));
    BOOST_TEST(written<interop_t>(*strings, optimization::none) == ub("[Si<01>aSi<01>b]"));
    auto const integers = bq::test::ubjson::interop_read<Tree>(ub("{$i#i<02>i<01>a<01>i<01>b<02>"));
    BOOST_TEST_REQUIRE(integers.has_value());
    BOOST_TEST((*integers == bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"$bq:t", "int"}}},
                                                  {"b", {{bq::self, "2"}, {"$bq:t", "int"}}}})));
    BOOST_TEST(written<interop_t>(*integers) == ub("{#i<02>i<01>ai<01>i<01>bi<02>"));
    BOOST_TEST(written<interop_t>(*integers, optimization::none) == ub("{i<01>ai<01>i<01>bi<02>}"));
}

// Spec rule: a sequence has `$bq:[]`; a mapping has `$bq:{}` when it is empty.
BOOST_AUTO_TEST_CASE_TEMPLATE(containers_have_descriptors_and_elements_have_empty_keys, Tree,
                              documents) {
    BOOST_TEST(interop_reads_as(ub("[]"), untyped<Tree>("$bq:[]")));
    BOOST_TEST(interop_reads_as(ub("{#i<00>"), untyped<Tree>("$bq:{}")));
    BOOST_TEST(interop_reads_as(ub("[i<01>Si<01>a]"),
                                bq::make_tree<Tree>({
                                    {bq::self, "$bq:[]"},
                                    {bq::append(""sv), {{bq::self, "1"}, {"$bq:t", "int"}}},
                                    {bq::append(""sv), "a"},
                                })));
    BOOST_TEST(written<interop_t>(untyped<Tree>("$bq:[]")) == ub("[#i<00>"));
    BOOST_TEST(written<interop_t>(untyped<Tree>("$bq:{}"), optimization::none) == ub("{}"));
}

// Spec rule: Interop round trip byte for byte for one input per style.
BOOST_AUTO_TEST_CASE_TEMPLATE(each_style_writes_back_byte_for_byte, Tree, documents) {
    BOOST_TEST(interop_round_trips<Tree>(
        ub("{#i<03>i<01>a[#i<03>i<01>U<05>Hi<03>1.5i<01>bd<3f c0 00 00>i<01>c"
           "{#i<02>i<01>xZi<01>y[$l#i<01><00 00 00 01>"),
        optimization::count));
    BOOST_TEST(interop_round_trips<Tree>(ub("{i<01>a[i<01>U<05>Hi<03>1.5]i<01>bd<3f c0 00 00>i<01>c"
                                            "{i<01>xZi<01>y[$l#i<01><00 00 00 01>}}"),
                                         optimization::none));
}

// Spec rule: the writer accepts only UBJSON names.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_writer_accepts_only_ubjson_type_names, Tree, documents) {
    for (auto const& [payload, type] : cases{{"1", "float"},
                                             {"1", "num"},
                                             {"1", "bignum"},
                                             {"1", "float16"},
                                             {"1", "uint16"},
                                             {"-5", "nint8"},
                                             {"", "undefined"},
                                             {"16", "simple"},
                                             {"1", "integer"},
                                             {"1", "datetime"},
                                             {"1", "binary"},
                                             {"1", "[uint8]"}}) {
        BOOST_TEST_CONTEXT(type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

// Spec rule: the rejected list.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_first_faulty_attribute_in_key_order_is_the_failure_node, Tree,
                              documents) {
    auto const extension_then_anchor =
        bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:x", "1"}, {"$bq:a", "p"}});
    BOOST_TEST(interop_write_fails_at(extension_then_anchor) ==
               &extension_then_anchor.children().begin()->second);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_writer_rejects_other_annotations_and_typed_keys, Tree,
                              documents) {
    auto const extension = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:t", "int"}, {"$bq:x", "1"}});
    BOOST_TEST(interop_write_fails_at(extension) ==
               &std::next(extension.children().begin())->second);
    auto const anchored = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:a", "a"}});
    BOOST_TEST(interop_write_fails_at(anchored) != nullptr);
    auto const alias = bq::make_tree<Tree>({{bq::self, "$bq:*a"}});
    BOOST_TEST(interop_write_fails_at(alias) == &alias);
    auto const merge = bq::make_tree<Tree>({{"$bq:<<", "$bq:*base"}, {"a", "x"}});
    BOOST_TEST(interop_write_fails_at(merge) == &merge.children().begin()->second);
    for (auto const key : {"$bq:(int)1", "$bq:(str)a", "$bq:(bin)a"}) {
        BOOST_TEST_CONTEXT(key) {
            auto const tree =
                bq::make_tree<Tree>({{"a", "1"}, {bq::append(std::string_view(key)), "x"}});
            BOOST_TEST(interop_write_fails_at(tree) == &std::next(tree.children().begin())->second);
        }
    }
    for (auto const descriptor : {"$bq:[1]", "$bq:{55799}"}) {
        BOOST_TEST_CONTEXT(descriptor) {
            auto const tree = bq::make_tree<Tree>({{bq::self, descriptor}});
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
    auto const keyed = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"a", "1"}});
    BOOST_TEST(interop_write_fails_at(keyed) == &keyed.children().begin()->second);
    auto const payload_beside_children = bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}});
    BOOST_TEST(interop_write_fails_at(payload_beside_children) == &payload_beside_children);
}

BOOST_AUTO_TEST_SUITE_END()
