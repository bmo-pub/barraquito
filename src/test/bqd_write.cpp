#include <bq/doc.hpp>
#include <bq/format/bqd.hpp>
#include <bq/make_tree.hpp>

#include "bqd_support.hpp"
#include "format_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <iterator>
#include <memory>
#include <memory_resource>
#include <ranges>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

using namespace std::string_literals;
using namespace std::string_view_literals;

using bq::test::bqd;
using bq::test::documents;

using write_options = bq::format::bqd::write_options;

constexpr write_options unpadded{.max_alignment = 1};

template <class Tree>
std::string written(Tree const& tree, write_options const& options = {}) {
    std::vector<std::byte> out;
    auto const result = bq::bqd.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel), options);
    BOOST_TEST_REQUIRE(result.has_value());
    return {reinterpret_cast<char const*>(out.data()), out.size()};
}

template <class Tree>
Tree small_document() {
    return bq::make_tree<Tree>({
        {"name", "barraquito"},
        {"version", "1.4.2"},
        {"server", {{"host", "localhost"}, {"port", "8080"}}},
        {bq::append("tag"sv), "fast"},
        {bq::append("tag"sv), "small"},
    });
}

// Records the size of every element allocation. Rebound copies (MSVC debug allocates a container
// proxy through one) are not recorded.
template <class T>
struct recording_allocator {
    using value_type = T;

    explicit recording_allocator(std::vector<std::size_t>& sizes) noexcept : sizes(&sizes) {}

    template <class U>
    recording_allocator(recording_allocator<U> const& other) noexcept : sizes(other.sizes) {}

    T* allocate(std::size_t count) {
        if constexpr (std::is_same_v<T, std::byte>) {
            sizes->push_back(count);
        }
        return std::allocator<T>().allocate(count);
    }

    void deallocate(T* pointer, std::size_t count) noexcept {
        std::allocator<T>().deallocate(pointer, count);
    }

    bool operator==(recording_allocator const&) const = default;

    std::vector<std::size_t>* sizes;
};

} // namespace

BOOST_AUTO_TEST_SUITE(bqd_write)

// Spec "Examples": the counted form of the `small` Document, without padding.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_small_document_writes_as_the_counted_example, Tree, documents) {
    BOOST_TEST(written(small_document<Tree>(), unpadded) ==
               "^\x05name~barraquito\0version~1.4.2\0server^\x02host~localhost\0port~8080"
               "\0tag~fast\0tag~small"sv);
}

