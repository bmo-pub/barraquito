#include <bq/doc.hpp>
#include <bq/format/annotation.hpp>
#include <bq/format/cbor.hpp>
#include <bq/make_tree.hpp>

#include "cbor_support.hpp"
#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::cbor::bytes;
using bq::test::cbor::interop_reads_as;
using bq::test::cbor::interop_round_trips;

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
bool reads_typed(std::string_view hex, std::string_view payload, std::string_view type) {
    return interop_reads_as(bytes(hex), typed<Tree>(payload, type));
}

} // namespace

BOOST_AUTO_TEST_SUITE(cbor_interop)

BOOST_AUTO_TEST_CASE_TEMPLATE(shortest_integers_are_int_and_others_name_their_width, Tree,
                              documents) {
    BOOST_TEST(reads_typed<Tree>("00", "0", "int"));
    BOOST_TEST(reads_typed<Tree>("18 18", "24", "int"));
    BOOST_TEST(reads_typed<Tree>("19 01 00", "256", "int"));
    BOOST_TEST(reads_typed<Tree>("1b 00 00 00 01 00 00 00 00", "4294967296", "int"));
    BOOST_TEST(reads_typed<Tree>("18 05", "5", "uint8"));
    BOOST_TEST(reads_typed<Tree>("19 00 05", "5", "uint16"));
    BOOST_TEST(reads_typed<Tree>("1a 00 00 01 00", "256", "uint32"));
    BOOST_TEST(reads_typed<Tree>("1b 00 00 00 00 00 00 00 05", "5", "uint64"));
    BOOST_TEST(reads_typed<Tree>("20", "-1", "int"));
    BOOST_TEST(reads_typed<Tree>("38 18", "-25", "int"));
    BOOST_TEST(reads_typed<Tree>("38 04", "-5", "nint8"));
    BOOST_TEST(reads_typed<Tree>("39 00 04", "-5", "nint16"));
    BOOST_TEST(reads_typed<Tree>("3a 00 00 00 04", "-5", "nint32"));
    BOOST_TEST(reads_typed<Tree>("3b 00 00 00 00 00 00 00 04", "-5", "nint64"));
    BOOST_TEST(reads_typed<Tree>("3b ff ff ff ff ff ff ff ff", "-18446744073709551616", "int"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(integers_write_back_byte_for_byte, Tree, documents) {
    for (auto const hex :
         {"00", "17", "18 18", "19 01 00", "1b ff ff ff ff ff ff ff ff", "18 05", "19 00 05",
          "1a 00 00 01 00", "1b 00 00 00 00 00 00 00 05", "20", "38 04", "39 00 04",
          "3a 00 00 00 04", "3b 00 00 00 00 00 00 00 04", "3b ff ff ff ff ff ff ff ff"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(int_writes_the_shortest_head_and_a_width_name_that_width, Tree,
                              documents) {
    using bq::test::cbor::interop_written_hex;
    BOOST_TEST(interop_written_hex(typed<Tree>("300", "int")) == "19 01 2c");
    BOOST_TEST(interop_written_hex(typed<Tree>("-300", "int")) == "39 01 2b");
    BOOST_TEST(interop_written_hex(typed<Tree>("5", "uint8")) == "18 05");
    BOOST_TEST(interop_written_hex(typed<Tree>("5", "uint32")) == "1a 00 00 00 05");
    BOOST_TEST(interop_written_hex(typed<Tree>("-1", "nint64")) == "3b 00 00 00 00 00 00 00 00");
    BOOST_TEST(interop_written_hex(typed<Tree>("18446744073709551615", "uint64")) ==
               "1b ff ff ff ff ff ff ff ff");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_value_outside_its_type_is_an_invalid_value, Tree, documents) {
    using bq::test::cbor::interop_write_fails_at;
    for (auto const& [payload, type] : cases{{"300", "uint8"},
                                             {"65536", "uint16"},
                                             {"-1", "uint8"},
                                             {"5", "nint8"},
                                             {"-257", "nint8"},
                                             {"18446744073709551616", "int"},
                                             {"-18446744073709551617", "int"},
                                             {"1.0", "int"},
                                             {"", "int"},
                                             {"x", "uint8"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bignums_within_4096_bytes_are_decimal_with_the_sign_applied, Tree,
                              documents) {
    BOOST_TEST(reads_typed<Tree>("c2 42 01 00", "256", "bignum"));
    BOOST_TEST(reads_typed<Tree>("c3 42 01 00", "-257", "bignum"));
    BOOST_TEST(
        reads_typed<Tree>("c2 49 01 00 00 00 00 00 00 00 00", "18446744073709551616", "bignum"));
    BOOST_TEST(reads_typed<Tree>("c2 40", "0", "bignum"));
    BOOST_TEST(reads_typed<Tree>("c2 43 00 01 00", "256", "bignum"));
    BOOST_TEST(interop_round_trips<Tree>(bytes("c2 49 01 00 00 00 00 00 00 00 00")));
    BOOST_TEST(interop_round_trips<Tree>(bytes("c3 42 01 00")));
    BOOST_TEST(interop_round_trips<Tree>(bytes("c3 40")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_bignum_above_4096_bytes_is_bin_with_its_tag, Tree, documents) {
    auto const largest = std::string(4096, '\x01');
    auto const within = bq::test::cbor::interop_read<Tree>(bytes("c2 59 10 00") + largest);
    BOOST_TEST_REQUIRE(within.has_value());
    BOOST_TEST(within->children().size() == 1u);
    BOOST_TEST(bq::annotation::qualifier(*within) == "bignum");
    auto const larger = std::string(4097, '\x01');
    auto const input = bytes("c3 59 10 01") + larger;
    BOOST_TEST(interop_reads_as(input, bq::make_tree<Tree>({
                                           {bq::self, std::string_view(larger)},
                                           {"$bq:t", "bin"},
                                           {"$bq:x", "3"},
                                       })));
    BOOST_TEST(interop_round_trips<Tree>(input));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_tag_on_a_scalar_is_an_extension_attribute_after_the_type, Tree,
                              documents) {
    auto const input = bytes("c1 1a 65 53 f1 00");
    BOOST_TEST(interop_reads_as(input, bq::make_tree<Tree>({
                                           {bq::self, "1700000000"},
                                           {"$bq:t", "int"},
                                           {"$bq:x", "1"},
                                       })));
    BOOST_TEST(interop_round_trips<Tree>(input));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_tags_are_extension_attributes_outermost_first, Tree,
                              documents) {
    auto const input = bytes("d9 d9 f7 c1 d8 64 00");
    BOOST_TEST(interop_reads_as(input, bq::make_tree<Tree>({
                                           {bq::self, "0"},
                                           {"$bq:t", "int"},
                                           {bq::append("$bq:x"sv), "55799"},
                                           {bq::append("$bq:x"sv), "1"},
                                           {bq::append("$bq:x"sv), "100"},
                                       })));
    BOOST_TEST(interop_round_trips<Tree>(input));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(typed_arrays_stay_a_tag_on_bin, Tree, documents) {
    auto const input = bytes("d8 40 43 01 02 03");
    BOOST_TEST(interop_reads_as(input, bq::make_tree<Tree>({
                                           {bq::self, "\x01\x02\x03"},
                                           {"$bq:t", "bin"},
                                           {"$bq:x", "64"},
                                       })));
    BOOST_TEST(interop_round_trips<Tree>(input));
}

// Cases of each major type from RFC 8949 Appendix A, via cbor-wg/cbor-test-vectors
// (https://github.com/cbor-wg/cbor-test-vectors). BSD-2-Clause.
BOOST_AUTO_TEST_CASE_TEMPLATE(rfc8949_appendix_a_cases_of_each_major_type, Tree, documents) {
    BOOST_TEST(reads_typed<Tree>("1b 00 00 00 e8 d4 a5 10 00", "1000000000000", "int"));
    BOOST_TEST(reads_typed<Tree>("39 03 e7", "-1000", "int"));
    BOOST_TEST(reads_typed<Tree>("44 01 02 03 04", "\x01\x02\x03\x04", "bin"));
    BOOST_TEST(interop_reads_as(bytes("64 49 45 54 46"), untyped<Tree>("IETF")));
    BOOST_TEST(interop_reads_as(bytes("82 01 82 02 03"),
                                bq::make_tree<Tree>({
                                    {bq::self, "$bq:[]"},
                                    {bq::append(""sv), {{bq::self, "1"}, {"$bq:t", "int"}}},
                                    {bq::append(""sv),
                                     {{bq::self, "$bq:[]"},
                                      {bq::append(""sv), {{bq::self, "2"}, {"$bq:t", "int"}}},
                                      {bq::append(""sv), {{bq::self, "3"}, {"$bq:t", "int"}}}}},
                                })));
    BOOST_TEST(interop_reads_as(bytes("a2 61 61 01 61 62 82 02 03"),
                                bq::make_tree<Tree>({
                                    {"a", {{bq::self, "1"}, {"$bq:t", "int"}}},
                                    {"b",
                                     {{bq::self, "$bq:[]"},
                                      {bq::append(""sv), {{bq::self, "2"}, {"$bq:t", "int"}}},
                                      {bq::append(""sv), {{bq::self, "3"}, {"$bq:t", "int"}}}}},
                                })));
    BOOST_TEST(reads_typed<Tree>("fb 3f f1 99 99 99 99 99 9a", "1.1", "float64"));
    BOOST_TEST(reads_typed<Tree>("f8 ff", "255", "simple"));
    for (auto const hex : {"00",
                           "17",
                           "18 18",
                           "19 03 e8",
                           "1b 00 00 00 e8 d4 a5 10 00",
                           "20",
                           "38 63",
                           "39 03 e7",
                           "40",
                           "44 01 02 03 04",
                           "60",
                           "61 61",
                           "64 49 45 54 46",
                           "80",
                           "83 01 02 03",
                           "82 01 82 02 03",
                           "a0",
                           "a2 61 61 01 61 62 82 02 03",
                           "f4",
                           "f5",
                           "f6",
                           "f7",
                           "f0",
                           "f8 ff",
                           "f9 3c 00",
                           "fa 47 c3 50 00",
                           "fb 3f f1 99 99 99 99 99 9a"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rfc8949_appendix_a_tags_write_back_byte_for_byte, Tree, documents) {
    // RFC 8949 Appendix A, via cbor-wg/cbor-test-vectors
    // (https://github.com/cbor-wg/cbor-test-vectors). BSD-2-Clause.
    BOOST_TEST(interop_reads_as(
        bytes("c0 74 32 30 31 33 2d 30 33 2d 32 31 54 32 30 3a 30 34 3a 30 "
              "30 5a"),
        bq::make_tree<Tree>({{bq::self, "2013-03-21T20:04:00Z"}, {"$bq:x", "0"}})));
    BOOST_TEST(interop_reads_as(
        bytes("c1 fb 41 d4 52 d9 ec 20 00 00"),
        bq::make_tree<Tree>({{bq::self, "1363896240.5"}, {"$bq:t", "float64"}, {"$bq:x", "1"}})));
    for (auto const hex :
         {"c0 74 32 30 31 33 2d 30 33 2d 32 31 54 32 30 3a 30 34 3a 30 30 5a", "c1 1a 51 4b 67 b0",
          "c1 fb 41 d4 52 d9 ec 20 00 00", "d7 44 01 02 03 04", "d8 18 45 64 49 45 54 46",
          "d8 20 76 68 74 74 70 3a 2f 2f 77 77 77 2e 65 78 61 6d 70 6c 65 2e 63 6f "
          "6d",
          "c2 49 01 00 00 00 00 00 00 00 00"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(floats_name_their_width_and_write_back_byte_for_byte, Tree,
                              documents) {
    BOOST_TEST(reads_typed<Tree>("f9 3e 00", "1.5", "float16"));
    BOOST_TEST(reads_typed<Tree>("f9 7c 00", "inf", "float16"));
    BOOST_TEST(reads_typed<Tree>("fa 3d cc cc cd", "0.1", "float32"));
    BOOST_TEST(reads_typed<Tree>("fa 47 c3 50 00", "1e+05", "float32"));
    BOOST_TEST(reads_typed<Tree>("fb 3f b9 99 99 99 99 99 9a", "0.1", "float64"));
    BOOST_TEST(reads_typed<Tree>("fb 3f f0 00 00 00 00 00 00", "1", "float64"));
    BOOST_TEST(reads_typed<Tree>("fb 7f f8 00 00 00 00 00 01", "nan", "float64"));
    for (auto const hex : {"f9 3e 00", "f9 7c 00", "f9 fc 00", "f9 7e 00", "f9 00 01", "f9 80 00",
                           "fa 3d cc cc cd", "fa 47 c3 50 00", "fa 7f 80 00 00", "fa 7f c0 00 00",
                           "fb 3f b9 99 99 99 99 99 9a", "fb 3f f0 00 00 00 00 00 00",
                           "fb 7e 37 e4 3c 88 00 75 9c", "fb 7f f8 00 00 00 00 00 00"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(float_text_writes_at_its_width_and_overflow_is_invalid, Tree,
                              documents) {
    using bq::test::cbor::interop_write_fails_at;
    using bq::test::cbor::interop_written_hex;
    BOOST_TEST(interop_written_hex(typed<Tree>("65504", "float16")) == "f9 7b ff");
    BOOST_TEST(interop_written_hex(typed<Tree>("-inf", "float32")) == "fa ff 80 00 00");
    BOOST_TEST(interop_written_hex(typed<Tree>("1e300", "float64")) ==
               "fb 7e 37 e4 3c 88 00 75 9c");
    for (auto const& [payload, type] : cases{{"65520", "float16"},
                                             {"1e39", "float32"},
                                             {"1e309", "float64"},
                                             {"", "float64"},
                                             {"Infinity", "float64"},
                                             {"0x1p3", "float64"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(constants_are_bool_null_undefined_and_simple, Tree, documents) {
    BOOST_TEST(reads_typed<Tree>("f4", "false", "bool"));
    BOOST_TEST(reads_typed<Tree>("f5", "true", "bool"));
    BOOST_TEST(reads_typed<Tree>("f6", "", "null"));
    BOOST_TEST(reads_typed<Tree>("f7", "", "undefined"));
    BOOST_TEST(reads_typed<Tree>("e0", "0", "simple"));
    BOOST_TEST(reads_typed<Tree>("f3", "19", "simple"));
    BOOST_TEST(reads_typed<Tree>("f8 20", "32", "simple"));
    BOOST_TEST(reads_typed<Tree>("f8 ff", "255", "simple"));
    for (auto const hex : {"f4", "f5", "f6", "f7", "e0", "f3", "f8 20", "f8 ff"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(constants_out_of_their_range_are_invalid_values, Tree, documents) {
    using bq::test::cbor::interop_write_fails_at;
    for (auto const& [payload, type] : cases{{"20", "simple"},
                                             {"23", "simple"},
                                             {"24", "simple"},
                                             {"31", "simple"},
                                             {"256", "simple"},
                                             {"-1", "simple"},
                                             {"yes", "bool"},
                                             {"True", "bool"},
                                             {"null", "null"},
                                             {"0", "undefined"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_strings_are_untyped_and_byte_strings_are_bin, Tree, documents) {
    BOOST_TEST(interop_reads_as(bytes("63 61 62 63"), untyped<Tree>("abc")));
    BOOST_TEST(interop_reads_as(bytes("62 ff fe"), untyped<Tree>("\xFF\xFE")));
    BOOST_TEST(reads_typed<Tree>("43 01 02 03", "\x01\x02\x03", "bin"));
    BOOST_TEST(reads_typed<Tree>("43 61 62 63", "abc", "bin"));
    BOOST_TEST(reads_typed<Tree>("40", "", "bin"));
    BOOST_TEST(interop_reads_as(bytes("60"), untyped<Tree>("")));
    for (auto const hex : {"63 61 62 63", "62 ff fe", "43 01 02 03", "40", "60"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
    BOOST_TEST(bq::test::cbor::interop_written_hex(typed<Tree>("abc", "str")) == "63 61 62 63");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(reserved_text_gets_one_more_dollar, Tree, documents) {
    auto const input = bytes("a1 64 24 62 71 3a 66 24 24 62 71 3a 78");
    BOOST_TEST(interop_reads_as(input, bq::make_tree<Tree>({{"$$bq:", "$$$bq:x"}})));
    BOOST_TEST(interop_round_trips<Tree>(input));
    BOOST_TEST(interop_reads_as(bytes("64 24 62 71 3a"), untyped<Tree>("$$bq:")));
    BOOST_TEST(interop_reads_as(bytes("64 24 62 71 78"), untyped<Tree>("$bqx")));
    BOOST_TEST(reads_typed<Tree>("44 24 62 71 3a", "$bq:", "bin"));
    BOOST_TEST(interop_round_trips<Tree>(bytes("44 24 62 71 3a")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(indefinite_lengths_read_and_are_written_definite, Tree, documents) {
    auto const tree = bq::test::cbor::interop_read<Tree>(
        bytes("bf 61 61 5f 41 01 41 02 ff 61 62 9f 7f 61 78 61 79 ff ff ff"));
    BOOST_TEST_REQUIRE(tree.has_value());
    auto const expected = bq::make_tree<Tree>({
        {"a", {{bq::self, "\x01\x02"}, {"$bq:t", "bin"}}},
        {"b", {{bq::self, "$bq:[]"}, {bq::append(""sv), "xy"}}},
    });
    BOOST_TEST((*tree == expected));
    BOOST_TEST(bq::test::cbor::interop_written_hex(*tree) == "a2 61 61 42 01 02 61 62 81 62 78 79");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(containers_have_descriptors_and_elements_have_empty_keys, Tree,
                              documents) {
    BOOST_TEST(interop_reads_as(bytes("80"), untyped<Tree>("$bq:[]")));
    BOOST_TEST(interop_reads_as(bytes("a0"), untyped<Tree>("$bq:{}")));
    BOOST_TEST(interop_reads_as(bytes("82 01 61 61"),
                                bq::make_tree<Tree>({
                                    {bq::self, "$bq:[]"},
                                    {bq::append(""sv), {{bq::self, "1"}, {"$bq:t", "int"}}},
                                    {bq::append(""sv), "a"},
                                })));
    BOOST_TEST(interop_reads_as(bytes("a2 61 61 01 61 61 f6"),
                                bq::make_tree<Tree>({
                                    {bq::append("a"sv), {{bq::self, "1"}, {"$bq:t", "int"}}},
                                    {bq::append("a"sv), {{"$bq:t", "null"}}},
                                })));
    for (auto const hex : {"80", "a0", "82 01 61 61", "a2 61 61 01 61 61 f6", "81 80", "81 a0",
                           "a1 60 a1 61 62 82 f5 40"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(container_tags_are_the_descriptor_qualifier_outermost_first, Tree,
                              documents) {
    BOOST_TEST(interop_reads_as(bytes("d9 d9 f7 d9 01 02 82 01 02"),
                                bq::make_tree<Tree>({
                                    {bq::self, "$bq:[55799,258]"},
                                    {bq::append(""sv), {{bq::self, "1"}, {"$bq:t", "int"}}},
                                    {bq::append(""sv), {{bq::self, "2"}, {"$bq:t", "int"}}},
                                })));
    BOOST_TEST(interop_reads_as(bytes("d9 d9 f7 a1 61 61 61 62"),
                                bq::make_tree<Tree>({{bq::self, "$bq:{55799}"}, {"a", "b"}})));
    BOOST_TEST(interop_reads_as(bytes("d9 d9 f7 a0"), untyped<Tree>("$bq:{55799}")));
    BOOST_TEST(interop_reads_as(bytes("c1 80"), untyped<Tree>("$bq:[1]")));
    for (auto const hex :
         {"d9 d9 f7 d9 01 02 82 01 02", "d9 d9 f7 a1 61 61 61 62", "d9 d9 f7 a0", "c1 80"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
    using bq::test::cbor::interop_written_hex;
    auto const indefinite = bq::test::cbor::interop_read<Tree>(bytes("c0 c1 bf 61 61 c2 a0 ff"));
    BOOST_TEST_REQUIRE(indefinite.has_value());
    BOOST_TEST((*indefinite ==
                bq::make_tree<Tree>({{bq::self, "$bq:{0,1}"}, {"a", {{bq::self, "$bq:{2}"}}}})));
    BOOST_TEST(interop_written_hex(*indefinite) == "c0 c1 a1 61 61 c2 a0");
    BOOST_TEST(interop_written_hex(bq::make_tree<Tree>({{bq::self, "$bq:[]"}})) == "80");
    BOOST_TEST(interop_written_hex(bq::make_tree<Tree>(
                   {{bq::self, "$bq:[18446744073709551615]"}})) == "db ff ff ff ff ff ff ff ff 80");
    BOOST_TEST(interop_written_hex(bq::make_tree<Tree>({{bq::self, "$bq:{0,1}"}, {"a", "b"}})) ==
               "c0 c1 a1 61 61 61 62");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_container_qualifier_must_be_a_tag_list, Tree, documents) {
    using bq::test::cbor::interop_write_fails_at;
    for (auto const descriptor : {"$bq:[,]", "$bq:[1,]", "$bq:[,1]", "$bq:[ 1]", "$bq:[-1]",
                                  "$bq:[18446744073709551616]", "$bq:[x]", "$bq:{1;2}"}) {
        BOOST_TEST_CONTEXT(descriptor) {
            auto const tree = untyped<Tree>(descriptor);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(non_text_keys_are_typed_value_keys, Tree, documents) {
    using namespace std::string_literals;
    for (auto const& [hex, key] : std::initializer_list<std::pair<std::string_view, std::string>>{
             {"a1 01 f6", "$bq:(int)1"},
             {"a1 18 05 f6", "$bq:(uint8)5"},
             {"a1 3b ff ff ff ff ff ff ff ff f6", "$bq:(int)-18446744073709551616"},
             {"a1 38 04 f6", "$bq:(nint8)-5"},
             {"a1 f9 3e 00 f6", "$bq:(float16)1.5"},
             {"a1 fa 3f c0 00 00 f6", "$bq:(float32)1.5"},
             {"a1 fb 3f f8 00 00 00 00 00 00 f6", "$bq:(float64)1.5"},
             {"a1 f5 f6", "$bq:(bool)true"},
             {"a1 f6 f6", "$bq:(null)"},
             {"a1 f7 f6", "$bq:(undefined)"},
             {"a1 f0 f6", "$bq:(simple)16"},
             {"a1 42 00 ff f6", "$bq:(bin)\x00\xff"s},
             {"a1 40 f6", "$bq:(bin)"}}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_reads_as(
                bytes(hex),
                bq::make_tree<Tree>({{bq::append(std::string_view(key)), {{"$bq:t", "null"}}}})));
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rfc8949_appendix_a_integer_keys_write_back_byte_for_byte, Tree,
                              documents) {
    // {1: 2, 3: 4} from RFC 8949 Appendix A, via cbor-wg/cbor-test-vectors
    // (https://github.com/cbor-wg/cbor-test-vectors). BSD-2-Clause.
    auto const input = bytes("a2 01 02 03 04");
    BOOST_TEST(interop_reads_as(input, bq::make_tree<Tree>({
                                           {"$bq:(int)1", {{bq::self, "2"}, {"$bq:t", "int"}}},
                                           {"$bq:(int)3", {{bq::self, "4"}, {"$bq:t", "int"}}},
                                       })));
    BOOST_TEST(interop_round_trips<Tree>(input));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(key_tags_are_dropped, Tree, documents) {
    BOOST_TEST(interop_reads_as(bytes("a1 c1 61 61 61 62"), bq::make_tree<Tree>({{"a", "b"}})));
    BOOST_TEST(
        interop_reads_as(bytes("a1 c1 c2 01 61 62"), bq::make_tree<Tree>({{"$bq:(int)1", "b"}})));
    BOOST_TEST(interop_reads_as(bytes("a1 c2 42 01 00 61 62"),
                                bq::make_tree<Tree>({{bq::append("$bq:(bin)\x01\x00"sv), "b"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(array_and_map_keys_are_unsupported, Tree, documents) {
    using bq::format::cbor::read_errc;
    for (auto const& [hex, offset] :
         std::initializer_list<std::pair<std::string_view, std::size_t>>{
             {"a1 80 60", 1},
             {"a1 a0 60", 1},
             {"a1 c1 80 60", 2},
             {"bf 61 61 01 9f ff 60 ff", 4}}) {
        BOOST_TEST_CONTEXT(hex) {
            auto const result = bq::test::cbor::interop_read<Tree>(bytes(hex));
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST((result.error() ==
                        bq::format::cbor::read_error{read_errc::unsupported_key, offset}));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(typed_value_keys_write_their_scalar, Tree, documents) {
    using bq::test::cbor::interop_written_hex;
    BOOST_TEST(interop_written_hex(bq::make_tree<Tree>({{"$bq:(uint16)5", "x"}})) ==
               "a1 19 00 05 61 78");
    BOOST_TEST(interop_written_hex(bq::make_tree<Tree>({{"$bq:(bignum)-257", "x"}})) ==
               "a1 c3 42 01 00 61 78");
    BOOST_TEST(interop_written_hex(bq::make_tree<Tree>({{"$bq:(str)$$bq:t", "x"}})) ==
               "a1 65 24 62 71 3a 74 61 78");
    BOOST_TEST(interop_written_hex(bq::make_tree<Tree>({{"$$bq:(int)1", "x"}})) ==
               "a1 6a 24 62 71 3a 28 69 6e 74 29 31 61 78");
    BOOST_TEST(interop_reads_as(bytes("a1 6a 24 62 71 3a 28 69 6e 74 29 31 61 78"),
                                bq::make_tree<Tree>({{"$$bq:(int)1", "x"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(invalid_typed_value_keys_fail_at_their_child, Tree, documents) {
    using bq::test::cbor::interop_write_fails_at;
    for (auto const key :
         {"$bq:(uint8)300", "$bq:(float)1", "$bq:(int8)1", "$bq:(int)", "$bq:(bool)yes",
          "$bq:(simple)24", "$bq:int)1", "$bq:x1", "$bq:(nint8)5"}) {
        BOOST_TEST_CONTEXT(key) {
            auto const tree =
                bq::make_tree<Tree>({{"a", "1"}, {bq::append(std::string_view(key)), "x"}});
            BOOST_TEST(interop_write_fails_at(tree) == &std::next(tree.children().begin())->second);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(attributes_count_as_entries, Tree, documents) {
    using bq::format::cbor::read_errc;
    BOOST_TEST(!bq::test::cbor::interop_read<Tree>(bytes("00"), {0, 1}).has_value());
    BOOST_TEST(bq::test::cbor::interop_read<Tree>(bytes("00"), {0, 2}).has_value());
    BOOST_TEST(bq::test::cbor::interop_read<Tree>(bytes("c1 00"), {0, 3}).has_value());
    BOOST_TEST(!bq::test::cbor::interop_read<Tree>(bytes("c1 00"), {0, 2}).has_value());
    BOOST_TEST(bq::test::cbor::interop_read<Tree>(bytes("81 01"), {0, 3}).has_value());
    auto const failed = bq::test::cbor::interop_read<Tree>(bytes("81 01"), {0, 2});
    BOOST_TEST_REQUIRE(!failed.has_value());
    BOOST_TEST((failed.error() == bq::format::cbor::read_error{read_errc::entry_limit, 1}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_writer_accepts_only_cbor_type_names, Tree, documents) {
    using bq::test::cbor::interop_write_fails_at;
    for (auto const type :
         {"float", "num", "int8", "int64", "binary", "timestamp", "string", "datetime", "Int"}) {
        BOOST_TEST_CONTEXT(type) {
            auto const tree = typed<Tree>("1", type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_writer_rejects_other_annotations, Tree, documents) {
    using bq::test::cbor::interop_write_fails_at;
    auto const anchored = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:a", "a"}});
    BOOST_TEST(interop_write_fails_at(anchored) != nullptr);
    auto const alias = untyped<Tree>("$bq:*a");
    BOOST_TEST(interop_write_fails_at(alias) == &alias);
    auto const two_types = bq::make_tree<Tree>(
        {{bq::self, "1"}, {bq::append("$bq:t"sv), "int"}, {bq::append("$bq:t"sv), "int"}});
    BOOST_TEST(interop_write_fails_at(two_types) != nullptr);
    auto const keyed = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"a", "1"}});
    BOOST_TEST(interop_write_fails_at(keyed) == &keyed.children().begin()->second);
    auto const payload_beside_children = bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}});
    BOOST_TEST(interop_write_fails_at(payload_beside_children) == &payload_beside_children);
    auto const negative_tag = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:x", "-1"}});
    BOOST_TEST(interop_write_fails_at(negative_tag) != nullptr);
    auto const big_tag = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:x", "18446744073709551616"}});
    BOOST_TEST(interop_write_fails_at(big_tag) != nullptr);
    auto const empty_type = typed<Tree>("1", "");
    BOOST_TEST(interop_write_fails_at(empty_type) == &empty_type.children().begin()->second);
    auto const nested = bq::make_tree<Tree>({{"a", {{"$bq:t", "float"}}}});
    BOOST_TEST(interop_write_fails_at(nested) == &nested.children().begin()->second);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_first_faulty_attribute_in_key_order_is_the_failure_node, Tree,
                              documents) {
    using bq::test::cbor::interop_write_fails_at;
    auto const empty_type_then_anchor =
        bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:t", ""}, {"$bq:a", "p"}});
    BOOST_TEST(interop_write_fails_at(empty_type_then_anchor) ==
               &empty_type_then_anchor.children().begin()->second);
    auto const bad_tag_then_repeat = bq::make_tree<Tree>({{bq::self, "1"},
                                                          {"$bq:x", "x"},
                                                          {bq::append("$bq:t"sv), "int"},
                                                          {bq::append("$bq:t"sv), "int"}});
    BOOST_TEST(interop_write_fails_at(bad_tag_then_repeat) ==
               &bad_tag_then_repeat.children().begin()->second);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_container_takes_its_tags_only_from_its_qualifier, Tree, documents) {
    using bq::test::cbor::interop_write_fails_at;
    auto const mapping = bq::make_tree<Tree>({{"$bq:x", "55799"}, {"a", "1"}});
    BOOST_TEST(interop_write_fails_at(mapping) == &mapping.children().begin()->second);
    auto const sequence = bq::make_tree<Tree>(
        {{bq::self, "$bq:[]"}, {bq::append(""sv), "1"}, {"$bq:x", "258"}, {bq::append(""sv), "2"}});
    BOOST_TEST(interop_write_fails_at(sequence) == &std::next(sequence.children().begin())->second);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(decimal_values_have_no_sign_plus_and_no_leading_zeros, Tree,
                              documents) {
    using bq::test::cbor::interop_write_fails_at;
    for (auto const& [payload, type] : cases{{"05", "int"},
                                             {"-0", "int"},
                                             {"-05", "int"},
                                             {"+1", "int"},
                                             {"00", "uint8"},
                                             {"-0", "nint8"},
                                             {"-01", "nint64"},
                                             {"0001", "bignum"},
                                             {"-0", "bignum"},
                                             {"016", "simple"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
    auto const tag = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:x", "01"}});
    BOOST_TEST(interop_write_fails_at(tag) == &tag.children().begin()->second);
    auto const qualifier = untyped<Tree>("$bq:[01]");
    BOOST_TEST(interop_write_fails_at(qualifier) == &qualifier);
    auto const key = bq::make_tree<Tree>({{"$bq:(int)01", "x"}});
    BOOST_TEST(interop_write_fails_at(key) == &key.children().begin()->second);
    using bq::test::cbor::interop_written_hex;
    BOOST_TEST(interop_written_hex(typed<Tree>("0", "int")) == "00");
    BOOST_TEST(interop_written_hex(typed<Tree>("0", "bignum")) == "c2 40");
    BOOST_TEST(interop_written_hex(typed<Tree>("-1", "nint8")) == "38 00");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_full_sink_fails_with_the_written_size, Tree, documents) {
    std::array<std::byte, 3> out{};
    auto const result = bq::cbor.write(typed<Tree>("300", "uint32"), out, bq::profile::interop);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error() ==
                bq::format::cbor::write_error{{bq::format::cbor::write_errc::sink_full, 3}}));
}

BOOST_AUTO_TEST_SUITE_END()
