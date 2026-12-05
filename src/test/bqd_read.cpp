#include <bq/doc.hpp>
#include <bq/format/bqd.hpp>
#include <bq/make_tree.hpp>

#include "bqd_support.hpp"
#include "format_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace {

using namespace std::string_view_literals;

using bq::test::bqd;
using bq::test::documents;

template <class Tree>
std::expected<Tree, bq::format::bqd::read_error> read(std::string_view data,
                                                      bq::format::bqd::read_options options = {}) {
    auto result =
        bq::test::read_direct_and_streamed<Tree>(bq::bqd, std::as_bytes(std::span(data)), options);
    bq::test::check_view_matches_read(std::as_bytes(std::span(data)), result, options);
    if (!result) {
        BOOST_TEST_MESSAGE("read fails: " << result.error().code.message() << " at "
                                          << result.error().offset);
    }
    return result;
}

template <class Tree>
bool reads_as(std::string_view data, Tree const& expected) {
    auto const result = read<Tree>(data);
    return result.has_value() && *result == expected;
}

} // namespace

BOOST_AUTO_TEST_SUITE(bqd_read)

// Spec "Grammar": an empty input, or one of fillers only, is the empty Document.
BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_input_is_the_empty_document, Tree, documents) {
    BOOST_TEST(reads_as(""sv, Tree()));
    BOOST_TEST(reads_as(bqd("<00 09 0a 0d 00 00 00 00 00 00 00 00 00 00>"), Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(payloads_read_in_every_form, Tree, documents) {
    auto const abc = bq::make_tree<Tree>({{bq::self, "abc"}});
    BOOST_TEST(reads_as("~abc"sv, abc));
    BOOST_TEST(reads_as(bqd("`<03>abc"), abc));
    BOOST_TEST(reads_as(bqd("<04 03 00 00 00>abc"), abc));
    BOOST_TEST(reads_as(bqd("<05 03 00 00 00 00 00 00 00>abc"), abc));
    BOOST_TEST(reads_as(bqd("`<00>"), Tree()));
    BOOST_TEST(reads_as(bqd("<04 00 00 00 00>"), Tree()));
    BOOST_TEST(
        reads_as(bqd("`<04><00 ff 7e 7d>"), bq::make_tree<Tree>({{bq::self, "\0\xFF~}"sv}})));
    BOOST_TEST(reads_as("~a b\x80"sv, bq::make_tree<Tree>({{bq::self, "a b\x80"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keys_read_in_every_form, Tree, documents) {
    auto const ab = bq::make_tree<Tree>({{"ab", "1"}});
    BOOST_TEST(reads_as(bqd("^<01>ab~1"), ab));
    BOOST_TEST(reads_as(bqd("^<01><01 02>ab~1"), ab));
    BOOST_TEST(reads_as(bqd("^<01><02 02 00 00 00>ab~1"), ab));
    BOOST_TEST(reads_as(bqd("^<01><03 02 00 00 00 00 00 00 00>ab~1"), ab));
    BOOST_TEST(reads_as(bqd("^<01><01 03>a{}~1"), bq::make_tree<Tree>({{"a{}", "1"}})));
    BOOST_TEST(reads_as(bqd("^<01><01 00>"), bq::make_tree<Tree>({{bq::append(""sv)}})));
    BOOST_TEST(reads_as(bqd("^<02>a<01 00>"), bq::make_tree<Tree>({{"a"}, {bq::append(""sv)}})));
}

// Spec "Lead bytes": counted containers of every width, end-marked ones and empty ones.
BOOST_AUTO_TEST_CASE_TEMPLATE(containers_read_in_every_form, Tree, documents) {
    auto const ab = bq::make_tree<Tree>({{"a", "1"}, {"b"}});
    BOOST_TEST(reads_as(bqd("^<02>a~1<0a>b"), ab));
    BOOST_TEST(reads_as(bqd("<06 02 00 00 00>a~1<0a>b"), ab));
    BOOST_TEST(reads_as(bqd("<07 02 00 00 00 00 00 00 00>a~1<0a>b"), ab));
    BOOST_TEST(reads_as(bqd("{a~1<0a>b}"), ab));
    BOOST_TEST(reads_as(bqd("^<00>"), Tree()));
    BOOST_TEST(reads_as(bqd("<07 00 00 00 00 00 00 00 00>"), Tree()));
    BOOST_TEST(reads_as(bqd("{}"), Tree()));
    BOOST_TEST(reads_as(bqd("~p^<01>a"), bq::make_tree<Tree>({{bq::self, "p"}, {"a"}})));
}

// Spec "Parser": a counted container inside an end-marked one, and the reverse.
BOOST_AUTO_TEST_CASE_TEMPLATE(counted_and_end_marked_containers_nest_in_each_other, Tree,
                              documents) {
    auto const expected = bq::make_tree<Tree>({
        {"a", {{"b", "1"}, {"c", {{"d", "2"}}}}},
        {"e", "3"},
    });
    BOOST_TEST(reads_as(bqd("{a^<02>b~1<0a>c{d~2}e~3}"), expected));
    BOOST_TEST(reads_as(bqd("^<02>a{b~1<0a>c^<01>d~2<0a>}e~3"), expected));
    BOOST_TEST(reads_as(bqd("{a{b~1<0a>c{d~2}}e~3}"), expected));
}

// Spec "Implicit empty Key": a Payload, size or container lead byte starts an Entry with an
// empty Key; a part at an earlier step than the last part starts the next Entry.
BOOST_AUTO_TEST_CASE_TEMPLATE(entries_that_start_with_a_part_have_an_empty_key, Tree, documents) {
    BOOST_TEST(
        reads_as(bqd("^<01>tags{~fast~small}"),
                 bq::make_tree<Tree>(
                     {{"tags", {{bq::append(""sv), "fast"}, {bq::append(""sv), "small"}}}})));
    BOOST_TEST(reads_as(bqd("{~a<11 00>^<01>b~1~c<11 00>^<00><11 00>{}}"),
                        bq::make_tree<Tree>({{bq::append(""sv), {{bq::self, "a"}, {"b", "1"}}},
                                             {bq::append(""sv), "c"},
                                             {bq::append(""sv)}})));
}

// Spec "Implicit empty Key": the last Entry of a counted container still takes parts, so a
// record that starts with a container after a Payload-only field needs `0x01 0x00`.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_last_entry_of_a_counted_container_takes_later_parts, Tree,
                              documents) {
    BOOST_TEST(reads_as(
        bqd("^<02>^<01>a~1<01 00>^<01>b~2"),
        bq::make_tree<Tree>({{bq::append(""sv), {{"a", "1"}}}, {bq::append(""sv), {{"b", "2"}}}})));
    BOOST_TEST(reads_as(
        bqd("^<01>^<01>a~1^<01>b~2"),
        bq::make_tree<Tree>({{bq::append(""sv), {{"a", {{bq::self, "1"}, {"b", "2"}}}}}})));
}

// Spec "Grammar": fillers may come before any lead byte, in runs of any length, and after the
// root; they never end an Entry or a container.
BOOST_AUTO_TEST_CASE_TEMPLATE(fillers_are_skipped_before_any_lead_byte, Tree, documents) {
    auto const expected =
        bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"b", "22"}}}, {bq::append(""sv), "3"}});
    BOOST_TEST(reads_as(bqd("{a~1{b`<02>22}~3}"), expected));
    BOOST_TEST(reads_as(bqd("<0d 0a 09 00>{<00>a<09>~1<0a>{<0d>b<00 00 00 00 00 00 00 00 00 00 "
                            "00>`<02>22<00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00>}"
                            "<09>~3<00>}<0a 00 00 00 00 00 00 00 00 00>"),
                        expected));
    BOOST_TEST(reads_as(bqd("^<02>a~1<00 00 00 00 00 00 00 00 00 00 00 00 00 00 00>b~2"),
                        bq::make_tree<Tree>({{"a", "1"}, {"b", "2"}})));
}

// Spec "Size": readers skip the size part and never check its value.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_size_part_is_skipped, Tree, documents) {
    auto const expected = bq::make_tree<Tree>({{"a", {{"b"}}}});
    BOOST_TEST(reads_as(bqd("<11 ff>^<01>a<11 05>^<01>b"), expected));
    BOOST_TEST(reads_as(bqd("<12 ff ff ff ff>^<01>a<12 00 00 00 00>{b}"), expected));
    BOOST_TEST(reads_as(bqd("<13 ff ff ff ff ff ff ff ff>^<01>a<13 01 00 00 00 00 00 00 00>{b}"),
                        expected));
    BOOST_TEST(reads_as(bqd("~p<11 00>"), bq::make_tree<Tree>({{bq::self, "p"}})));
    BOOST_TEST(reads_as(bqd("{a<11 00>}"), bq::make_tree<Tree>({{"a"}})));
}

// Spec "Examples": the text-editor form and the counted form of the `small` Document.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_examples_read_as_the_small_document, Tree, documents) {
    auto const small = bq::make_tree<Tree>({
        {"name", "barraquito"},
        {"version", "1.4.2"},
        {"server", {{"host", "localhost"}, {"port", "8080"}}},
        {bq::append("tag"sv), "fast"},
        {bq::append("tag"sv), "small"},
    });
    BOOST_TEST(reads_as("{name~barraquito\nversion~1.4.2\nserver{host~localhost\nport~8080}\n"
                        "tag~fast\ntag~small}"sv,
                        small));
    BOOST_TEST(reads_as("^\x05name~barraquito\0version~1.4.2\0server^\x02host~localhost\0port~8080"
                        "\0tag~fast\0tag~small"sv,
                        small));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(u64_lengths_and_counts_read, Tree, documents) {
    BOOST_TEST(reads_as(bqd("<07 02 00 00 00 00 00 00 00><03 01 00 00 00 00 00 00 00>k"
                            "<05 02 00 00 00 00 00 00 00>vw<03 00 00 00 00 00 00 00 00>"),
                        bq::make_tree<Tree>({{"k", "vw"}, {bq::append(""sv)}})));
}

BOOST_AUTO_TEST_SUITE_END()
