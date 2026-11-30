#include <bq/doc.hpp>
#include <bq/format/annotation.hpp>
#include <bq/format/msgpack.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "msgpack_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::msgpack::bytes;
using bq::test::msgpack::interop_reads_as;
using bq::test::msgpack::interop_round_trips;
using bq::test::msgpack::interop_write_fails_at;
using bq::test::msgpack::interop_written_hex;

using cases = std::initializer_list<std::pair<std::string_view, std::string_view>>;

template <class Tree>
Tree typed(std::string_view payload, std::string_view type) {
    return bq::make_tree<Tree>({{bq::self, payload}, {"$bq:t", type}});
}

template <class Tree>
bool reads_typed(std::string_view hex, std::string_view payload, std::string_view type) {
    return interop_reads_as(bytes(hex), typed<Tree>(payload, type));
}

} // namespace

BOOST_AUTO_TEST_SUITE(msgpack_interop)

BOOST_AUTO_TEST_CASE_TEMPLATE(shortest_integers_are_int_and_others_name_their_format, Tree,
                              documents) {
    BOOST_TEST(reads_typed<Tree>("00", "0", "int"));
    BOOST_TEST(reads_typed<Tree>("7f", "127", "int"));
    BOOST_TEST(reads_typed<Tree>("cc 80", "128", "int"));
    BOOST_TEST(reads_typed<Tree>("cd 01 00", "256", "int"));
    BOOST_TEST(reads_typed<Tree>("ce 00 01 00 00", "65536", "int"));
    BOOST_TEST(reads_typed<Tree>("cf ff ff ff ff ff ff ff ff", "18446744073709551615", "int"));
    BOOST_TEST(reads_typed<Tree>("ff", "-1", "int"));
    BOOST_TEST(reads_typed<Tree>("e0", "-32", "int"));
    BOOST_TEST(reads_typed<Tree>("d0 df", "-33", "int"));
    BOOST_TEST(reads_typed<Tree>("d1 ff 7f", "-129", "int"));
    BOOST_TEST(reads_typed<Tree>("d3 80 00 00 00 00 00 00 00", "-9223372036854775808", "int"));
    BOOST_TEST(reads_typed<Tree>("cc 05", "5", "uint8"));
    BOOST_TEST(reads_typed<Tree>("cd 00 05", "5", "uint16"));
    BOOST_TEST(reads_typed<Tree>("ce 00 00 01 00", "256", "uint32"));
    BOOST_TEST(reads_typed<Tree>("cf 00 00 00 00 00 00 00 05", "5", "uint64"));
    BOOST_TEST(reads_typed<Tree>("d0 05", "5", "int8"));
    BOOST_TEST(reads_typed<Tree>("d0 ff", "-1", "int8"));
    BOOST_TEST(reads_typed<Tree>("d1 00 05", "5", "int16"));
    BOOST_TEST(reads_typed<Tree>("d2 ff ff ff fb", "-5", "int32"));
    BOOST_TEST(reads_typed<Tree>("d3 00 00 00 00 00 00 00 05", "5", "int64"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(integers_write_back_byte_for_byte, Tree, documents) {
    for (auto const hex : {"00",
                           "7f",
                           "cc 80",
                           "cd 01 00",
                           "cf ff ff ff ff ff ff ff ff",
                           "ff",
                           "e0",
                           "d0 df",
                           "d1 ff 7f",
                           "d3 80 00 00 00 00 00 00 00",
                           "cc 05",
                           "cd 00 05",
                           "ce 00 00 01 00",
                           "cf 00 00 00 00 00 00 00 05",
                           "d0 05",
                           "d0 ff",
                           "d1 00 05",
                           "d2 ff ff ff fb",
                           "d3 00 00 00 00 00 00 00 05",
                           "d3 7f ff ff ff ff ff ff ff"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(int_writes_the_shortest_format_and_a_width_name_that_format, Tree,
                              documents) {
    BOOST_TEST(interop_written_hex(typed<Tree>("300", "int")) == "cd 01 2c");
    BOOST_TEST(interop_written_hex(typed<Tree>("-300", "int")) == "d1 fe d4");
    BOOST_TEST(interop_written_hex(typed<Tree>("-9223372036854775808", "int")) ==
               "d3 80 00 00 00 00 00 00 00");
    BOOST_TEST(interop_written_hex(typed<Tree>("5", "uint8")) == "cc 05");
    BOOST_TEST(interop_written_hex(typed<Tree>("5", "uint32")) == "ce 00 00 00 05");
    BOOST_TEST(interop_written_hex(typed<Tree>("5", "int8")) == "d0 05");
    BOOST_TEST(interop_written_hex(typed<Tree>("-1", "int64")) == "d3 ff ff ff ff ff ff ff ff");
    BOOST_TEST(interop_written_hex(typed<Tree>("18446744073709551615", "uint64")) ==
               "cf ff ff ff ff ff ff ff ff");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_value_outside_its_type_is_an_invalid_value, Tree, documents) {
    for (auto const& [payload, type] : cases{{"300", "uint8"},
                                             {"65536", "uint16"},
                                             {"-1", "uint8"},
                                             {"128", "int8"},
                                             {"-129", "int8"},
                                             {"9223372036854775808", "int64"},
                                             {"18446744073709551616", "int"},
                                             {"-9223372036854775809", "int"},
                                             {"1.0", "int"},
                                             {"", "int"},
                                             {"x", "uint8"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(floats_name_their_width_and_write_back_byte_for_byte, Tree,
                              documents) {
    BOOST_TEST(reads_typed<Tree>("ca 3f c0 00 00", "1.5", "float32"));
    BOOST_TEST(reads_typed<Tree>("cb 3f f8 00 00 00 00 00 00", "1.5", "float64"));
    BOOST_TEST(reads_typed<Tree>("cb 3f b9 99 99 99 99 99 9a", "0.1", "float64"));
    BOOST_TEST(reads_typed<Tree>("ca 7f 80 00 00", "inf", "float32"));
    BOOST_TEST(reads_typed<Tree>("cb ff f0 00 00 00 00 00 00", "-inf", "float64"));
    for (auto const hex : {"ca 3f c0 00 00", "cb 3f f8 00 00 00 00 00 00", "ca 3d cc cc cd",
                           "cb 3f b9 99 99 99 99 99 9a", "ca 7f 80 00 00", "ca 7f c0 00 00"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
    auto const overflow = typed<Tree>("1e39", "float32");
    BOOST_TEST(interop_write_fails_at(overflow) == &overflow);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(constants_are_bool_and_null, Tree, documents) {
    BOOST_TEST(reads_typed<Tree>("c3", "true", "bool"));
    BOOST_TEST(reads_typed<Tree>("c2", "false", "bool"));
    BOOST_TEST(reads_typed<Tree>("c0", "", "null"));
    for (auto const hex : {"c3", "c2", "c0"}) {
        BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
    }
    for (auto const& [payload, type] : cases{{"1", "bool"}, {"x", "null"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ext_is_bin_with_its_type_as_an_extension_attribute, Tree, documents) {
    BOOST_TEST(interop_reads_as(bytes("d4 05 61"), bq::make_tree<Tree>({
                                                       {bq::self, "a"},
                                                       {"$bq:t", "bin"},
                                                       {"$bq:x", "5"},
                                                   })));
    BOOST_TEST(interop_reads_as(bytes("c7 03 80 61 62 63"), bq::make_tree<Tree>({
                                                                {bq::self, "abc"},
                                                                {"$bq:t", "bin"},
                                                                {"$bq:x", "-128"},
                                                            })));
    BOOST_TEST(interop_reads_as(bytes("c7 00 7f"), bq::make_tree<Tree>({
                                                       {bq::self, ""},
                                                       {"$bq:t", "bin"},
                                                       {"$bq:x", "127"},
                                                   })));
}

// Timestamp cases from msgpack-test-suite (https://github.com/kawanet/msgpack-test-suite).
// MIT License.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_timestamp_stays_raw_ext_data, Tree, documents) {
    BOOST_TEST(interop_reads_as(bytes("d6 ff 00 00 00 01"), bq::make_tree<Tree>({
                                                                {bq::self, "\x00\x00\x00\x01"sv},
                                                                {"$bq:t", "bin"},
                                                                {"$bq:x", "-1"},
                                                            })));
    for (auto const hex : {"d6 ff 00 00 00 01", "d7 ff 00 00 00 04 00 00 00 01",
                           "c7 0c ff 00 00 00 01 00 00 00 00 00 00 00 01"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ext_writes_back_byte_for_byte_with_fixext_when_it_fits, Tree,
                              documents) {
    for (auto const hex :
         {"d4 05 61", "d5 05 61 62", "d6 05 00 00 00 00", "d7 05 00 00 00 00 00 00 00 00",
          "d8 05 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00", "c7 00 7f",
          "c7 03 80 61 62 63"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
    auto const large = std::string(256, 'a');
    BOOST_TEST(interop_written_hex(bq::make_tree<Tree>({
                   {bq::self, std::string_view(large)},
                   {"$bq:t", "bin"},
                   {"$bq:x", "1"},
               })) == "c8 01 00 01 " + bq::test::msgpack::hex(std::as_bytes(std::span(large))));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(str_is_untyped_and_bin_is_bin, Tree, documents) {
    BOOST_TEST(interop_reads_as(bytes("a1 61"), bq::make_tree<Tree>({{bq::self, "a"}})));
    BOOST_TEST(
        interop_reads_as(bytes("a2 ff fe"), bq::make_tree<Tree>({{bq::self, "\xff\xfe"sv}})));
    BOOST_TEST(reads_typed<Tree>("c4 02 00 ff", "\x00\xff"sv, "bin"));
    BOOST_TEST(
        interop_reads_as(bytes("a5 24 62 71 3a 74"), bq::make_tree<Tree>({{bq::self, "$$bq:t"}})));
    for (auto const hex : {"a1 61", "a2 ff fe", "c4 02 00 ff", "c4 00", "a5 24 62 71 3a 74"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
    BOOST_TEST(interop_written_hex(typed<Tree>("a", "str")) == "a1 61");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(non_shortest_lengths_are_written_shortest, Tree, documents) {
    BOOST_TEST(interop_written_hex(*bq::test::msgpack::interop_read<Tree>(bytes("d9 01 61"))) ==
               "a1 61");
    BOOST_TEST(interop_written_hex(*bq::test::msgpack::interop_read<Tree>(bytes("c5 00 01 61"))) ==
               "c4 01 61");
    BOOST_TEST(interop_written_hex(
                   *bq::test::msgpack::interop_read<Tree>(bytes("c8 00 01 05 61"))) == "d4 05 61");
    BOOST_TEST(interop_written_hex(*bq::test::msgpack::interop_read<Tree>(bytes("dc 00 01 c0"))) ==
               "91 c0");
    BOOST_TEST(interop_written_hex(
                   *bq::test::msgpack::interop_read<Tree>(bytes("df 00 00 00 00"))) == "80");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(containers_have_descriptors_without_a_qualifier, Tree, documents) {
    BOOST_TEST(interop_reads_as(bytes("90"), bq::make_tree<Tree>({{bq::self, "$bq:[]"}})));
    BOOST_TEST(interop_reads_as(bytes("80"), bq::make_tree<Tree>({{bq::self, "$bq:{}"}})));
    BOOST_TEST(interop_reads_as(
        bytes("92 a1 61 c3"),
        bq::make_tree<Tree>({{bq::self, "$bq:[]"},
                             {bq::append(""sv), "a"},
                             {bq::append(""sv), {{bq::self, "true"}, {"$bq:t", "bool"}}}})));
    BOOST_TEST(interop_reads_as(bytes("81 a1 61 a1 62"), bq::make_tree<Tree>({{"a", "b"}})));
    for (auto const hex : {"90", "80", "92 a1 61 c3", "81 a1 61 a1 62", "91 81 a1 61 90"}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(non_text_keys_are_typed_value_keys, Tree, documents) {
    using namespace std::string_literals;
    for (auto const& [hex, key] : std::initializer_list<std::pair<std::string_view, std::string>>{
             {"81 01 c0", "$bq:(int)1"},
             {"81 ff c0", "$bq:(int)-1"},
             {"81 cc 05 c0", "$bq:(uint8)5"},
             {"81 d0 05 c0", "$bq:(int8)5"},
             {"81 d1 ff fb c0", "$bq:(int16)-5"},
             {"81 ca 3f c0 00 00 c0", "$bq:(float32)1.5"},
             {"81 cb 3f f8 00 00 00 00 00 00 c0", "$bq:(float64)1.5"},
             {"81 c3 c0", "$bq:(bool)true"},
             {"81 c0 c0", "$bq:(null)"},
             {"81 c4 02 00 ff c0", "$bq:(bin)\x00\xff"s},
             {"81 c4 00 c0", "$bq:(bin)"}}) {
        BOOST_TEST_CONTEXT(hex) {
            BOOST_TEST(interop_reads_as(
                bytes(hex),
                bq::make_tree<Tree>({{bq::append(std::string_view(key)), {{"$bq:t", "null"}}}})));
            BOOST_TEST(interop_round_trips<Tree>(bytes(hex)));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_ext_key_is_bin_and_its_type_is_dropped, Tree, documents) {
    BOOST_TEST(interop_reads_as(bytes("81 d5 05 00 ff a1 62"),
                                bq::make_tree<Tree>({{bq::append("$bq:(bin)\x00\xff"sv), "b"}})));
    BOOST_TEST(interop_written_hex(bq::make_tree<Tree>(
                   {{bq::append("$bq:(bin)\x00\xff"sv), "b"}})) == "81 c4 02 00 ff a1 62");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(integer_keys_write_back_byte_for_byte, Tree, documents) {
    auto const input = bytes("82 01 02 03 04");
    BOOST_TEST(interop_reads_as(input, bq::make_tree<Tree>({
                                           {"$bq:(int)1", {{bq::self, "2"}, {"$bq:t", "int"}}},
                                           {"$bq:(int)3", {{bq::self, "4"}, {"$bq:t", "int"}}},
                                       })));
    BOOST_TEST(interop_round_trips<Tree>(input));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(invalid_typed_value_keys_fail_at_their_child, Tree, documents) {
    for (auto const key : {"$bq:(uint8)300", "$bq:(int8)128", "$bq:(nint8)-5", "$bq:(float16)1",
                           "$bq:(bignum)1", "$bq:(undefined)", "$bq:(simple)16", "$bq:(int)"}) {
        BOOST_TEST_CONTEXT(key) {
            auto const tree =
                bq::make_tree<Tree>({{"a", "1"}, {bq::append(std::string_view(key)), "x"}});
            BOOST_TEST(interop_write_fails_at(tree) == &std::next(tree.children().begin())->second);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_writer_accepts_only_messagepack_type_names, Tree, documents) {
    for (auto const& [payload, type] : cases{{"1", "float16"},
                                             {"-5", "nint8"},
                                             {"1", "bignum"},
                                             {"", "undefined"},
                                             {"16", "simple"},
                                             {"1", "float"},
                                             {"1", "num"},
                                             {"1", "binary"},
                                             {"1", "timestamp"}}) {
        BOOST_TEST_CONTEXT(type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ext_needs_one_type_in_range_on_bin, Tree, documents) {
    auto const two = bq::make_tree<Tree>({{bq::self, "a"},
                                          {"$bq:t", "bin"},
                                          {bq::append("$bq:x"sv), "1"},
                                          {bq::append("$bq:x"sv), "2"}});
    BOOST_TEST(interop_write_fails_at(two) == &std::next(two.children().begin(), 2)->second);
    for (auto const ext : {"128", "-129", "", "x", "1.0"}) {
        BOOST_TEST_CONTEXT(ext) {
            auto const tree =
                bq::make_tree<Tree>({{bq::self, "a"}, {"$bq:t", "bin"}, {"$bq:x", ext}});
            BOOST_TEST(interop_write_fails_at(tree) == &std::next(tree.children().begin())->second);
        }
    }
    auto const on_text = bq::make_tree<Tree>({{bq::self, "a"}, {"$bq:x", "1"}});
    BOOST_TEST(interop_write_fails_at(on_text) == &on_text.children().begin()->second);
    auto const on_str = bq::make_tree<Tree>({{bq::self, "a"}, {"$bq:t", "str"}, {"$bq:x", "1"}});
    BOOST_TEST(interop_write_fails_at(on_str) == &std::next(on_str.children().begin())->second);
    auto const on_int = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:t", "int"}, {"$bq:x", "1"}});
    BOOST_TEST(interop_write_fails_at(on_int) == &std::next(on_int.children().begin())->second);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(decimal_values_have_no_sign_plus_and_no_leading_zeros, Tree,
                              documents) {
    for (auto const& [payload, type] : cases{{"05", "int"},
                                             {"-0", "int"},
                                             {"+1", "int"},
                                             {"00", "uint8"},
                                             {"-0", "int8"},
                                             {"-05", "int16"}}) {
        BOOST_TEST_CONTEXT(payload << " as " << type) {
            auto const tree = typed<Tree>(payload, type);
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
    for (auto const ext : {"01", "-0", "+1"}) {
        BOOST_TEST_CONTEXT(ext) {
            auto const tree =
                bq::make_tree<Tree>({{bq::self, "a"}, {"$bq:t", "bin"}, {"$bq:x", ext}});
            BOOST_TEST(interop_write_fails_at(tree) == &std::next(tree.children().begin())->second);
        }
    }
    BOOST_TEST(interop_written_hex(typed<Tree>("0", "int8")) == "d0 00");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(containers_take_no_qualifier_and_no_ext, Tree, documents) {
    for (auto const descriptor : {"$bq:[1]", "$bq:{55799}", "$bq:[,]"}) {
        BOOST_TEST_CONTEXT(descriptor) {
            auto const tree = bq::make_tree<Tree>({{bq::self, descriptor}});
            BOOST_TEST(interop_write_fails_at(tree) == &tree);
        }
    }
    auto const tagged = bq::make_tree<Tree>({{"$bq:x", "1"}, {"a", "1"}});
    BOOST_TEST(interop_write_fails_at(tagged) == &tagged.children().begin()->second);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_writer_rejects_other_annotations, Tree, documents) {
    auto const anchored = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:a", "a"}});
    BOOST_TEST(interop_write_fails_at(anchored) != nullptr);
    auto const alias = bq::make_tree<Tree>({{bq::self, "$bq:*a"}});
    BOOST_TEST(interop_write_fails_at(alias) == &alias);
    auto const keyed = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"a", "1"}});
    BOOST_TEST(interop_write_fails_at(keyed) == &keyed.children().begin()->second);
    auto const payload_beside_children = bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}});
    BOOST_TEST(interop_write_fails_at(payload_beside_children) == &payload_beside_children);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_first_faulty_attribute_in_key_order_is_the_failure_node, Tree,
                              documents) {
    auto const second_ext_then_anchor = bq::make_tree<Tree>({{bq::self, ""},
                                                             {"$bq:t", "bin"},
                                                             {bq::append("$bq:x"sv), "1"},
                                                             {bq::append("$bq:x"sv), "2"},
                                                             {"$bq:a", "p"}});
    BOOST_TEST(interop_write_fails_at(second_ext_then_anchor) ==
               &std::next(second_ext_then_anchor.children().begin(), 2)->second);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_ext_type_counts_as_an_entry, Tree, documents) {
    BOOST_TEST(bq::test::msgpack::interop_read<Tree>(bytes("d4 05 61"), {0, 3}).has_value());
    auto const failed = bq::test::msgpack::interop_read<Tree>(bytes("d4 05 61"), {0, 2});
    BOOST_TEST_REQUIRE(!failed.has_value());
    BOOST_TEST(failed.error().code == bq::format::msgpack::read_errc::entry_limit);
}

BOOST_AUTO_TEST_SUITE_END()
