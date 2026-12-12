#include <bq/doc.hpp>
#include <bq/doc_view.hpp>
#include <bq/executor.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/bqz.hpp>
#include <bq/format/bqz/detail/lz4.hpp>
#include <bq/make_tree.hpp>

#include "bqd_support.hpp"
#include "binary_support.hpp"
#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <future>
#include <iterator>
#include <ranges>
#include <span>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <string_view>
#include <vector>

namespace {

using bq::test::KiB;
using bq::test::MiB;

using write_options = bq::format::bqz::write_options;

template <class Tree>
std::string written(Tree const& tree, write_options const& options = {}) {
    std::vector<std::byte> out;
    auto const result = bq::bqz.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel), options);
    BOOST_TEST_REQUIRE(result.has_value());
    return {reinterpret_cast<char const*>(out.data()), out.size()};
}

template <class Tree>
std::string raw_bqd(Tree const& tree, bq::format::bqd::write_options const& options = {}) {
    std::vector<std::byte> out;
    auto const result = bq::bqd.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel), options);
    BOOST_TEST_REQUIRE(result.has_value());
    return {reinterpret_cast<char const*>(out.data()), out.size()};
}

std::uint32_t load_u32(std::string_view bytes, std::size_t at) {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        value |= std::uint32_t{static_cast<unsigned char>(bytes[at + i])} << (8 * i);
    }
    return value;
}

std::uint64_t load_u64(std::string_view bytes, std::size_t at) {
    return load_u32(bytes, at) | std::uint64_t{load_u32(bytes, at + 4)} << 32;
}

struct block {
    bool stored;
    std::string data;
};

// Splits a frame that bqz writes (FLG 0x68, 19-byte header) into its blocks.
std::vector<block> blocks_of(std::string_view frame) {
    std::vector<block> blocks;
    std::size_t at = 15;
    for (;;) {
        BOOST_TEST_REQUIRE(at + 4 <= frame.size());
        auto const header = load_u32(frame, at);
        at += 4;
        if (header == 0) {
            break;
        }
        auto const size = header & 0x7FFF'FFFFu;
        BOOST_TEST_REQUIRE(at + size <= frame.size());
        blocks.push_back({(header >> 31) != 0, std::string(frame.substr(at, size))});
        at += size;
    }
    BOOST_TEST(at == frame.size());
    return blocks;
}

std::string decoded(std::string_view frame) {
    BOOST_TEST_REQUIRE(frame.size() >= 19);
    auto const block_maximum = std::size_t{1} << (8 + 2 * (static_cast<unsigned char>(frame[5]) >> 4));
    std::string raw;
    for (auto const& [stored, data] : blocks_of(frame)) {
        if (stored) {
            raw += data;
            continue;
        }
        std::string out(block_maximum, '\0');
        auto const size = bq::format::bqz::detail::decode_block(
            std::as_bytes(std::span(data)), reinterpret_cast<std::byte*>(out.data()), out.size());
        BOOST_TEST_REQUIRE(size >= 0);
        raw.append(out.data(), static_cast<std::size_t>(size));
    }
    BOOST_TEST(load_u64(frame, 6) == raw.size());
    return raw;
}

std::uint32_t xxh32(std::string_view bytes) {
    return bq::format::bqz::detail::xxh32(std::as_bytes(std::span(bytes)));
}

// 2097225 raw bytes: "barraquito " repeated in one Payload.
bq::doc repeated_text() {
    std::string text;
    while (text.size() < 2 * MiB) {
        text += "barraquito ";
    }
    return bq::make_tree<bq::doc>({{"data", std::string_view(text)}});
}

bq::doc small_document() {
    return bq::make_tree<bq::doc>({
        {"name", "barraquito"},
        {"version", "1.4.2"},
        {"server", {{"host", "localhost"}, {"port", "8080"}}},
    });
}

constexpr std::size_t block_sizes[] = {64 * KiB, 256 * KiB, 1 * MiB, 4 * MiB};

// About 300 KB of raw bytes: 5 blocks of 64 KiB.
bq::doc five_block_document() {
    std::string text;
    for (int i = 0; text.size() < 300000; ++i) {
        text += "line " + std::to_string(i % 1000) + " of the text\n";
    }
    return bq::make_tree<bq::doc>({{"text", std::string_view(text)}});
}

template <class Tree>
std::string written_with(Tree const& tree, write_options options, std::size_t threads,
                         bq::executor* executor) {
    bq::scoped_executor const scope(executor);
    options.threads = threads;
    return written(tree, options);
}