// Spec "Writer options": lengths and counts use the smallest width; 255 fits u8, 256 needs u32.
BOOST_AUTO_TEST_CASE_TEMPLATE(lengths_and_counts_switch_to_u32_above_255, Tree, documents) {
    constexpr write_options prefixed{.max_alignment = 1, .max_run = 0};
    auto const b255 = std::string(255, 'b');
    auto const b256 = std::string(256, 'b');
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, std::string_view(b255)}}), prefixed) ==
               bqd("`<ff>") + b255);
    BOOST_TEST(written(bq::make_tree<Tree>({{bq::self, std::string_view(b256)}}), prefixed) ==
               bqd("<04 00 01 00 00>") + b256);
    BOOST_TEST(written(bq::make_tree<Tree>({{std::string_view(b255), "v"}}), prefixed) ==
               bqd("^<01><01 ff>") + b255 + bqd("`<01>v"));
    BOOST_TEST(written(bq::make_tree<Tree>({{std::string_view(b256), "v"}}), prefixed) ==
               bqd("^<01><02 00 01 00 00>") + b256 + bqd("`<01>v"));

    auto entries = [](std::size_t count) {
        Tree tree;
        for (std::size_t i = 0; i < count; ++i) {
            tree.children().emplace_back("k");
        }
        return tree;
    };
    std::string keys;
    for (int i = 0; i < 255; ++i) {
        keys += "\0k"sv;
    }
    keys.erase(0, 1);
    BOOST_TEST(written(entries(255), unpadded) == bqd("^<ff><00>") + keys);
    BOOST_TEST(written(entries(256), unpadded) == bqd("<06 00 01 00 00>") + keys + bqd("<00>k"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(max_run_limits_the_length_of_runs, Tree, documents) {
    auto const k16 = std::string(16, 'k');
    auto const k17 = std::string(17, 'k');
    auto const k300 = std::string(300, 'k');
    auto const one = [](std::string_view key) { return bq::make_tree<Tree>({{key, "v"}}); };
    BOOST_TEST(written(one(k16), unpadded) == "^\x01" + k16 + "~v");
    BOOST_TEST(written(one(k17), unpadded) == bqd("^<01><01 11>") + k17 + "~v");
    BOOST_TEST(written(one(k16), {.max_alignment = 1, .max_run = 0}) ==
               bqd("^<01><01 10>") + k16 + bqd("`<01>v"));
    BOOST_TEST(written(one(k300), {.max_alignment = 1, .max_run = SIZE_MAX}) ==
               "^\x01" + k300 + "~v");
}

// Spec "Unprefixed runs": a Key or Payload with a reserved byte is length-prefixed; space is a
// class byte.
BOOST_AUTO_TEST_CASE_TEMPLATE(reserved_bytes_force_the_length_prefix, Tree, documents) {
    BOOST_TEST(written(bq::make_tree<Tree>({{"a b", "c d\x80"}}), unpadded) == "^\x01"
                                                                               "a b~c d\x80"sv);
    BOOST_TEST(written(bq::make_tree<Tree>({{"a{", "b~"}, {"c\n", "\x7f"}}), unpadded) ==
               bqd("^<02><01 02>a{`<02>b~<01 02>c<0a>`<01><7f>"));
    for (char const reserved : "\x00\x01\x1f\x7f~`^{}"sv) {
        auto const key = std::string{'k', reserved};
        BOOST_TEST(written(bq::make_tree<Tree>({{std::string_view(key), "v"}}), unpadded) ==
                   bqd("^<01><01 02>") + key + "~v");
    }
}

// Spec "Writer": a run Key after any class byte (a run, a count, a length-prefixed Key or Payload)
// gets a filler first.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_run_key_after_a_class_byte_gets_a_filler, Tree, documents) {
    BOOST_TEST(written(bq::make_tree<Tree>({{"a", "b{c"}, {"d", "e"}}), unpadded) ==
               bqd("^<02>a`<03>b{c<00>d~e"));
    BOOST_TEST(written(bq::make_tree<Tree>({{"a{b", {{"c", "d"}}}, {"e{f"}, {"g"}}), unpadded) ==
               bqd("^<03><01 03>a{b^<01>c~d<01 03>e{f<00>g"));
    BOOST_TEST(written(bq::make_tree<Tree>({{"a{", "b"}, {"c"}}), unpadded) ==
               bqd("^<02><01 02>a{~b<00>c"));
}

// Spec "Implicit empty Key": the writer omits an empty Key for the first Entry of a container,
// or when the last finished Entry has a part at the step of this Entry's first part or later.
BOOST_AUTO_TEST_CASE_TEMPLATE(empty_keys_are_omitted_where_the_reader_infers_them, Tree,
                              documents) {
    auto const empty = bq::append(""sv);
    BOOST_TEST(written(bq::make_tree<Tree>({{empty, "a"}}), unpadded) == "^\x01~a"sv);
    BOOST_TEST(written(bq::make_tree<Tree>({{"tags", {{empty, "fast"}, {empty, "small"}}}}),
                       unpadded) == "^\x01tags^\x02~fast~small"sv);
    BOOST_TEST(written(bq::make_tree<Tree>({{empty, "p"}, {empty, {{bq::self, "q"}, {"x", "y"}}}}),
                       unpadded) == "^\x02~p~q^\x01x~y"sv);
    BOOST_TEST(written(bq::make_tree<Tree>({{empty, {{"x", "1"}}}, {empty, "q"}}), unpadded) ==
               "^\x02^\x01x~1~q"sv);
    BOOST_TEST(written(bq::make_tree<Tree>({{empty, {{"x", {{"y", "1"}}}}}, {empty, "q"}}),
                       unpadded) == "^\x02^\x01x^\x01y~1~q"sv);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_keys_are_written_where_the_reader_would_misplace_a_part, Tree,
                              documents) {
    auto const empty = bq::append(""sv);
    BOOST_TEST(written(bq::make_tree<Tree>({{"a"}, {empty, "q"}}), unpadded) ==
               bqd("^<02>a<01 00>~q"));
    BOOST_TEST(written(bq::make_tree<Tree>({{"a", "1"}, {empty, {{"b", "2"}}}}), unpadded) ==
               bqd("^<02>a~1<01 00>^<01>b~2"));
    BOOST_TEST(written(bq::make_tree<Tree>({{empty, {{"x", {{"y"}}}}}, {empty, "q"}}), unpadded) ==
               bqd("^<02>^<01>x^<01>y<01 00>~q"));
}

// Spec "Implicit empty Key": a Sequence of records, each ending with a Payload-only field; the
// next record starts with a container, so its empty Key is written.
BOOST_AUTO_TEST_CASE_TEMPLATE(each_record_after_the_first_writes_its_empty_key, Tree, documents) {
    auto const empty = bq::append(""sv);
    auto const records = bq::make_tree<Tree>({
        {empty, {{"id", "1"}, {"name", "ann"}}},
        {empty, {{"id", "2"}, {"name", "bo"}}},
        {empty, {{"id", "3"}, {"name", "cy"}}},
    });
    BOOST_TEST(
        written(records, unpadded) ==
        bqd("^<03>^<02>id~1<00>name~ann<01 00>^<02>id~2<00>name~bo<01 00>^<02>id~3<00>name~cy"));
}

// Spec "Implicit empty Key": a fully empty Entry is always `0x01 0x00`.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_fully_empty_entry_writes_its_empty_key, Tree, documents) {
    auto const empty = bq::append(""sv);
    BOOST_TEST(written(bq::make_tree<Tree>({{empty}}), unpadded) == bqd("^<01><01 00>"));
    BOOST_TEST(written(bq::make_tree<Tree>({{empty, "p"}, {empty}, {empty}}), unpadded) ==
               bqd("^<03>~p<01 00><01 00>"));
}

