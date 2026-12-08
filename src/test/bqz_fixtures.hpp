#pragma once

#include <bq/doc.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/bqz.hpp>
#include <bq/make_tree.hpp>

#include "binary_support.hpp"
#include "bqd_support.hpp"
#include "bqz_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

// Documents, raw streams and lz4 CLI frames shared by the bqz read and view tests.
namespace bq::test::bqz::fixtures {

using bq::test::bqd;

template <class Tree>
std::string raw_of(Tree const& tree, bq::format::bqd::write_options const& options = {}) {
    std::vector<std::byte> out;
    auto const result = bq::bqd.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel), options);
    BOOST_TEST_REQUIRE(result.has_value());
    return {reinterpret_cast<char const*>(out.data()), out.size()};
}

template <class Tree>
std::string bqz_of(Tree const& tree, bq::format::bqz::write_options const& options = {}) {
    std::vector<std::byte> out;
    auto const result = bq::bqz.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel), options);
    BOOST_TEST_REQUIRE(result.has_value());
    return {reinterpret_cast<char const*>(out.data()), out.size()};
}

// Every lead form, fillers and zero runs longer than a word, numbers of every width, the implicit
// empty Key (the same sample as `bqd_parser.cpp`).
inline std::string const sample = bqd(
    "{"
    "alpha~xyz<0a>"
    "`<05>hello<09>"
    "keyname^<02>x~1<00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00>y"
    "<01><03>key{}"
    "<02><04 00 00 00>wide<04><05 00 00 00>world"
    "eight<07><01 00 00 00 00 00 00 00>z<0a>"
    "sized~abc<11><05><0d><0a>"
    "<03><1a 00 00 00 00 00 00 00>abcdefghijklmnopqrstuvwxyz"
    "<05><20 00 00 00 00 00 00 00>0123456789abcdef0123456789ABCDEF"
    "^<00>"
    "}");

inline bq::doc small_document() {
    return bq::make_tree<bq::doc>({
        {"name", "barraquito"},
        {"version", "1.4.2"},
        {"server", {{"host", "localhost"}, {"port", "8080"}}},
        {"tag", "fast"},
        {"tag", "small"},
    });
}

// The inputs of `bqd_error.cpp`'s syntax, unexpected_end and trailing_data cases.
inline constexpr std::string_view bqd_error_inputs[] = {
    "08", "00 0a 7f", "5e 01 0b", "7b 61 0e 7d", "7b 14", "5e 01 61 1f", "7d", "5e 01 7d",
    "7b 5e 01 61 7d 7d", "7e 61 7d", "61", "01 01 61", "7e 0a", "7b 7d 7d", "7e 61 0a 08",
    "60", "60 03 61 62", "04 01 00 00", "05 ff ff ff ff ff ff ff ff 61", "5e 02 61",
    "5e 03 61 62", "07 00 00 00 00 00 00 00 40", "5e 01 03 05 00 00 00 00 00 00 00 61", "11",
    "13 00 00", "7b 61", "7b 61 7e 62 00 00", "7e", "7e 61 7e 62", "5e 00 0a 7e 62",
    "7b 7d 00 7b 7d", "7b 7d 11 00", "5e 01 61 7e 62 7e 63", "7b 7d 01 00", "5e 01 61 0a 62",
    "7b 7d 62", "7e 61 0a 62", "7b 7d 0a 80",
};

// Made with lz4 1.11.1 (`dep/lz4/programs/lz4 -q`). small.bqd = `bq::bqd.write` of
// `small_document()` (83 bytes, stored by lz4); big.bqd = `bq::bqd.write` of `big_document()`.
// lz4 small.bqd
inline constexpr std::string_view default_flags =
    "04 22 4d 18 64 40 a7 53 00 00 80 5e 05 6e 61 6d 65 7e 62 61 72 72 61 71 75 69 74 6f 00 76 65 72 "
    "73 69 6f 6e 7e 31 2e 34 2e 32 00 73 65 72 76 65 72 5e 02 68 6f 73 74 7e 6c 6f 63 61 6c 68 6f 73 "
    "74 00 70 6f 72 74 7e 38 30 38 30 00 74 61 67 7e 66 61 73 74 00 74 61 67 7e 73 6d 61 6c 6c 00 00 "
    "00 00 2c 4c 34 81";