bq::executor& one_thread_pool() {
    static bq::thread_pool pool(1);
    return pool;
}

bq::executor& four_thread_pool() {
    static bq::thread_pool pool(4);
    return pool;
}

// Parallel write: a null Executor (own threads), a `thread_pool(1)` and a `thread_pool(4)`.
struct parallel_store {
    char const* name;
    bq::executor* (*executor)();
};

constexpr parallel_store parallel_stores[] = {
    {"null", [] { return static_cast<bq::executor*>(nullptr); }},
    {"thread_pool(1)", [] { return &one_thread_pool(); }},
    {"thread_pool(4)", [] { return &four_thread_pool(); }},
};

// Throws once more than `capacity` bytes arrive.
class throwing_streambuf : public std::streambuf {
public:
    explicit throwing_streambuf(std::size_t capacity) : capacity_(capacity) {}

protected:
    std::streamsize xsputn(char const*, std::streamsize count) override {
        if (static_cast<std::size_t>(count) > capacity_ - taken_) {
            throw std::runtime_error("output failed");
        }
        taken_ += static_cast<std::size_t>(count);
        return count;
    }

    int_type overflow(int_type c) override {
        char const character = traits_type::to_char_type(c);
        xsputn(&character, 1);
        return c;
    }

private:
    std::size_t capacity_;
    std::size_t taken_ = 0;
};

// Counts `submit` calls; runs no work, so the caller compresses every block.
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

} // namespace

BOOST_AUTO_TEST_SUITE(bqz_write)

// `lz4 -1 --content-size --no-frame-crc -BI -B<4..7>` (lz4 1.11.1) of the raw bqd of
// `repeated_text()`: the first 15 bytes, and the size and XXH32 of the whole frame.
BOOST_AUTO_TEST_CASE(a_frame_has_the_header_and_bytes_lz4_writes_for_each_block_size) {
    struct expected {
        std::string_view header;
        std::size_t size;
        std::uint32_t hash;
    };
    static constexpr expected frames[] = {
        {"04 22 4d 18 68 40 49 00 20 00 00 00 00 00 90", 9053, 0x3937977b},
        {"04 22 4d 18 68 50 49 00 20 00 00 00 00 00 cc", 8477, 0x40e6f949},
        {"04 22 4d 18 68 60 49 00 20 00 00 00 00 00 aa", 8333, 0xf2473373},
        {"04 22 4d 18 68 70 49 00 20 00 00 00 00 00 e5", 8285, 0xa1091bcd},
    };
    auto const tree = repeated_text();
    for (std::size_t i = 0; i < std::size(frames); ++i) {
        BOOST_TEST_CONTEXT("block size " << block_sizes[i]) {
            auto const frame = written(tree, {.block_size = block_sizes[i]});
            BOOST_TEST(frame.substr(0, 15) == bq::test::binary::bytes(frames[i].header));
            BOOST_TEST(frame.size() == frames[i].size);
            BOOST_TEST(xxh32(frame) == frames[i].hash);
        }
    }
}

BOOST_AUTO_TEST_CASE(the_default_options_are_those_of_the_spec) {
    bq::format::bqz::read_options const read;
    BOOST_TEST(read.max_depth == 64u);
    BOOST_TEST(read.max_entries == 4194304u);
    if constexpr (sizeof(std::size_t) > 4) {
        BOOST_TEST(read.max_size == std::size_t{4} * 1024 * 1024 * 1024);
    }
    BOOST_TEST(read.threads == 1u);
    write_options const write;
    BOOST_TEST(write.max_alignment == 64u);
    BOOST_TEST(write.max_run == 16u);
    BOOST_TEST(write.acceleration == 1u);
    BOOST_TEST(write.block_size == 1 * MiB);
    BOOST_TEST(write.threads == 1u);
    BOOST_TEST(!write.content_checksum);
}

BOOST_AUTO_TEST_CASE(the_default_block_size_is_1_MiB) {
    auto const frame = written(bq::doc{});
    BOOST_TEST(static_cast<unsigned char>(frame[5]) == 0x60);
}

