#include <bq/doc.hpp>
#include <bq/doc_view.hpp>
#include <bq/executor.hpp>
#include <bq/flexarray.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/bqz.hpp>
#include <bq/make_tree.hpp>
#include <bq/mapped_file.hpp>

#include "binary_support.hpp"
#include "bqd_support.hpp"
#include "bqz_fixtures.hpp"
#include "bqz_support.hpp"
#include "file_support.hpp"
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
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using bq::test::KiB;
using bq::test::MiB;
using bq::test::binary::bytes;
using bq::test::bqz::frame_builder;
using bq::test::bqz::frame_flags;
using bq::test::bqz::stored_frame;
using namespace bq::test::bqz::fixtures;

using errc = bq::format::bqz::read_errc;
using read_options = bq::format::bqz::read_options;

using view_result = std::expected<bq::doc_view, bq::format::bqz::read_error>;

bq::executor& one_thread_pool() {
    static bq::thread_pool pool(1);
    return pool;
}

bq::executor& four_thread_pool() {
    static bq::thread_pool pool(4);
    return pool;
}

// Spec "Tests", parallel equals serial: threads 4 with a null Executor (own threads), a
// `thread_pool(1)` and a `thread_pool(4)`.
struct parallel_load {
    char const* name;
    bq::executor* (*executor)();
};

constexpr parallel_load parallel_loads[] = {
    {"null", [] { return static_cast<bq::executor*>(nullptr); }},
    {"thread_pool(1)", [] { return &one_thread_pool(); }},
    {"thread_pool(4)", [] { return &four_thread_pool(); }},
};

view_result view_with(std::span<std::byte const> frame, read_options options, std::size_t threads,
                      bq::executor* executor) {
    bq::scoped_executor const scope(executor);
    options.threads = threads;
    return bq::bqz.view(frame, options);
}

void check_same_result(view_result const& actual, view_result const& expected) {
    BOOST_TEST_REQUIRE(actual.has_value() == expected.has_value());
    if (expected) {
        BOOST_TEST(std::ranges::equal(actual->bytes(), expected->bytes()));
    } else {
        BOOST_TEST((actual.error().code == expected.error().code));
        BOOST_TEST(actual.error().offset == expected.error().offset);
    }
}