// lz4 -B4 -BD big.bqd
inline constexpr std::string_view linked =
    "04 22 4d 18 44 40 5e 54 01 00 00 7f 5e 01 74 65 78 74 00 01 00 21 f1 09 04 b0 86 01 00 6c 69 6e "
    "65 20 30 20 6f 66 20 74 68 65 20 74 65 78 74 0a 13 00 1e 31 13 00 1e 32 13 00 1e 33 13 00 1e 34 "
    "13 00 1e 35 13 00 1e 36 13 00 1e 37 13 00 1e 38 13 00 1e 39 13 00 0f be 00 ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff e4 50 65 20 74 65 78 94 "
    "00 00 00 03 af ff 0f 50 ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff 58 50 74 65 78 74 0a 00 00 00 00 c1 d9 ca d7";

// lz4 -B4 big.bqd
inline constexpr std::string_view independent_64k =
    "04 22 4d 18 64 40 a7 53 01 00 00 7f 5e 01 74 65 78 74 00 01 00 21 f0 04 04 b0 86 01 00 6c 69 6e "
    "65 20 30 20 6f 66 20 74 68 65 20 4c 00 11 0a 13 00 1e 31 13 00 1e 32 13 00 1e 33 13 00 1e 34 13 "
    "00 1e 35 13 00 1e 36 13 00 1e 37 13 00 1e 38 13 00 1e 39 13 00 0f be 00 ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff e4 50 65 20 74 65 78 cb 00 "
    "00 00 f3 04 74 0a 6c 69 6e 65 20 36 20 6f 66 20 74 68 65 20 74 65 78 13 00 1e 37 13 00 1e 38 13 "
    "00 1e 39 13 00 1e 30 13 00 1e 31 13 00 1e 32 13 00 1e 33 13 00 1e 34 13 00 1e 35 13 00 0f be 00 "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff "
    "ff ff ff ff ff ff 99 50 74 65 78 74 0a 00 00 00 00 c1 d9 ca d7";

// lz4 --content-size small.bqd
inline constexpr std::string_view content_size =
    "04 22 4d 18 6c 40 53 00 00 00 00 00 00 00 2c 53 00 00 80 5e 05 6e 61 6d 65 7e 62 61 72 72 61 71 "
    "75 69 74 6f 00 76 65 72 73 69 6f 6e 7e 31 2e 34 2e 32 00 73 65 72 76 65 72 5e 02 68 6f 73 74 7e "
    "6c 6f 63 61 6c 68 6f 73 74 00 70 6f 72 74 7e 38 30 38 30 00 74 61 67 7e 66 61 73 74 00 74 61 67 "
    "7e 73 6d 61 6c 6c 00 00 00 00 2c 4c 34 81";

// lz4 -BX small.bqd
inline constexpr std::string_view block_checksums =
    "04 22 4d 18 74 40 bd 53 00 00 80 5e 05 6e 61 6d 65 7e 62 61 72 72 61 71 75 69 74 6f 00 76 65 72 "
    "73 69 6f 6e 7e 31 2e 34 2e 32 00 73 65 72 76 65 72 5e 02 68 6f 73 74 7e 6c 6f 63 61 6c 68 6f 73 "
    "74 00 70 6f 72 74 7e 38 30 38 30 00 74 61 67 7e 66 61 73 74 00 74 61 67 7e 73 6d 61 6c 6c 2c 4c "
    "34 81 00 00 00 00 2c 4c 34 81";