// The header checksums come from XXH32 in lz4's xxhash.c over `68 <BD> 00 x 8`.
BOOST_AUTO_TEST_CASE(the_empty_document_is_a_frame_of_19_bytes_without_blocks) {
    static constexpr std::string_view frames[] = {
        "04 22 4d 18 68 40 00 00 00 00 00 00 00 00 05 00 00 00 00",
        "04 22 4d 18 68 50 00 00 00 00 00 00 00 00 ee 00 00 00 00",
        "04 22 4d 18 68 60 00 00 00 00 00 00 00 00 eb 00 00 00 00",
        "04 22 4d 18 68 70 00 00 00 00 00 00 00 00 12 00 00 00 00",
    };
    for (std::size_t i = 0; i < std::size(frames); ++i) {
        BOOST_TEST_CONTEXT("block size " << block_sizes[i]) {
            BOOST_TEST(written(bq::doc{}, {.block_size = block_sizes[i]}) ==
                       bq::test::binary::bytes(frames[i]));
        }
    }
}

// FLG 0x6c sets the content checksum bit; the header checksums and the XXH32 of no content
// (0x02cc5d05) come from a separate XXH32 of the frame format's definition.
BOOST_AUTO_TEST_CASE(content_checksum_puts_the_xxh32_of_no_content_after_the_end_mark) {
    static constexpr std::string_view frames[] = {
        "04 22 4d 18 6c 40 00 00 00 00 00 00 00 00 09 00 00 00 00 05 5d cc 02",
        "04 22 4d 18 6c 50 00 00 00 00 00 00 00 00 23 00 00 00 00 05 5d cc 02",
        "04 22 4d 18 6c 60 00 00 00 00 00 00 00 00 90 00 00 00 00 05 5d cc 02",
        "04 22 4d 18 6c 70 00 00 00 00 00 00 00 00 03 00 00 00 00 05 5d cc 02",
    };
    for (std::size_t i = 0; i < std::size(frames); ++i) {
        BOOST_TEST_CONTEXT("block size " << block_sizes[i]) {
            BOOST_TEST(written(bq::doc{}, {.block_size = block_sizes[i], .content_checksum = true}) ==
                       bq::test::binary::bytes(frames[i]));
        }
    }
}