// The serial view (threads 1), after a check that every parallel load gives the same result.
view_result view(std::string_view frame, read_options const& options = {}) {
    auto const bytes = std::as_bytes(std::span(frame));
    auto serial = view_with(bytes, options, 1, nullptr);
    for (auto const& load : parallel_loads) {
        BOOST_TEST_CONTEXT("threads 4, " << load.name) {
            check_same_result(view_with(bytes, options, 4, load.executor()), serial);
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

// Counts `submit` calls; runs no work, so the caller decodes every block.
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

void check_failure(std::string_view frame, errc code, std::size_t offset,
                   read_options const& options = {}) {
    auto const result = view(frame, options);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == code));
    BOOST_TEST(result.error().offset == offset);
}

// The differential check: a bqz view of `frame` gives what `bq::bqd.view` gives on `raw`.
void check_views_as_bqd(std::string_view frame, std::string_view raw,
                        read_options const& options = {}) {
    auto const expected =
        bq::bqd.view(std::as_bytes(std::span(raw)),
                     bq::format::bqd::read_options{options.max_depth, options.max_entries});
    auto const actual = view(frame, options);
    BOOST_TEST_REQUIRE(actual.has_value() == expected.has_value());
    if (expected) {
        BOOST_TEST((bq::doc(*actual) == bq::doc(*expected)));
    } else {
        BOOST_TEST(&actual.error().code.category() == &bq::format::category<errc>());
        BOOST_TEST(actual.error().code.value() == expected.error().code.value());
        BOOST_TEST(actual.error().offset == expected.error().offset);
    }
}

// `raw` in stored blocks of 1, 2, 3, 7, 64 Ki - 1 and 64 Ki bytes, and (for small inputs) every
// single split. With and without content sizes.
void check_splits_view_as_bqd(std::string_view raw, read_options const& options = {},
                              bool every_split = true) {
    for (bool const sized : {true, false}) {
        frame_flags const flags{.bd = 0x40, .content_size = sized};
        auto const with = [&](std::vector<std::size_t> const& sizes) {
            BOOST_TEST_CONTEXT("content size " << sized << ", blocks " << sizes.front()) {
                check_views_as_bqd(stored_frame(raw, sizes, flags), raw, options);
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

} // namespace

BOOST_AUTO_TEST_SUITE(bqz_view)

// Spec "Tests", round trips: the view of a written frame equals `bq::bqd.view` of the raw bytes.
BOOST_AUTO_TEST_CASE(written_documents_view_as_their_raw_bytes) {
    for (auto const& shape : bq::test::bqd_shapes::all<bq::doc>()) {
        if (shape.name.contains("16MiB") || shape.name.contains("64MiB") ||
            shape.name.contains("8x1MiB") || shape.name.contains("tree-")) {
            continue;
        }
        auto const tree = shape.build();
        auto const raw = raw_of(tree);
        auto const expected = bq::bqd.view(std::as_bytes(std::span(raw)));
        BOOST_TEST_REQUIRE(expected.has_value());
        for (std::size_t const block_size : {64 * KiB, 1 * MiB}) {
            BOOST_TEST_CONTEXT(shape.name << ", block size " << block_size) {
                auto const frame = bqz_of(tree, {.block_size = block_size});
                auto const view = ::view(frame);
                BOOST_TEST_REQUIRE(view.has_value());
                BOOST_TEST((bq::doc(*view) == bq::doc(*expected)));
                BOOST_TEST((bq::doc(*view) == tree));
            }
        }
    }
}

// Spec "Tests", CLI fixtures: frames with and without content sizes, checksums, linked blocks,
// joined and skippable frames.
BOOST_AUTO_TEST_CASE(frames_of_the_lz4_cli_view) {
    auto const small = small_document();
    for (auto const fixture :
         {default_flags, content_size, block_checksums, no_frame_crc, joined, skippable_in_front}) {
        BOOST_TEST_CONTEXT(fixture.substr(0, 20)) {
            auto const result = view(bytes(fixture));
            BOOST_TEST_REQUIRE(result.has_value());
            BOOST_TEST((bq::doc(*result) == small));
        }
    }
    auto const big = big_document();
    for (auto const fixture : {linked, independent_64k}) {
        auto const result = view(bytes(fixture));
        BOOST_TEST_REQUIRE(result.has_value());
        BOOST_TEST((bq::doc(*result) == big));
    }
}

BOOST_AUTO_TEST_CASE(an_empty_raw_stream_is_an_empty_view) {
    for (auto const& frame : {bqz_of(bq::doc()), bq::test::bqz::skippable("only"),
                              stored_frame("", {1}, {.content_size = false})}) {
        auto const result = view(frame);
        BOOST_TEST_REQUIRE(result.has_value());
        BOOST_TEST(result->bytes().empty());
        BOOST_TEST((bq::doc(*result) == bq::doc()));
    }
}

// Spec "Tests", block crossings: every bqd part across block boundaries views as plain bqd.
BOOST_AUTO_TEST_CASE(every_part_views_across_block_boundaries) {
    check_splits_view_as_bqd(sample);
    check_splits_view_as_bqd(raw_of(small_document()));
    check_splits_view_as_bqd(raw_of(small_document(), {.max_alignment = 1}));
    check_splits_view_as_bqd(raw_of(bq::test::bqd_shapes::blobs<bq::doc>(2, 300)));
    auto const big = raw_of(big_document());
    check_splits_view_as_bqd(big, {}, false);
    auto const input =
        stored_frame(std::string_view(big).substr(0, 1000), {10, 990}, {.bd = 0x70}) +
        bq::test::bqz::skippable("xyz", 15) +
        stored_frame(std::string_view(big).substr(1000), {5, 64 * KiB},
                     {.bd = 0x40, .content_size = false});
    check_views_as_bqd(input, big);
}

// Spec "Tests", differential errors: bqd's error inputs in a frame fail as `bq::bqd.view` does.
BOOST_AUTO_TEST_CASE(bqd_errors_in_a_frame_fail_as_plain_bqd) {
    for (auto const hex : bqd_error_inputs) {
        BOOST_TEST_CONTEXT("input " << hex) {
            check_splits_view_as_bqd(bytes(hex));
        }
    }
    check_splits_view_as_bqd(sample, {.max_depth = 1});
    check_splits_view_as_bqd(sample, {.max_entries = 5});
    check_splits_view_as_bqd(bq::test::bqd("{{{}}}"), {.max_depth = 2});
    check_splits_view_as_bqd(bq::test::bqd("^<03>a<0a>b<0a>c"), {.max_entries = 3});
    for (std::size_t size = 0; size < sample.size(); ++size) {
        check_splits_view_as_bqd(std::string_view(sample).substr(0, size), {}, false);
    }
    auto const frame = bqz_of(small_document());
    check_views_as_bqd(frame + frame, raw_of(small_document()) + raw_of(small_document()));
}

// Spec "View": the same inputs as `bq::bqd.view`. Owned inputs are released when the call
// returns; the view holds its own raw bytes.
BOOST_AUTO_TEST_CASE(owned_and_borrowed_inputs_view) {
    auto const small = small_document();
    auto const frame = bqz_of(small);
    auto const check = [&](auto&& input) {
        auto const result = bq::bqz.view(std::forward<decltype(input)>(input));
        BOOST_TEST_REQUIRE(result.has_value());
        BOOST_TEST((bq::doc(*result) == small));
    };
    {
        std::string copy = frame;
        auto const result = bq::bqz.view(std::string_view(copy));
        copy.assign(copy.size(), '\0');
        copy.shrink_to_fit();
        BOOST_TEST_REQUIRE(result.has_value());
        BOOST_TEST((bq::doc(*result) == small));
    }
    check(std::span(frame));
    check(std::as_bytes(std::span(frame)));
    check(std::string_view(frame));

    std::string text = frame;
    check(std::move(text));
    BOOST_TEST(text.empty());
    auto const frame_bytes = std::as_bytes(std::span(frame));
    std::vector<std::byte> vector(frame_bytes.begin(), frame_bytes.end());
    check(std::move(vector));
    BOOST_TEST(vector.empty());
    bq::flexarray<std::byte> array;
    array.assign_range(frame_bytes);
    check(std::move(array));
    BOOST_TEST(array.empty());
    bq::test::scratch_directory const directory;
    bq::mapped_file file(directory.write("small.bqz", frame));
    check(std::move(file));
    BOOST_TEST(file.empty());
}

// Spec "Errors": the frame errors of `read`, also where a block decodes past the content size.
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
    check_failure(with_byte(frame, 5, 0xC0), errc::bad_frame, 5);
    check_failure(with_byte(frame, 14, frame[14] ^ 1), errc::bad_frame, 14);
    check_failure(frame + "garbage!", errc::bad_frame, frame.size());
    check_failure(frame + bytes("01 ff 7b"), errc::truncated_frame, frame.size());
    check_failure(bytes("02 21 4c 18 00 00 00 00"), errc::unsupported_frame, 0);
    check_failure(frame_builder({.dictionary_id = 7}).stored(raw).build(), errc::unsupported_frame,
                  4);
    check_failure(frame_builder().compressed(bytes("ff ff ff"), raw).build(), errc::bad_block, 15);

    auto const checked =
        frame_builder({.block_checksums = true, .content_checksum = true}).stored(raw).build();
    BOOST_TEST(view(checked).has_value());
    check_failure(with_byte(checked, 21, checked[21] ^ 1), errc::checksum_mismatch, 21);
    check_failure(with_byte(checked, 29, checked[29] ^ 1), errc::checksum_mismatch, 29);
    for (std::size_t size = 0; size < checked.size(); ++size) {
        BOOST_TEST_CONTEXT("truncated to " << size) {
            auto const result = view(checked.substr(0, size));
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST((result.error().code == errc::truncated_frame));
        }
    }

    check_failure(frame_builder().stored(raw).build(1), errc::size_mismatch, 15);
    check_failure(frame_builder().stored(raw).build(3), errc::size_mismatch, 21);
    auto const text = std::string(1000, 'x');
    auto const compressed = frame_builder().compressed(bq::test::bqz::compress(text), text);
    check_failure(compressed.build(999), errc::size_mismatch, 15);
    check_failure(compressed.build(1), errc::size_mismatch, 15);
    check_failure(compressed.build(1001), errc::size_mismatch, compressed.build().size() - 4);
    // A content size far beyond what the input can decode to.
    check_failure(frame_builder().stored(raw).build(std::uint64_t{1} << 40), errc::size_mismatch,
                  21, {.max_size = 0});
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

// The content checksum is checked before the view is built: a bqd error in a frame with a bad
// content checksum fails with the checksum.
BOOST_AUTO_TEST_CASE(the_content_checksum_is_checked_before_the_view_is_built) {
    auto checked = frame_builder({.content_checksum = true}).stored(bytes("7d")).build();
    checked.back() = static_cast<char>(checked.back() ^ 1);
    check_failure(checked, errc::checksum_mismatch, checked.size() - 4);
}

// Spec "Limits", `max_size`: the pre-check, then the decoded bytes.
BOOST_AUTO_TEST_CASE(max_size_bounds_the_raw_bytes) {
    auto const raw = bytes("7e 61 62 63 64 65 66"); // 7 bytes
    check_failure(stored_frame(raw, {64 * KiB}), errc::size_limit, 0, {.max_size = 6});
    BOOST_TEST(view(stored_frame(raw, {64 * KiB}), {.max_size = 7}).has_value());
    auto const joined_frames =
        stored_frame(raw.substr(0, 2), {64 * KiB}) + stored_frame(raw.substr(2), {64 * KiB});
    check_failure(joined_frames, errc::size_limit, 2, {.max_size = 6});
    auto const unsized = stored_frame(raw, {1}, {.content_size = false});
    check_failure(unsized, errc::size_limit, 4, {.max_size = 4});
    BOOST_TEST(view(unsized, {.max_size = 7}).has_value());
    auto const text = "~" + std::string(999, 'x');
    auto const compressed = frame_builder({.content_size = false})
                                .compressed(bq::test::bqz::compress(text), text)
                                .build();
    check_failure(compressed, errc::size_limit, 999, {.max_size = 999});
    BOOST_TEST(view(compressed, {.max_size = 1000}).has_value());
    BOOST_TEST(view(compressed, {.max_size = 0}).has_value());
    check_failure(frame_builder().stored(raw).build(std::uint64_t{1} << 40), errc::size_limit, 0);
}

// Spec "View", fallback: a failure in the parallel decode gives the serial decode's error.
BOOST_AUTO_TEST_CASE(errors_in_parallel_blocks_fail_as_in_the_serial_decode) {
    auto const raw = raw_of(five_block_document());
    for (bool const content_checksum : {false, true}) {
        auto const checked = stored_frame(
            raw, {64 * KiB}, {.block_checksums = true, .content_checksum = content_checksum});
        BOOST_TEST_REQUIRE(view(checked).has_value());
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
    check_failure(builder.build(raw.size() - 1), errc::size_mismatch, 15 + 4 * (4 + 64 * KiB));
    check_failure(builder.build(raw.size() + 1), errc::size_mismatch, builder.build().size() - 4);
    check_failure(builder.build(3 * 64 * KiB), errc::size_mismatch, 15 + 3 * (4 + 64 * KiB));
    auto const four_blocks =
        frame_builder().split(std::string_view(raw).substr(0, 4 * 64 * KiB), {64 * KiB});
    check_failure(four_blocks.build(5 * 64 * KiB), errc::size_mismatch,
                  four_blocks.build().size() - 4);

    frame_builder compressed;
    for (std::size_t at = 0; at < raw.size(); at += 64 * KiB) {
        auto const part = std::string_view(raw).substr(at, 64 * KiB);
        compressed.compressed(bq::test::bqz::compress(part), part);
    }
    BOOST_TEST_REQUIRE(view(compressed.build()).has_value());
    check_failure(compressed.build(raw.size() + 1), errc::size_mismatch,
                  compressed.build().size() - 4);

    auto const written = bqz_of(five_block_document(), {.block_size = 64 * KiB});
    for (std::size_t at = 20; at < written.size(); at += 9973) {
        BOOST_TEST_CONTEXT("byte " << at) {
            auto changed = written;
            changed[at] = static_cast<char>(changed[at] ^ 0x5a);
            static_cast<void>(view(changed));
        }
    }
}

// Spec "View", fallback: a non-last block shorter than the block maximum puts the raw positions
// out of place; the serial decode views the valid frame.
BOOST_AUTO_TEST_CASE(a_short_non_last_block_views_through_the_serial_fallback) {
    auto const raw = raw_of(five_block_document());
    BOOST_TEST_REQUIRE(raw.size() > 3 * 64 * KiB);
    for (std::size_t const first : {std::size_t{1}, std::size_t{50000}, 64 * KiB - 1}) {
        BOOST_TEST_CONTEXT("first block " << first) {
            auto const frame = stored_frame(raw, {first, 64 * KiB},
                                            {.block_checksums = true, .content_checksum = true});
            for (auto const& load : parallel_loads) {
                BOOST_TEST_CONTEXT(load.name) {
                    auto const result =
                        view_with(std::as_bytes(std::span(frame)), {}, 4, load.executor());
                    BOOST_TEST_REQUIRE(result.has_value());
                    BOOST_TEST(std::ranges::equal(result->bytes(), std::as_bytes(std::span(raw))));
                }
            }
        }
    }
    // A short first block of 50000 bytes keeps the count at 5 blocks, as for full blocks.
    frame_builder compressed;
    for (std::size_t at = 0; at < raw.size();) {
        auto const size = at == 0 ? std::size_t{50000} : 64 * KiB;
        auto const part = std::string_view(raw).substr(at, size);
        compressed.compressed(bq::test::bqz::compress(part), part);
        at += part.size();
    }
    auto const result = view(compressed.build());
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(std::ranges::equal(result->bytes(), std::as_bytes(std::span(raw))));
}

// Spec "Threads": `min(threads', blocks)` threads, the caller included; serial without an
// Executor read for one thread, one block, linked blocks or a missing content size.
BOOST_AUTO_TEST_CASE(the_thread_count_follows_threads_and_blocks) {
    auto const raw = raw_of(five_block_document());
    auto const blocks = (raw.size() + 64 * KiB - 1) / (64 * KiB);
    BOOST_TEST_REQUIRE(blocks == 5);
    auto const frame = bqz_of(five_block_document(), {.block_size = 64 * KiB});
    auto const helpers_for = [&](std::string const& input, std::size_t threads,
                                 std::size_t concurrency = 8) {
        counting_executor counter(concurrency);
        auto const result = view_with(std::as_bytes(std::span(input)), {}, threads, &counter);
        BOOST_TEST_REQUIRE(result.has_value());
        BOOST_TEST(std::ranges::equal(result->bytes(), std::as_bytes(std::span(raw))));
        BOOST_TEST(counter.submits == (counter.helpers > 0 ? 1u : 0u));
        return counter.helpers;
    };
    BOOST_TEST(helpers_for(frame, 1) == 0);
    BOOST_TEST(helpers_for(frame, 2) == 1);
    BOOST_TEST(helpers_for(frame, 3) == 2);
    BOOST_TEST(helpers_for(frame, 1000) == blocks - 1);
    BOOST_TEST(helpers_for(frame, 0, 3) == 2);
    BOOST_TEST(helpers_for(frame, 0, 1) == 0);
    BOOST_TEST(helpers_for(bqz_of(five_block_document(), {.block_size = 4 * MiB}), 4) == 0);
    BOOST_TEST(helpers_for(stored_frame(raw, {64 * KiB}, {.content_size = false}), 4) == 0);
    BOOST_TEST(helpers_for(stored_frame(raw, {64 * KiB}, {.linked = true}), 4) == 0);
}

// Spec "Internal protocol": a nested bqz `view` inside a job on a one-thread pool does not
// deadlock; the caller decodes the blocks its helper never takes.
BOOST_AUTO_TEST_CASE(a_view_nested_in_a_job_on_a_one_thread_pool_finishes) {
    auto const raw = raw_of(five_block_document());
    auto const frame = bqz_of(five_block_document(), {.block_size = 64 * KiB});
    bq::thread_pool pool(1);
    std::promise<bool> done;
    auto finished = done.get_future();
    pool.submit(1, [&] {
        auto const result = view_with(std::as_bytes(std::span(frame)), {}, 4, &pool);
        done.set_value(result.has_value() &&
                       std::ranges::equal(result->bytes(), std::as_bytes(std::span(raw))));
    });
    BOOST_TEST_REQUIRE((finished.wait_for(std::chrono::minutes(2)) == std::future_status::ready));
    BOOST_TEST(finished.get());
}

BOOST_AUTO_TEST_SUITE_END()
