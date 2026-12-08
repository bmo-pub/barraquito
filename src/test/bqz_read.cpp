#include <bq/doc.hpp>
#include <bq/executor.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/bqz.hpp>
#include <bq/make_tree.hpp>

#include "binary_support.hpp"
#include "bqd_support.hpp"
#include "bqz_fixtures.hpp"
#include "bqz_support.hpp"
#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <future>
#include <iterator>
#include <memory_resource>
#include <new>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

using bq::test::bqd;
using bq::test::documents;
using bq::test::KiB;
using bq::test::MiB;
using bq::test::binary::bytes;
using bq::test::bqz::frame_builder;
using bq::test::bqz::frame_flags;
using bq::test::bqz::put_little;
using bq::test::bqz::skippable;
using bq::test::bqz::stored_frame;

using errc = bq::format::bqz::read_errc;
using read_options = bq::format::bqz::read_options;
using namespace bq::test::bqz::fixtures;

template <class Tree>
using read_result = std::expected<Tree, bq::format::bqz::read_error>;

bq::executor& one_thread_pool() {
    static bq::thread_pool pool(1);
    return pool;
}

bq::executor& four_thread_pool() {
    static bq::thread_pool pool(4);
    return pool;
}

// Spec "Tests", parallel equals serial: threads 2 and 0 (4 here) with a null Executor (own
// threads), 4 on a `thread_pool(1)`, 0 (4) on a `thread_pool(4)`.
struct parallel_load {
    std::size_t threads;
    char const* name;
    bq::executor* (*executor)();
};

constexpr parallel_load parallel_loads[] = {
    {2, "null", [] { return static_cast<bq::executor*>(nullptr); }},
    {0, "null", [] { return static_cast<bq::executor*>(nullptr); }},
    {4, "thread_pool(1)", [] { return &one_thread_pool(); }},
    {0, "thread_pool(4)", [] { return &four_thread_pool(); }},
};

template <class Tree = bq::doc>
read_result<Tree> read_with(std::span<std::byte const> frame, read_options options,
                            std::size_t threads, bq::executor* executor) {
    bq::scoped_executor const scope(executor);
    options.threads = threads;
    return bq::bqz.read<Tree>(frame, options);
}

template <class Tree>
void check_same_result(read_result<Tree> const& actual, read_result<Tree> const& expected) {
    BOOST_TEST_REQUIRE(actual.has_value() == expected.has_value());
    if (expected) {
        BOOST_TEST((*actual == *expected));
    } else {
        BOOST_TEST((actual.error().code == expected.error().code));
        BOOST_TEST(actual.error().offset == expected.error().offset);
    }
}

// The serial read (threads 1, direct and streamed), after a check that every parallel load gives
// the same result.
template <class Tree = bq::doc>
read_result<Tree> read(std::string_view frame, read_options options = {}) {
    auto const input = std::as_bytes(std::span(frame));
    options.threads = 1;
    auto serial = bq::test::read_direct_and_streamed<Tree>(bq::bqz, input, options);
    for (auto const& load : parallel_loads) {
        BOOST_TEST_CONTEXT("threads " << load.threads << ", " << load.name) {
            check_same_result(read_with<Tree>(input, options, load.threads, load.executor()),
                              serial);
        }
    }
    return serial;
}

// About 300 KB of raw bytes: 5 blocks of 64 KiB.
bq::doc five_block_document() {
    std::string text;
    for (int i = 0; text.size() < 300000; ++i) {
        text += "line " + std::to_string(i % 1000) + " of the text\n";
    }
    return bq::make_tree<bq::doc>({{"text", std::string_view(text)}});
}

// Counts `submit` calls; runs no work, so the parser decodes every block.
class counting_executor final : public bq::executor {
public:
    explicit counting_executor(std::size_t concurrency = 8) : concurrency_(concurrency) {}

    void submit(std::size_t count, std::function<void()> const&) override {
        ++submits;
        helpers += count;
    }

    std::size_t max_concurrency() const override { return concurrency_; }

    std::size_t submits = 0;
    std::size_t helpers = 0;

private:
    std::size_t concurrency_;
};