// lz4 --no-frame-crc small.bqd
inline constexpr std::string_view no_frame_crc =
    "04 22 4d 18 60 40 82 53 00 00 80 5e 05 6e 61 6d 65 7e 62 61 72 72 61 71 75 69 74 6f 00 76 65 72 "
    "73 69 6f 6e 7e 31 2e 34 2e 32 00 73 65 72 76 65 72 5e 02 68 6f 73 74 7e 6c 6f 63 61 6c 68 6f 73 "
    "74 00 70 6f 72 74 7e 38 30 38 30 00 74 61 67 7e 66 61 73 74 00 74 61 67 7e 73 6d 61 6c 6c 00 00 "
    "00 00";

// lz4 p1 && lz4 p2 && cat p1.lz4 p2.lz4 (p1 = head -c 40 small.bqd, p2 = tail -c +41 small.bqd)
inline constexpr std::string_view joined =
    "04 22 4d 18 64 40 a7 28 00 00 80 5e 05 6e 61 6d 65 7e 62 61 72 72 61 71 75 69 74 6f 00 76 65 72 "
    "73 69 6f 6e 7e 31 2e 34 2e 32 00 73 65 72 76 65 72 5e 02 00 00 00 00 16 2b 1a 67 04 22 4d 18 64 "
    "40 a7 2b 00 00 80 68 6f 73 74 7e 6c 6f 63 61 6c 68 6f 73 74 00 70 6f 72 74 7e 38 30 38 30 00 74 "
    "61 67 7e 66 61 73 74 00 74 61 67 7e 73 6d 61 6c 6c 00 00 00 00 b5 4a 4d 0f";

// printf '\x50\x2a\x4d\x18\x03\0\0\0abc' | cat - default_flags.lz4
inline constexpr std::string_view skippable_in_front =
    "50 2a 4d 18 03 00 00 00 61 62 63 04 22 4d 18 64 40 a7 53 00 00 80 5e 05 6e 61 6d 65 7e 62 61 72 "
    "72 61 71 75 69 74 6f 00 76 65 72 73 69 6f 6e 7e 31 2e 34 2e 32 00 73 65 72 76 65 72 5e 02 68 6f "
    "73 74 7e 6c 6f 63 61 6c 68 6f 73 74 00 70 6f 72 74 7e 38 30 38 30 00 74 61 67 7e 66 61 73 74 00 "
    "74 61 67 7e 73 6d 61 6c 6c 00 00 00 00 2c 4c 34 81";

inline bq::doc big_document() {
    std::string text;
    for (int i = 0; text.size() < 100000; ++i) {
        text += "line " + std::to_string(i % 10) + " of the text\n";
    }
    return bq::make_tree<bq::doc>({{"text", std::string_view(text)}});
}

// Spec "Errors", `bad_block`: a compressed block that decodes to 1 MiB in a frame of 64 KiB
// blocks, alone and after a frame of 4 MiB blocks that ends 1000 bytes before the end of a long
// Payload. `offset` is its block header.
struct oversized_block_input {
    char const* name;
    std::string frame;
    std::size_t offset;
};

inline std::vector<oversized_block_input> oversized_block_inputs() {
    std::string const first_text(200 * KiB, 'a');
    std::string const second_text(MiB + 200 * KiB, 'b');
    auto const bytes = raw_of(bq::make_tree<bq::doc>(
        {{"a", std::string_view(first_text)}, {"b", std::string_view(second_text)}}));
    auto const raw = std::string_view(bytes);
    auto const frame_from = [&](std::size_t at) {
        auto const block = raw.substr(at, MiB);
        return frame_builder({.bd = 0x40})
            .compressed(compress(block), block)
            .split(raw.substr(at + MiB), {64 * KiB})
            .build();
    };
    auto const split = raw.find(std::string(16, 'b')) - 1000;
    auto const first = stored_frame(raw.substr(0, split), {4 * MiB}, {.bd = 0x70});
    return {{"one frame", frame_from(0), 15},
            {"joined frames", first + frame_from(split), first.size() + 15}};
}

} // namespace bq::test::bqz::fixtures