// Spec "Alignment": the start of each prefixed Payload's bytes is aligned to
// `min(max_alignment, bit_floor(size))` from the start of the write, padded with 0x00.
BOOST_AUTO_TEST_CASE_TEMPLATE(prefixed_payloads_are_aligned_with_zero_fillers, Tree, documents) {
    auto const zeros = [](std::size_t count) { return std::string(count, '\0'); };
    auto const b3 = "\x01\x02\x03"s;
    auto const b8 = std::string(8, '\x01');
    auto const b100 = std::string(100, '\x01');
    auto const b300 = std::string(300, '\x01');
    auto const at_root = [](std::string const& bytes) {
        return bq::make_tree<Tree>({{bq::self, std::string_view(bytes)}});
    };
    auto const in_k = [](std::string const& bytes) {
        return bq::make_tree<Tree>({{"k", std::string_view(bytes)}});
    };
    BOOST_TEST(written(at_root(b8)) == zeros(6) + bqd("`<08>") + b8);
    BOOST_TEST(written(in_k(b3)) == bqd("^<01>k<00>`<03>") + b3);
    BOOST_TEST(written(in_k(b100)) == bqd("^<01>k") + zeros(59) + bqd("`<64>") + b100);
    BOOST_TEST(written(in_k(b300)) == bqd("^<01>k") + zeros(56) + bqd("<04 2c 01 00 00>") + b300);
    BOOST_TEST(written(in_k(b100), {.max_alignment = 16}) ==
               bqd("^<01>k") + zeros(11) + bqd("`<64>") + b100);
    BOOST_TEST(written(in_k("\x01"s)) == bqd("^<01>k`<01><01>"));
    BOOST_TEST(written(in_k(b100), unpadded) == bqd("^<01>k`<64>") + b100);
    BOOST_TEST(written(bq::make_tree<Tree>({{"k", "abcdefgh"}})) == "^\x01k~abcdefgh"sv);
}