// Runs jobs on a pool and counts the jobs inside `work`.
class tracking_executor final : public bq::executor {
public:
    void submit(std::size_t count, std::function<void()> const& work) override {
        ++submits;
        pool_.submit(count, [this, work] {
            ++active;
            work();
            --active;
        });
    }

    std::size_t max_concurrency() const override { return pool_.max_concurrency(); }

    std::atomic<std::size_t> submits = 0;
    std::atomic<std::size_t> active = 0;

private:
    bq::thread_pool pool_{4};
};

// Throws `std::bad_alloc` from the allocation after `allowed` allocations.
class failing_resource : public std::pmr::memory_resource {
public:
    explicit failing_resource(std::size_t allowed) : allowed_(allowed) {}

private:
    void* do_allocate(std::size_t size, std::size_t alignment) override {
        if (allowed_ == 0) {
            throw std::bad_alloc();
        }
        --allowed_;
        return std::pmr::new_delete_resource()->allocate(size, alignment);
    }

    void do_deallocate(void* p, std::size_t size, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(p, size, alignment);
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        return this == &other;
    }

    std::size_t allowed_;
};

void check_failure(std::string_view frame, errc code, std::size_t offset,
                   read_options const& options = {}) {
    auto const result = read(frame, options);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == code));
    BOOST_TEST(result.error().offset == offset);
}

// The differential check: a bqz read of `frame` gives what `bq::bqd.read` gives on `raw`.
template <class Tree>
void check_reads_as_bqd(std::string_view frame, std::string_view raw,
                        read_options const& options = {}) {
    auto const expected =
        bq::bqd.read<Tree>(std::as_bytes(std::span(raw)),
                           bq::format::bqd::read_options{options.max_depth, options.max_entries});
    auto const actual = read<Tree>(frame, options);
    BOOST_TEST_REQUIRE(actual.has_value() == expected.has_value());
    if (expected) {
        BOOST_TEST((*actual == *expected));
    } else {
        BOOST_TEST(&actual.error().code.category() == &bq::format::category<errc>());
        BOOST_TEST(actual.error().code.value() == expected.error().code.value());
        BOOST_TEST(actual.error().offset == expected.error().offset);
    }
}

// `raw` in stored blocks: one block, blocks of 1, 2, 3, 7 and 64 Ki - 1 bytes, and (for small
// inputs) every single split. With and without content sizes.
template <class Tree>
void check_splits_read_as_bqd(std::string_view raw, read_options options = {},
                              bool every_split = true) {
    for (bool const sized : {true, false}) {
        frame_flags const flags{.bd = 0x40, .content_size = sized};
        auto const with = [&](std::vector<std::size_t> const& sizes) {
            BOOST_TEST_CONTEXT("content size " << sized << ", blocks " << sizes.front()) {
                if (!sized) {
                    options.max_size = 0;
                }
                check_reads_as_bqd<Tree>(stored_frame(raw, sizes, flags), raw, options);
            }
        };
        for (std::size_t const size : {std::size_t{64 * KiB}, std::size_t{1}, std::size_t{2},
                                       std::size_t{3}, std::size_t{7}, 64 * KiB - 1}) {
            with({size});
        }
        if (every_split) {
            for (std::size_t at = 1; at < raw.size(); ++at) {
                with({at, 64 * KiB});
            }
        }
    }
}

// A raw stream of `count` Entries "a" under an 8-byte count of 2^32.
std::string huge_count(std::size_t count) {
    auto data = bytes("07");
    put_little(data, std::uint64_t{1} << 32, 8);
    for (std::size_t n = 0; n < count; ++n) {
        data += "a\n";
    }
    return data;
}

class largest_request : public std::pmr::memory_resource {
public:
    std::size_t bytes = 0;

private:
    void* do_allocate(std::size_t size, std::size_t alignment) override {
        bytes = std::max(bytes, size);
        return std::pmr::new_delete_resource()->allocate(size, alignment);
    }

    void do_deallocate(void* p, std::size_t size, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(p, size, alignment);
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        return this == &other;
    }
};

} // namespace

BOOST_AUTO_TEST_SUITE(bqz_read)