// With threads 2 and 8, the checksum covers the content in order, so the bytes are the serial ones.
BOOST_AUTO_TEST_CASE(content_checksum_follows_the_end_mark_and_reads_back_serial_and_parallel) {
    auto const tree = five_block_document();
    write_options const options{.block_size = 64 * KiB, .content_checksum = true};
    auto const frame = written(tree, options);
    BOOST_TEST(static_cast<unsigned char>(frame[4]) == 0x6c);
    BOOST_TEST(load_u32(frame, frame.size() - 8) == 0u);
    BOOST_TEST(load_u32(frame, frame.size() - 4) == xxh32(raw_bqd(tree)));
    auto const read = bq::bqz.read<bq::doc>(std::as_bytes(std::span(frame)));
    BOOST_TEST_REQUIRE(read.has_value());
    BOOST_TEST((*read == tree));
    for (std::size_t const threads : {2, 8}) {
        for (auto const& store : parallel_stores) {
            BOOST_TEST_CONTEXT("threads " << threads << ", " << store.name) {
                BOOST_TEST((written_with(tree, options, threads, store.executor()) == frame));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(a_changed_content_byte_fails_the_content_checksum) {
    auto const tree = bq::test::bqd_shapes::blobs<bq::doc>(1, 200 * KiB);
    auto frame = written(tree, {.block_size = 64 * KiB, .content_checksum = true});
    BOOST_TEST_REQUIRE(blocks_of(frame.substr(0, frame.size() - 4)).front().stored);
    frame[15 + 4 + 100] = static_cast<char>(frame[15 + 4 + 100] ^ 1);
    auto const read = bq::bqz.read<bq::doc>(std::as_bytes(std::span(frame)));
    BOOST_TEST_REQUIRE(!read.has_value());
    BOOST_TEST((read.error().code == bq::format::bqz::read_errc::checksum_mismatch));
    BOOST_TEST(read.error().offset == frame.size() - 4);
}

// `lz4 -1 --content-size --no-frame-crc -B4` (lz4 1.11.1) of the 64 raw bytes.
BOOST_AUTO_TEST_CASE(a_block_that_does_not_compress_is_stored) {
    BOOST_TEST(written(small_document(), {.block_size = 64 * KiB}) ==
               bq::test::binary::bytes("04 22 4d 18 68 40 40 00 00 00 00 00 00 00 5c 40"
                                       "00 00 80 5e 03 6e 61 6d 65 7e 62 61 72 72 61 71"
                                       "75 69 74 6f 00 76 65 72 73 69 6f 6e 7e 31 2e 34"
                                       "2e 32 00 73 65 72 76 65 72 5e 02 68 6f 73 74 7e"
                                       "6c 6f 63 61 6c 68 6f 73 74 00 70 6f 72 74 7e 38"
                                       "30 38 30 00 00 00 00"));
}

BOOST_AUTO_TEST_CASE(random_payloads_are_stored_in_blocks_of_the_block_maximum) {
    auto const tree = bq::test::bqd_shapes::blobs<bq::doc>(1, 200 * KiB);
    auto const raw = raw_bqd(tree);
    auto const blocks = blocks_of(written(tree, {.block_size = 64 * KiB}));
    BOOST_TEST_REQUIRE(blocks.size() == 4u);
    std::string joined;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        BOOST_TEST(blocks[i].stored);
        BOOST_TEST(blocks[i].data.size() == (i < 3 ? 64 * KiB : raw.size() - 3 * 64 * KiB));
        joined += blocks[i].data;
    }
    BOOST_TEST((joined == raw));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_decoded_frame_is_what_bqd_writes, Tree, bq::test::documents) {
    auto shapes = bq::test::bqd_shapes::all<Tree>();
    std::erase_if(shapes, [](auto const& shape) { return shape.name.starts_with("blob-") &&
                                                         shape.name.ends_with("MiB") &&
                                                         shape.name != "blob-1MiB"; });
    for (auto const& shape : shapes) {
        auto const tree = shape.build();
        for (std::size_t const alignment : {1, 64}) {
            for (std::size_t const block_size : {64 * KiB, 1 * MiB}) {
                BOOST_TEST_CONTEXT(shape.name << ", max_alignment " << alignment << ", block size "
                                              << block_size) {
                    auto const frame =
                        written(tree, {.max_alignment = alignment, .block_size = block_size});
                    BOOST_TEST((decoded(frame) ==
                                raw_bqd(tree, {.max_alignment = alignment, .max_run = 16})));
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(max_run_reaches_the_bqd_writer) {
    bq::doc tree;
    for (int i = 0; i < 40; ++i) {
        tree.children().emplace_back("", bq::doc{});
    }
    for (std::size_t const run : {1, 16}) {
        BOOST_TEST_CONTEXT("max_run " << run) {
            BOOST_TEST((decoded(written(tree, {.max_run = run})) ==
                        raw_bqd(tree, {.max_run = run})));
        }
    }
}

BOOST_AUTO_TEST_CASE(a_doc_view_is_written_as_its_document) {
    auto const tree = small_document();
    auto const raw = raw_bqd(tree);
    auto const view = bq::bqd.view(std::span(raw));
    BOOST_TEST_REQUIRE(view.has_value());
    BOOST_TEST(written(*view) == written(tree));
}

BOOST_AUTO_TEST_CASE(acceleration_changes_the_compressed_bytes_but_not_the_raw_bytes) {
    auto const tree = bq::test::bqd_shapes::records<bq::doc>(4096);
    auto const fast = written(tree, {.acceleration = 65537});
    auto const level_1 = written(tree, {.acceleration = 1});
    BOOST_TEST(fast != level_1);
    BOOST_TEST((decoded(fast) == raw_bqd(tree)));
}

BOOST_AUTO_TEST_CASE(invalid_options_fail_with_invalid_option_before_any_byte) {
    write_options const invalid[] = {
        {.acceleration = 0},  {.acceleration = 65538}, {.block_size = 0},
        {.block_size = 131072}, {.block_size = 8 * MiB}, {.max_alignment = 3},
        {.max_alignment = 8192},
    };
    auto const tree = small_document();
    for (auto const& options : invalid) {
        BOOST_TEST_CONTEXT("acceleration " << options.acceleration << ", block size "
                                           << options.block_size << ", max_alignment "
                                           << options.max_alignment) {
            std::vector<std::byte> out;
            auto const result = bq::bqz.write(
                tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel),
                options);
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST((result.error().code == bq::format::bqz::write_errc::invalid_option));
            BOOST_TEST(bq::test::matches_only(result.error().code, bq::format::errc::invalid_value));
            BOOST_TEST(result.error().offset == 0u);
            BOOST_TEST(out.empty());

            bq::test::limited_streambuf buffer;
            auto const to_stream = bq::bqz.write(tree, buffer, options);
            BOOST_TEST_REQUIRE(!to_stream.has_value());
            BOOST_TEST((to_stream.error().code == bq::format::bqz::write_errc::invalid_option));
            BOOST_TEST(buffer.text().empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(the_largest_acceleration_is_valid) {
    BOOST_TEST((decoded(written(small_document(), {.acceleration = 65537})) ==
                raw_bqd(small_document())));
}

BOOST_AUTO_TEST_CASE(a_full_output_fails_with_sink_full_at_the_compressed_bytes_written) {
    auto const tree = bq::test::bqd_shapes::blobs<bq::doc>(3, 50 * KiB);
    auto const full = written(tree, {.block_size = 64 * KiB});
    for (std::size_t const size : {std::size_t{0}, std::size_t{10}, std::size_t{19},
                                   std::size_t{64 * KiB}, full.size() - 4, full.size() - 1}) {
        BOOST_TEST_CONTEXT("output size " << size) {
            std::vector<char> out(size);
            auto const result = bq::bqz.write(tree, std::span(out), {.block_size = 64 * KiB});
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST((result.error().code == bq::format::bqz::write_errc::sink_full));
            BOOST_TEST(bq::test::matches_only(result.error().code, bq::format::errc::sink_full));
            BOOST_TEST(result.error().offset == size);
            BOOST_TEST((std::string_view(out.data(), size) == std::string_view(full).substr(0, size)));

            bq::test::limited_streambuf buffer(size);
            std::ostream stream(&buffer);
            auto const to_stream = bq::bqz.write(tree, stream, {.block_size = 64 * KiB});
            BOOST_TEST_REQUIRE(!to_stream.has_value());
            BOOST_TEST((to_stream.error().code == bq::format::bqz::write_errc::sink_full));
            BOOST_TEST(to_stream.error().offset == size);
            BOOST_TEST((buffer.text() == std::string_view(full).substr(0, size)));
        }
    }
}

BOOST_AUTO_TEST_CASE(stream_and_range_writes_give_the_same_bytes) {
    auto const tree = bq::test::bqd_shapes::blobs<bq::doc>(3, 300 * KiB);
    auto const frame = written(tree);
    std::ostringstream stream;
    BOOST_TEST_REQUIRE(bq::bqz.write(tree, stream).has_value());
    BOOST_TEST((stream.str() == frame));
    std::vector<char> out(frame.size());
    std::span<char> const target(out);
    auto const end = bq::bqz.write(tree, target);
    BOOST_TEST_REQUIRE(end.has_value());
    BOOST_TEST((*end == target.end()));
    BOOST_TEST((std::string_view(out.data(), out.size()) == frame));
}

// Parallel write is byte-identical to serial for threads 2, 4 and 8.
BOOST_AUTO_TEST_CASE(parallel_writes_give_the_bytes_of_the_serial_write) {
    auto shapes = bq::test::bqd_shapes::all<bq::doc>();
    std::erase_if(shapes, [](auto const& shape) {
        return shape.name.ends_with("MiB") && shape.name != "blob-1MiB";
    });
    shapes.push_back({"repeated-text", repeated_text});
    shapes.push_back({"five-blocks", five_block_document});
    for (auto const& shape : shapes) {
        auto const tree = shape.build();
        for (std::size_t const block_size : {64 * KiB, 1 * MiB}) {
            write_options const options{.block_size = block_size};
            auto const serial = written(tree, options);
            for (std::size_t const threads : {2, 4, 8}) {
                for (auto const& store : parallel_stores) {
                    BOOST_TEST_CONTEXT(shape.name << ", block size " << block_size << ", threads "
                                                  << threads << ", " << store.name) {
                        BOOST_TEST((written_with(tree, options, threads, store.executor()) ==
                                    serial));
                    }
                }
            }
        }
    }
}

// The parallel path puts the blocks in order, so it stops where the serial path stops.
BOOST_AUTO_TEST_CASE(a_full_output_fails_in_parallel_at_the_offset_of_the_serial_write) {
    auto const tree = repeated_text();
    write_options const options{.block_size = 64 * KiB};
    auto const full = written(tree, options);
    BOOST_TEST_REQUIRE(blocks_of(full).size() > 16u);
    for (std::size_t const size : {std::size_t{0}, std::size_t{19}, std::size_t{30},
                                   full.size() / 2, full.size() - 4, full.size() - 1}) {
        std::vector<char> serial_out(size);
        auto const serial = bq::bqz.write(tree, std::span(serial_out), options);
        BOOST_TEST_REQUIRE(!serial.has_value());
        for (std::size_t const threads : {2, 8}) {
            for (auto const& store : parallel_stores) {
                BOOST_TEST_CONTEXT("output size " << size << ", threads " << threads << ", "
                                                  << store.name) {
                    bq::scoped_executor const scope(store.executor());
                    auto parallel_options = options;
                    parallel_options.threads = threads;
                    std::vector<char> out(size);
                    auto const result = bq::bqz.write(tree, std::span(out), parallel_options);
                    BOOST_TEST_REQUIRE(!result.has_value());
                    BOOST_TEST((result.error().code == bq::format::bqz::write_errc::sink_full));
                    BOOST_TEST(result.error().offset == serial.error().offset);
                    BOOST_TEST((out == serial_out));

                    bq::test::limited_streambuf buffer(size);
                    std::ostream stream(&buffer);
                    auto const to_stream = bq::bqz.write(tree, stream, parallel_options);
                    BOOST_TEST_REQUIRE(!to_stream.has_value());
                    BOOST_TEST(to_stream.error().offset == serial.error().offset);
                    BOOST_TEST((buffer.text() == std::string_view(full).substr(0, size)));
                }
            }
        }
    }
}

// At most one thread per block, the caller included, with the blocks from the content size; serial
// without an Executor read for one thread or one block.
BOOST_AUTO_TEST_CASE(the_thread_count_follows_threads_and_blocks) {
    auto const tree = five_block_document();
    auto const serial = written(tree, {.block_size = 64 * KiB});
    BOOST_TEST_REQUIRE(blocks_of(serial).size() == 5u);
    auto const helpers_for = [&](std::size_t threads, std::size_t concurrency = 8,
                                 std::size_t block_size = 64 * KiB) {
        counting_executor counter(concurrency);
        auto const frame = written_with(tree, {.block_size = block_size}, threads, &counter);
        BOOST_TEST((decoded(frame) == raw_bqd(tree)));
        if (block_size == 64 * KiB) {
            BOOST_TEST((frame == serial));
        }
        BOOST_TEST(counter.submits == (counter.helpers > 0 ? 1u : 0u));
        return counter.helpers;
    };
    BOOST_TEST(helpers_for(1) == 0u);
    BOOST_TEST(helpers_for(2) == 1u);
    BOOST_TEST(helpers_for(3) == 2u);
    BOOST_TEST(helpers_for(1000) == 4u);
    BOOST_TEST(helpers_for(0, 3) == 2u);
    BOOST_TEST(helpers_for(0, 1) == 0u);
    BOOST_TEST(helpers_for(4, 8, 4 * MiB) == 0u);
}

// An exception on the calling thread revokes the helpers and waits for them before it leaves the
// call.
BOOST_AUTO_TEST_CASE(an_exception_of_the_output_leaves_a_parallel_write) {
    auto const tree = bq::test::bqd_shapes::blobs<bq::doc>(1, 1 * MiB);
    for (std::size_t const capacity :
         {std::size_t{0}, std::size_t{100 * KiB}, std::size_t{900 * KiB}}) {
        for (auto const& store : parallel_stores) {
            BOOST_TEST_CONTEXT("capacity " << capacity << ", " << store.name) {
                bq::scoped_executor const scope(store.executor());
                throwing_streambuf buffer(capacity);
                std::ostream stream(&buffer);
                BOOST_CHECK_THROW((void)bq::bqz.write(tree, stream,
                                                      {.block_size = 64 * KiB, .threads = 8}),
                                  std::runtime_error);
            }
        }
    }
}

// A nested bqz `write` inside a job on a one-thread pool does not deadlock; the caller compresses
// the blocks its helper never takes.
BOOST_AUTO_TEST_CASE(a_write_nested_in_a_job_on_a_one_thread_pool_finishes) {
    auto const tree = five_block_document();
    auto const serial = written(tree, {.block_size = 64 * KiB});
    bq::thread_pool pool(1);
    std::promise<std::string> done;
    auto finished = done.get_future();
    pool.submit(1, [&] { done.set_value(written_with(tree, {.block_size = 64 * KiB}, 4, &pool)); });
    BOOST_TEST_REQUIRE((finished.wait_for(std::chrono::minutes(2)) == std::future_status::ready));
    BOOST_TEST((finished.get() == serial));
}

BOOST_AUTO_TEST_SUITE_END()
