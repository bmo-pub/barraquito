#include <bq/format/bqz/detail/lz4.hpp>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace lz4 = bq::format::bqz::detail;

namespace {

std::span<std::byte const> bytes_of(std::string_view text) {
    return std::as_bytes(std::span(text.data(), text.size()));
}

std::vector<std::byte> bytes(std::initializer_list<unsigned> values) {
    std::vector<std::byte> result;
    for (auto value : values)
        result.push_back(static_cast<std::byte>(value));
    return result;
}

std::vector<std::byte> sample_input(std::size_t size) {
    std::vector<std::byte> result(size);
    for (std::size_t i = 0; i < size; ++i)
        result[i] = static_cast<std::byte>((i * 7 + i / 13) % 61);
    return result;
}

std::string_view as_text(std::span<std::byte const> data) {
    return {reinterpret_cast<char const*>(data.data()), data.size()};
}

}  // namespace

BOOST_AUTO_TEST_SUITE(bqz_lz4)

BOOST_AUTO_TEST_CASE(xxh32_matches_known_vectors) {
    // Content checksums written by `printf '%s' TEXT | lz4 -c` (lz4 1.11.1).
    BOOST_TEST(lz4::xxh32(bytes_of("")) == 0x02CC5D05u);
    BOOST_TEST(lz4::xxh32(bytes_of("a")) == 0x550D7456u);
    BOOST_TEST(lz4::xxh32(bytes_of("abc")) == 0x32D153FFu);
    BOOST_TEST(lz4::xxh32(bytes_of("hello hello hello hello")) == 0x0B946BF2u);
}

BOOST_AUTO_TEST_CASE(xxh32_state_matches_the_one_shot_hash_over_pieces) {
    lz4::xxh32_state empty;
    BOOST_TEST(empty.digest() == 0x02CC5D05u);

    lz4::xxh32_state state;
    state.update(bytes_of("hello "));
    state.update(bytes_of(""));
    state.update(bytes_of("hello hello hello"));
    BOOST_TEST(state.digest() == 0x0B946BF2u);
    BOOST_TEST(state.digest() == 0x0B946BF2u);

    auto const input = sample_input(100'000);
    lz4::xxh32_state long_state;
    for (std::size_t at = 0; at < input.size(); at += 333)
        long_state.update(std::span(input).subspan(at, std::min<std::size_t>(333, input.size() - at)));
    BOOST_TEST(long_state.digest() == lz4::xxh32(input));
}

BOOST_AUTO_TEST_CASE(decode_block_decodes_a_block_written_by_the_cli) {
    // The block of `printf '%s' 'hello hello hello hello' | lz4 -c`.
    auto const block = bytes({0x68, 0x68, 0x65, 0x6c, 0x6c, 0x6f, 0x20, 0x06, 0x00, 0x50, 0x68,
                              0x65, 0x6c, 0x6c, 0x6f});
    std::vector<std::byte> out(64);
    auto const size = lz4::decode_block(block, out.data(), out.size());
    BOOST_TEST(size == 23);
    BOOST_TEST(as_text(std::span(out).first(23)) == "hello hello hello hello");
}

BOOST_AUTO_TEST_CASE(compress_then_decode_gives_the_input_back) {
    lz4::compressor compressor;
    for (int acceleration : {1, 8, 65537}) {
        for (std::size_t size : {std::size_t{0}, std::size_t{1}, std::size_t{100},
                                 std::size_t{65536}, std::size_t{300'000}}) {
            BOOST_TEST_CONTEXT("acceleration " << acceleration << ", size " << size) {
                auto const input = sample_input(size);
                std::vector<std::byte> compressed(lz4::compress_bound(size));
                auto const compressed_size =
                    compressor.compress(input, compressed.data(), compressed.size(), acceleration);
                BOOST_TEST(compressed_size > 0u);
                if (acceleration == 1 && size >= 100)
                    BOOST_TEST(compressed_size < size);
                std::vector<std::byte> out(size + 1);
                auto const decoded = lz4::decode_block(std::span(compressed).first(compressed_size),
                                                       out.data(), out.size());
                BOOST_TEST(decoded == static_cast<std::ptrdiff_t>(size));
                BOOST_TEST((std::equal(input.begin(), input.end(), out.begin())));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(compress_returns_0_when_the_output_is_too_small) {
    lz4::compressor compressor;
    auto const input = sample_input(1000);
    std::vector<std::byte> compressed(4);
    BOOST_TEST(compressor.compress(input, compressed.data(), compressed.size(), 1) == 0u);
}

BOOST_AUTO_TEST_CASE(compress_bound_covers_incompressible_input) {
    BOOST_TEST(lz4::compress_bound(0) >= 1u);
    BOOST_TEST(lz4::compress_bound(4u << 20) > (4u << 20));
    BOOST_TEST(lz4::compress_bound(4u << 20) == 4194304u + 4194304u / 255u + 16u);
}

BOOST_AUTO_TEST_CASE(decode_block_fails_with_minus_1) {
    auto const garbage = bytes({0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff});
    std::vector<std::byte> out(64);
    BOOST_TEST(lz4::decode_block(garbage, out.data(), out.size()) == -1);

    auto const block = bytes({0x68, 0x68, 0x65, 0x6c, 0x6c, 0x6f, 0x20, 0x06, 0x00, 0x50, 0x68,
                              0x65, 0x6c, 0x6c, 0x6f});
    BOOST_TEST(lz4::decode_block(block, out.data(), 22) == -1);
    BOOST_TEST(lz4::decode_block(std::span(block).first(10), out.data(), out.size()) == -1);
    BOOST_TEST(lz4::decode_block({}, out.data(), out.size()) == -1);
}

BOOST_AUTO_TEST_CASE(decode_block_linked_reads_matches_in_the_dictionary) {
    // "hello " in the dictionary, then a block that is one match of 6 bytes at offset 6:
    // token 0x02 (no literals, match length 4 + 2), offset 6, then 5 last literals.
    auto const dictionary = bytes_of("hello ");
    auto const block = bytes({0x02, 0x06, 0x00, 0x50, 0x77, 0x6f, 0x72, 0x6c, 0x64});
    std::vector<std::byte> out(64);
    auto const size = lz4::decode_block_linked(block, out.data(), out.size(), dictionary);
    BOOST_TEST(size == 11);
    BOOST_TEST(as_text(std::span(out).first(11)) == "hello world");

    BOOST_TEST(lz4::decode_block_linked(block, out.data(), out.size(), {}) == -1);
}

BOOST_AUTO_TEST_SUITE_END()