// Spec "Tests", round trips: `bq::bqz.write` then `read`, into `bq::doc` and into `bq::pmr::doc`
// with a monotonic arena.
BOOST_AUTO_TEST_CASE_TEMPLATE(written_documents_read_back_unchanged, Tree, documents) {
    for (auto const& shape : bq::test::bqd_shapes::all<Tree>()) {
        if (shape.name.contains("16MiB") || shape.name.contains("64MiB") ||
            shape.name.contains("8x1MiB") || shape.name.contains("tree-")) {
            continue;
        }
        auto const tree = shape.build();
        for (std::size_t const block_size : {64 * KiB, 1 * MiB}) {
            BOOST_TEST_CONTEXT(shape.name << ", block size " << block_size) {
                auto const frame = bqz_of(tree, {.block_size = block_size});
                auto const input = std::as_bytes(std::span(frame));
                for (std::size_t const threads : {1, 4}) {
                    bq::scoped_executor const scope(&four_thread_pool());
                    read_options const options{.threads = threads};
                    if constexpr (std::uses_allocator_v<Tree, std::pmr::polymorphic_allocator<>>) {
                        std::pmr::monotonic_buffer_resource arena;
                        auto const result = bq::bqz.read<Tree>(
                            input, options, std::pmr::polymorphic_allocator<>(&arena));
                        BOOST_TEST_REQUIRE(result.has_value());
                        BOOST_TEST((*result == tree));
                    } else {
                        auto const result = bq::bqz.read<Tree>(input, options);
                        BOOST_TEST_REQUIRE(result.has_value());
                        BOOST_TEST((*result == tree));
                    }
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(the_empty_document_reads_back) {
    BOOST_TEST((*read(bqz_of(bq::doc())) == bq::doc()));
}

// Spec "Tests", CLI fixtures: each reads to the expected Document.
BOOST_AUTO_TEST_CASE(frames_of_the_lz4_cli_read) {
    auto const small = small_document();
    BOOST_TEST(raw_of(small).size() == 83u);
    for (auto const fixture :
         {default_flags, content_size, block_checksums, no_frame_crc, joined, skippable_in_front}) {
        BOOST_TEST_CONTEXT(fixture.substr(0, 20)) {
            auto const result = read(bytes(fixture));
            BOOST_TEST_REQUIRE(result.has_value());
            BOOST_TEST((*result == small));
        }
    }
    auto const big = big_document();
    BOOST_TEST(raw_of(big).size() == 100080u);
    for (auto const fixture : {linked, independent_64k}) {
        auto const result = read(bytes(fixture));
        BOOST_TEST_REQUIRE(result.has_value());
        BOOST_TEST((*result == big));
    }
}

// Spec "Tests", block crossings: every bqd part across block boundaries reads as plain bqd.
BOOST_AUTO_TEST_CASE_TEMPLATE(every_part_reads_across_block_boundaries, Tree, documents) {
    check_splits_read_as_bqd<Tree>(sample);
    check_splits_read_as_bqd<Tree>(raw_of(small_document()));
    check_splits_read_as_bqd<Tree>(raw_of(small_document(), {.max_alignment = 1}));
    check_splits_read_as_bqd<Tree>(raw_of(bq::test::bqd_shapes::blobs<bq::doc>(2, 300)));
}

// Long Keys (run and prefixed) above the 64 KiB gap and a Payload above the window.
BOOST_AUTO_TEST_CASE_TEMPLATE(long_keys_and_payloads_read_across_block_boundaries, Tree,
                              documents) {
    std::string const run_key(70 * KiB, 'k');
    std::string const prefixed_key = "\x01" + std::string(70 * KiB, 'p');
    std::string const payload = bq::test::bqd_shapes::random_bytes(150 * KiB, 7);
    bq::doc tree;
    bq::test::bqd_shapes::add(tree, run_key, "v");
    bq::test::bqd_shapes::add(tree, prefixed_key, payload);
    bq::test::bqd_shapes::add(tree, "after", "x");
    auto const raw = raw_of(tree);
    check_splits_read_as_bqd<Tree>(raw, {}, false);
    // Errors after a part that went through the spill vector or into a Payload.
    std::string const long_run_key = "{" + std::string(200 * KiB, 'k');
    std::string prefixed_form = bytes("7b 02");
    put_little(prefixed_form, 200 * KiB, 4);
    prefixed_form += std::string(200 * KiB, 'p');
    std::string payload_form = bytes("7b 6b 04");
    put_little(payload_form, 100 * KiB, 4);
    payload_form += payload.substr(0, 100 * KiB);
    for (auto const& head : {long_run_key, prefixed_form, payload_form}) {
        check_splits_read_as_bqd<Tree>(head + bytes("7f"), {}, false);
        check_splits_read_as_bqd<Tree>(head + "~v" + bytes("0a 0a 7f"), {}, false);
    }
    for (std::size_t const at : {std::size_t{1}, std::size_t{100}, 64 * KiB - 1, 64 * KiB, 70 * KiB,
                                 70 * KiB + 5, 141 * KiB, 200 * KiB}) {
        BOOST_TEST_CONTEXT("split at " << at) {
            check_reads_as_bqd<Tree>(stored_frame(raw, {at, 64 * KiB}, {.bd = 0x70}), raw);
        }
    }
}

// A Payload decoded straight into the Tree or through the slot (blocks shorter than the block
// maximum), from compressed blocks, with checksums.
BOOST_AUTO_TEST_CASE(long_payloads_read_from_compressed_and_linked_blocks) {
    auto const tree = big_document();
    auto const raw = raw_of(tree);
    for (std::size_t const block : {64 * KiB, 30 * KiB}) {
        for (bool const linked_blocks : {false, true}) {
            frame_builder builder({.bd = 0x40,
                                   .block_checksums = true,
                                   .content_checksum = true,
                                   .linked = linked_blocks});
            for (std::size_t at = 0; at < raw.size(); at += block) {
                auto const part = std::string_view(raw).substr(at, block);
                builder.compressed(bq::test::bqz::compress(part), part);
            }
            auto const result = read(builder.build());
            BOOST_TEST_REQUIRE(result.has_value());
            BOOST_TEST((*result == tree));
        }
    }
}

// Spec "Tests", differential errors: bqd's error inputs in a frame fail as plain bqd does.
BOOST_AUTO_TEST_CASE_TEMPLATE(bqd_errors_in_a_frame_fail_as_plain_bqd, Tree, documents) {
    for (auto const hex : bqd_error_inputs) {
        BOOST_TEST_CONTEXT("input " << hex) {
            check_splits_read_as_bqd<Tree>(bytes(hex));
        }
    }
    check_splits_read_as_bqd<Tree>(sample, {.max_depth = 1});
    check_splits_read_as_bqd<Tree>(sample, {.max_entries = 5});
    check_splits_read_as_bqd<Tree>(bqd("{{{}}}"), {.max_depth = 2});
    check_splits_read_as_bqd<Tree>(bqd("^<03>a<0a>b<0a>c"), {.max_entries = 3});
    for (std::size_t size = 0; size < sample.size(); ++size) {
        check_splits_read_as_bqd<Tree>(std::string_view(sample).substr(0, size), {}, false);
    }
}

BOOST_AUTO_TEST_CASE(two_joined_documents_give_trailing_data) {
    auto const raw = raw_of(small_document());
    auto const frame = bqz_of(small_document());
    check_reads_as_bqd<bq::doc>(frame + frame, raw + raw);
}

BOOST_AUTO_TEST_CASE(skippable_frames_are_skipped_anywhere) {
    auto const raw = raw_of(small_document());
    auto const half = raw.size() / 2;
    auto const input = skippable("") + stored_frame(raw.substr(0, half), {7}) +
                       skippable("xyz", 15) + stored_frame(raw.substr(half), {64 * KiB}) +
                       skippable("end", 3);
    BOOST_TEST((*read(input) == small_document()));
    BOOST_TEST((*read(skippable("only")) == bq::doc()));
}

// Blocks shorter than the block maximum anywhere, and frames of different block maximums.
BOOST_AUTO_TEST_CASE(short_blocks_and_mixed_block_maximums_read) {
    auto const tree = big_document();
    auto const raw = raw_of(tree);
    auto const input = stored_frame(raw.substr(0, 1000), {10, 990}, {.bd = 0x70}) +
                       stored_frame(raw.substr(1000), {5, 64 * KiB}, {.bd = 0x40});
    BOOST_TEST((*read(input) == tree));
}

// Spec "Errors": one input per row, at its compressed offset.
BOOST_AUTO_TEST_CASE(frame_errors_have_their_codes_and_compressed_offsets) {
    auto const raw = bytes("7e 61");
    auto const frame = stored_frame(raw, {64 * KiB}); // block header at 15, end mark at 21
    auto with_byte = [](std::string text, std::size_t at, unsigned value) {
        text[at] = static_cast<char>(value);
        return text;
    };
    check_failure("", errc::truncated_frame, 0);
    check_failure(with_byte(frame, 0, 0x05), errc::bad_frame, 0);
    check_failure(with_byte(frame, 4, 0x28), errc::bad_frame, 4);
    check_failure(with_byte(frame, 4, 0xA8), errc::bad_frame, 4);
    check_failure(with_byte(frame, 4, 0x6A), errc::bad_frame, 4);
    check_failure(with_byte(frame, 5, 0xC0), errc::bad_frame, 5);
    check_failure(with_byte(frame, 5, 0x41), errc::bad_frame, 5);
    check_failure(with_byte(frame, 5, 0x30), errc::bad_frame, 5);
    check_failure(with_byte(frame, 14, frame[14] ^ 1), errc::bad_frame, 14);
    check_failure(frame + "garbage!", errc::bad_frame, frame.size());
    check_failure(frame + bytes("04 22 4d"), errc::truncated_frame, frame.size());
    check_failure(frame + bytes("01"), errc::truncated_frame, frame.size());
    check_failure(bytes("02 21 4c 18 00 00 00 00"), errc::unsupported_frame, 0);
    check_failure(frame_builder({.dictionary_id = 7}).stored(raw).build(), errc::unsupported_frame,
                  4);

    auto const bad_block = frame_builder().compressed(bytes("ff ff ff"), raw).build();
    check_failure(bad_block, errc::bad_block, 15);
    auto oversized = frame_builder().header(2);
    put_little(oversized, 64 * KiB + 1, 4);
    check_failure(oversized + std::string(64 * KiB + 1, 'x'), errc::bad_block, 15);

    auto const checked =
        frame_builder({.block_checksums = true, .content_checksum = true}).stored(raw).build();
    // Block header 15, data 19, block checksum 21, end mark 25, content checksum 29.
    BOOST_TEST(read(checked).has_value());
    check_failure(with_byte(checked, 21, checked[21] ^ 1), errc::checksum_mismatch, 21);
    check_failure(with_byte(checked, 29, checked[29] ^ 1), errc::checksum_mismatch, 29);
    check_failure(frame_builder().stored(raw).build(1), errc::size_mismatch, 15);
    check_failure(frame_builder().stored(raw).build(3), errc::size_mismatch, 21);
    check_failure(frame_builder({.content_checksum = true}).stored(raw).build(3),
                  errc::size_mismatch, 21);
}

// Spec "Errors": a block that decodes past its frame's block maximum is a bad block, serial
// and parallel, whatever the block maximum of the other frames.
BOOST_AUTO_TEST_CASE(a_block_past_its_frames_block_maximum_is_a_bad_block) {
    for (auto const& input : oversized_block_inputs()) {
        BOOST_TEST_CONTEXT(input.name) {
            check_failure(input.frame, errc::bad_block, input.offset);
        }
    }
}

// Spec "Errors", `truncated_frame`: the input ends inside each part of a frame.
BOOST_AUTO_TEST_CASE(a_truncated_frame_fails_at_the_part_it_ends_in) {
    auto const raw = bytes("7e 61");
    auto const checked =
        frame_builder({.block_checksums = true, .content_checksum = true}).stored(raw).build();
    BOOST_TEST_REQUIRE(checked.size() == 33u);
    for (std::size_t size = 0; size < checked.size(); ++size) {
        std::size_t const part = size < 15   ? 0
                                 : size < 21 ? 15
                                 : size < 25 ? 21
                                 : size < 29 ? 25
                                             : 29;
        BOOST_TEST_CONTEXT("size " << size) {
            check_failure(checked.substr(0, size), errc::truncated_frame, part);
        }
    }
    check_failure(skippable("abc").substr(0, 9), errc::truncated_frame, 0);
}

// Spec "Limits", `max_size`.
BOOST_AUTO_TEST_CASE(max_size_bounds_the_raw_bytes) {
    auto const raw = bytes("7e 61 62 63 64 65 66"); // 7 bytes
    check_failure(stored_frame(raw, {64 * KiB}), errc::size_limit, 0, {.max_size = 6});
    BOOST_TEST(read(stored_frame(raw, {64 * KiB}), {.max_size = 7}).has_value());
    auto const joined_frames =
        stored_frame(raw.substr(0, 2), {64 * KiB}) + stored_frame(raw.substr(2), {64 * KiB});
    check_failure(joined_frames, errc::size_limit, 2, {.max_size = 6});
    auto const unsized = stored_frame(raw, {1}, {.content_size = false});
    check_failure(unsized, errc::size_limit, 4, {.max_size = 4});
    BOOST_TEST(read(unsized, {.max_size = 7}).has_value());
    auto const long_payload =
        stored_frame(bytes("60 10") + std::string(16, 'x'), {1}, {.content_size = false});
    check_failure(long_payload, errc::size_limit, 8, {.max_size = 8});
    check_failure(stored_frame(bytes("60 ff"), {1}, {.content_size = false}), errc::size_limit, 8,
                  {.max_size = 8});
    BOOST_TEST(read(long_payload, {.max_size = 0}).has_value());
    auto const claims_more = frame_builder().stored(raw).build(std::uint64_t{1} << 40);
    check_failure(claims_more, errc::size_limit, 0);
    check_failure(claims_more, errc::size_mismatch, 26, {.max_size = 0});
}

// Spec "Limits", reserve cap: a frame that claims a large content size and a count of 2^32 does
// not make a large reservation.
BOOST_AUTO_TEST_CASE(a_huge_count_fails_without_a_large_reservation) {
    auto const frame = frame_builder().stored(huge_count(8)).build(std::uint64_t{1} << 40);
    largest_request resource;
    auto const result = bq::bqz.read<bq::pmr::doc>(std::as_bytes(std::span(frame)),
                                                   {.max_entries = 4, .max_size = 0},
                                                   std::pmr::polymorphic_allocator<>(&resource));
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == errc::entry_limit));
    BOOST_TEST(resource.bytes < 4096u);
}

// Spec "Frame index": totals, parallel eligibility, and the block list only when asked.
BOOST_AUTO_TEST_CASE(the_frame_index_walks_frames_without_decoding) {
    namespace detail = bq::format::bqz::detail;
    auto const raw = std::string(100, 'r');
    auto const input = stored_frame(raw, {40}) + skippable("s") +
                       stored_frame(raw.substr(0, 10), {64 * KiB}, {.bd = 0x50});
    auto const bytes_of = [](std::string const& text) { return std::as_bytes(std::span(text)); };

    auto const serial = detail::index_frames(bytes_of(input), 0, false);
    BOOST_TEST(serial.data_frames == 2u);
    BOOST_TEST(serial.block_count == 4u);
    BOOST_TEST((serial.total == std::optional<std::uint64_t>(110)));
    BOOST_TEST(serial.largest_block_maximum == 256 * KiB);
    BOOST_TEST(serial.parallel);
    BOOST_TEST(serial.frames.empty());
    BOOST_TEST(serial.blocks.empty());

    auto const parallel = detail::index_frames(bytes_of(input), 0, true);
    BOOST_TEST_REQUIRE(parallel.frames.size() == 2u);
    BOOST_TEST((parallel.frames[1].raw_start == std::optional<std::uint64_t>(100)));
    BOOST_TEST_REQUIRE(parallel.blocks.size() == 4u);
    BOOST_TEST(parallel.blocks[3].frame == 1u);
    BOOST_TEST(parallel.blocks[3].raw_start == 100u);
    BOOST_TEST(parallel.blocks[0].header == 15u);

    auto const unsized = stored_frame(raw, {64 * KiB}, {.content_size = false, .linked = true});
    auto const serial_only = detail::index_frames(bytes_of(unsized + input), 0, false);
    BOOST_TEST(!serial_only.total);
    BOOST_TEST(!serial_only.parallel);

    auto const broken = detail::index_frames(bytes_of(input + "xyz"), 0, false);
    BOOST_TEST_REQUIRE(broken.error.has_value());
    BOOST_TEST((broken.error->code == errc::truncated_frame));
    BOOST_TEST(broken.error->offset == input.size());
    BOOST_TEST(!broken.total);

    auto const limited = detail::index_frames(bytes_of(input), 105, false);
    BOOST_TEST_REQUIRE(limited.size_error.has_value());
    BOOST_TEST(limited.size_error->offset == 100u);
}

// Spec "What the reader accepts": plain bqd does not detect LZ4 input.
BOOST_AUTO_TEST_CASE(plain_bqd_does_not_read_a_bqz_file) {
    auto const frame = bqz_of(small_document());
    auto const result = bq::bqd.read(std::as_bytes(std::span(frame)));
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::format::bqd::read_errc::unexpected_end));
    BOOST_TEST(result.error().offset == frame.size());
}

// Spec "Threads in read": a failure in a block decoded ahead is reported when the parser reaches
// that block, with the serial path's code and offset.
BOOST_AUTO_TEST_CASE(errors_in_blocks_decoded_ahead_fail_as_in_the_serial_read) {
    auto const raw = raw_of(five_block_document());
    for (bool const content_checksum : {false, true}) {
        auto const checked = stored_frame(
            raw, {64 * KiB}, {.block_checksums = true, .content_checksum = content_checksum});
        BOOST_TEST_REQUIRE(read(checked).has_value());
        std::size_t const block_step = 4 + 64 * KiB + 4;
        for (std::size_t block = 0; block < 5; ++block) {
            BOOST_TEST_CONTEXT("content checksum " << content_checksum << ", block " << block) {
                auto broken = checked;
                auto const data = 15 + block * block_step + 4;
                broken[data + 100] = static_cast<char>(broken[data + 100] ^ 1);
                auto const data_size = std::min(64 * KiB, raw.size() - block * 64 * KiB);
                check_failure(broken, errc::checksum_mismatch, data + data_size);
            }
        }
    }
    auto const frame =
        stored_frame(raw, {64 * KiB}, {.block_checksums = true, .content_checksum = true});
    auto broken = frame;
    broken.back() = static_cast<char>(broken.back() ^ 1);
    check_failure(broken, errc::checksum_mismatch, frame.size() - 4);

    auto const builder = frame_builder().split(raw, {64 * KiB});
    BOOST_TEST(!read(builder.build(raw.size() - 1)).has_value());
    check_failure(builder.build(raw.size() + 1), errc::size_mismatch, builder.build().size() - 4);

    frame_builder compressed;
    std::size_t third_block = 15;
    for (std::size_t at = 0; at < raw.size(); at += 64 * KiB) {
        auto const part = std::string_view(raw).substr(at, 64 * KiB);
        auto const data = at == 2 * 64 * KiB ? bytes("ff ff ff") : bq::test::bqz::compress(part);
        if (at < 2 * 64 * KiB) {
            third_block += 4 + data.size();
        }
        compressed.compressed(data, part);
    }
    check_failure(compressed.build(), errc::bad_block, third_block);

    auto const written = bqz_of(five_block_document(), {.block_size = 64 * KiB});
    for (std::size_t at = 20; at < written.size(); at += 9973) {
        BOOST_TEST_CONTEXT("byte " << at) {
            auto changed = written;
            changed[at] = static_cast<char>(changed[at] ^ 0x5a);
            static_cast<void>(read(changed));
        }
    }
}

// Short non-last blocks, joined frames and skippable frames between them, with helpers.
BOOST_AUTO_TEST_CASE(short_blocks_and_joined_frames_read_with_helpers) {
    auto const tree = five_block_document();
    auto const raw = raw_of(tree);
    for (std::size_t const first : {std::size_t{1}, std::size_t{50000}, 64 * KiB - 1}) {
        BOOST_TEST_CONTEXT("first block " << first) {
            auto const frame = stored_frame(raw, {first, 64 * KiB},
                                            {.block_checksums = true, .content_checksum = true});
            BOOST_TEST((*read(frame) == tree));
        }
    }
    auto const half = 150000;
    auto const frames = stored_frame(raw.substr(0, half), {64 * KiB}) + skippable("s") +
                        stored_frame(raw.substr(half), {30000}, {.content_checksum = true});
    BOOST_TEST((*read(frames) == tree));
}

// Spec "Threads": `min(threads', 4, blocks)` threads, the caller included; serial without an
// Executor read for one thread, one block, linked blocks or a missing content size.
BOOST_AUTO_TEST_CASE(the_thread_count_follows_threads_and_blocks) {
    auto const tree = five_block_document();
    auto const raw = raw_of(tree);
    auto const frame = bqz_of(tree, {.block_size = 64 * KiB});
    auto const helpers_for = [&](std::string const& input, std::size_t threads,
                                 std::size_t concurrency = 8) {
        counting_executor counter(concurrency);
        auto const result = read_with(std::as_bytes(std::span(input)), {}, threads, &counter);
        BOOST_TEST_REQUIRE(result.has_value());
        BOOST_TEST((*result == tree));
        BOOST_TEST(counter.submits == (counter.helpers > 0 ? 1u : 0u));
        return counter.helpers;
    };
    BOOST_TEST(helpers_for(frame, 1) == 0);
    BOOST_TEST(helpers_for(frame, 2) == 1);
    BOOST_TEST(helpers_for(frame, 3) == 2);
    BOOST_TEST(helpers_for(frame, 1000) == 3);
    BOOST_TEST(helpers_for(frame, 0, 3) == 2);
    BOOST_TEST(helpers_for(frame, 0, 1) == 0);
    BOOST_TEST(helpers_for(stored_frame(raw, {200000}, {.bd = 0x50}), 4) == 1);
    BOOST_TEST(helpers_for(bqz_of(tree, {.block_size = 4 * MiB}), 4) == 0);
    BOOST_TEST(helpers_for(stored_frame(raw, {64 * KiB}, {.content_size = false}), 4) == 0);
    BOOST_TEST(helpers_for(stored_frame(raw, {64 * KiB}, {.linked = true}), 4) == 0);
}

// Spec "Internal protocol": a nested bqz `read` inside a job on a one-thread pool does not
// deadlock; the parser decodes the blocks its helper never takes.
BOOST_AUTO_TEST_CASE(a_read_nested_in_a_job_on_a_one_thread_pool_finishes) {
    auto const tree = five_block_document();
    auto const frame = bqz_of(tree, {.block_size = 64 * KiB});
    bq::thread_pool pool(1);
    std::promise<bool> done;
    auto finished = done.get_future();
    pool.submit(1, [&] {
        auto const result = read_with(std::as_bytes(std::span(frame)), {}, 4, &pool);
        done.set_value(result.has_value() && *result == tree);
    });
    BOOST_TEST_REQUIRE((finished.wait_for(std::chrono::minutes(2)) == std::future_status::ready));
    BOOST_TEST(finished.get());
}

// Spec "Internal protocol": an exception in the parser (here `std::bad_alloc` from the Tree's
// allocator) leaves the call only after every job has stopped.
BOOST_AUTO_TEST_CASE(an_exception_in_the_parser_leaves_no_running_job) {
    bq::doc tree;
    for (int i = 0; i < 2000; ++i) {
        bq::test::bqd_shapes::add(tree, "key " + std::to_string(i),
                                  bq::test::bqd_shapes::random_bytes(1000, i));
    }
    auto const frame = bqz_of(tree, {.block_size = 64 * KiB});
    auto const input = std::as_bytes(std::span(frame));
    for (std::size_t const allowed : {std::size_t{300}, std::size_t{1500}}) {
        BOOST_TEST_CONTEXT("allowed " << allowed) {
            tracking_executor executor;
            failing_resource resource(allowed);
            bq::scoped_executor const scope(&executor);
            BOOST_CHECK_THROW(
                (void)bq::bqz.read<bq::pmr::doc>(input, {.threads = 4},
                                                 std::pmr::polymorphic_allocator<>(&resource)),
                std::bad_alloc);
            BOOST_TEST(executor.active.load() == 0u);
            BOOST_TEST(executor.submits.load() == 1u);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