// Spec "Writer options": `max_alignment` must be a power of two up to 4096, checked before any
// byte is written.
BOOST_AUTO_TEST_CASE_TEMPLATE(an_invalid_max_alignment_fails_before_any_byte, Tree, documents) {
    auto const tree = small_document<Tree>();
    for (std::size_t const alignment : {0uz, 3uz, 12uz, 8192uz, SIZE_MAX}) {
        BOOST_TEST_CONTEXT("max_alignment " << alignment) {
            std::vector<std::byte> out;
            auto const result = bq::bqd.write(
                tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel),
                {.max_alignment = alignment});
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST(
                bq::test::matches_only(result.error().code, bq::format::errc::invalid_value));
            BOOST_TEST(result.error().code == bq::format::bqd::write_errc::invalid_value);
            BOOST_TEST(out.empty());
            std::ostringstream stream;
            BOOST_TEST(!bq::bqd.write(tree, stream, {.max_alignment = alignment}).has_value());
            BOOST_TEST(stream.str().empty());
        }
    }
    for (std::size_t const alignment : {1uz, 2uz, 4096uz}) {
        BOOST_TEST(written(tree, {.max_alignment = alignment}).size() > 0);
    }
}

// Spec "Structure": the alignment base is the start of the write, not the stream position.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_stream_write_pads_from_its_own_start, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"k", "\x01\x02\x03"}, {"l", std::string(100, '\x01')}});
    auto const expected = written(tree);
    BOOST_TEST(expected == bqd("^<02>k<00>`<03><01 02 03>l") + std::string(52, '\0') +
                               bqd("`<64>") + std::string(100, '\x01'));
    std::ostringstream stream;
    stream << "xyz";
    BOOST_TEST_REQUIRE(bq::bqd.write(tree, stream).has_value());
    BOOST_TEST(stream.str() == "xyz" + expected);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_empty_root_writes_zero_bytes, Tree, documents) {
    BOOST_TEST(written(Tree()).empty());
    std::ostringstream stream;
    BOOST_TEST_REQUIRE(bq::bqd.write(Tree(), stream).has_value());
    BOOST_TEST(stream.str().empty());
}

// Spec "Sink use": a byte container is counted, reserved exactly once, then appended to.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_byte_container_grows_once_to_the_exact_size, Tree, documents) {
    auto const tree = bq::make_tree<Tree>(
        {{"k", "\x01\x02\x03"}, {"l", std::string(5000, '\x01')}, {"m", small_document<Tree>()}});
    auto const expected = written(tree);
    std::vector<std::size_t> sizes;
    std::vector<std::byte, recording_allocator<std::byte>> out(
        1, std::byte{0xAA}, recording_allocator<std::byte>(sizes));
    BOOST_TEST_REQUIRE(
        bq::bqd
            .write(tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel))
            .has_value());
    BOOST_TEST(sizes == (std::vector<std::size_t>{1, 1 + expected.size()}),
               boost::test_tools::per_element());
    BOOST_TEST(std::string(reinterpret_cast<char const*>(out.data()) + 1, out.size() - 1) ==
               expected);
}

// Spec "Wire format tests": every `bqd_bench` shape reads back unchanged.
BOOST_AUTO_TEST_CASE(every_bench_shape_round_trips_into_bq_doc) {
    for (auto const& [name, build] : bq::test::bqd_shapes::all<bq::doc>()) {
        BOOST_TEST_CONTEXT(name) {
            auto const tree = build();
            std::vector<std::byte> out;
            BOOST_TEST_REQUIRE(bq::bqd
                                   .write(tree, std::ranges::subrange(std::back_inserter(out),
                                                                      std::unreachable_sentinel))
                                   .has_value());
            auto const back = bq::bqd.read(out);
            BOOST_TEST_REQUIRE(back.has_value());
            BOOST_TEST((*back == tree));
        }
    }
}

BOOST_AUTO_TEST_CASE(every_bench_shape_round_trips_into_pmr_doc_on_a_monotonic_arena) {
    for (auto const& [name, build] : bq::test::bqd_shapes::all<bq::pmr::doc>()) {
        BOOST_TEST_CONTEXT(name) {
            auto const tree = build();
            std::vector<std::byte> out;
            BOOST_TEST_REQUIRE(bq::bqd
                                   .write(tree, std::ranges::subrange(std::back_inserter(out),
                                                                      std::unreachable_sentinel))
                                   .has_value());
            std::pmr::monotonic_buffer_resource arena;
            auto back = bq::bqd.read<bq::pmr::doc>(out, &arena);
            BOOST_TEST_REQUIRE(back.has_value());
            BOOST_TEST(back->get_allocator().resource() == &arena);
            BOOST_TEST((*back == tree));
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
