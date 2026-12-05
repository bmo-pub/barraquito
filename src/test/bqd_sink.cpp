#include <bq/doc.hpp>
#include <bq/format/bqd.hpp>

#include "bqd_support.hpp"
#include "file_support.hpp"
#include "format_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <ranges>
#include <streambuf>
#include <string>
#include <vector>

namespace {

using bq::test::KiB;
using bq::test::MiB;

constexpr std::size_t buffer_bytes = 64 * KiB;

// Keeps every character and records the size of every `sputn` call.
class counting_streambuf : public std::streambuf {
public:
    std::string const& text() const noexcept { return text_; }
    std::vector<std::size_t> const& calls() const noexcept { return calls_; }

    std::vector<std::size_t> bypass_calls() const {
        std::vector<std::size_t> result;
        for (auto const size : calls_) {
            if (size > buffer_bytes) {
                result.push_back(size);
            }
        }
        return result;
    }

protected:
    std::streamsize xsputn(char const* characters, std::streamsize count) override {
        calls_.push_back(static_cast<std::size_t>(count));
        text_.append(characters, static_cast<std::size_t>(count));
        return count;
    }

    int_type overflow(int_type c) override {
        if (traits_type::eq_int_type(c, traits_type::eof())) {
            return traits_type::not_eof(c);
        }
        char const character = traits_type::to_char_type(c);
        return xsputn(&character, 1) == 1 ? c : traits_type::eof();
    }

private:
    std::string text_;
    std::vector<std::size_t> calls_;
};

bq::doc one_payload(std::size_t size) {
    bq::doc root;
    bq::test::bqd_shapes::add(root, "k", std::string(size, '\x01'));
    return root;
}

std::string container_written(bq::doc const& tree) {
    std::vector<std::byte> out;
    BOOST_TEST_REQUIRE(
        bq::bqd
            .write(tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel))
            .has_value());
    return {reinterpret_cast<char const*>(out.data()), out.size()};
}

} // namespace

BOOST_AUTO_TEST_SUITE(bqd_sink)

BOOST_AUTO_TEST_CASE(a_128_KiB_payload_bypasses_the_buffer_in_one_call) {
    auto const tree = one_payload(128 * KiB);
    counting_streambuf stream;
    BOOST_TEST_REQUIRE(bq::bqd.write(tree, stream).has_value());
    BOOST_TEST(stream.bypass_calls() == std::vector<std::size_t>{128 * KiB});
    BOOST_TEST(stream.text() == container_written(tree));
}

BOOST_AUTO_TEST_CASE(a_payload_one_byte_short_of_128_KiB_goes_through_the_64_KiB_buffer) {
    auto const tree = one_payload(128 * KiB - 1);
    counting_streambuf stream;
    BOOST_TEST_REQUIRE(bq::bqd.write(tree, stream).has_value());
    BOOST_TEST(stream.bypass_calls().empty());
    BOOST_TEST_REQUIRE(!stream.calls().empty());
    BOOST_TEST(stream.calls().front() == buffer_bytes);
    BOOST_TEST(stream.text() == container_written(tree));
}

BOOST_AUTO_TEST_CASE(a_larger_payload_bypasses_in_calls_of_at_most_16_MiB) {
    auto const tree = one_payload(32 * MiB + 5);
    counting_streambuf stream;
    BOOST_TEST_REQUIRE(bq::bqd.write(tree, stream).has_value());
    BOOST_TEST(stream.bypass_calls() == (std::vector<std::size_t>{16 * MiB, 16 * MiB}));
    BOOST_TEST_REQUIRE(stream.calls().size() == 4u);
    BOOST_TEST(stream.calls().back() == 5u);
    BOOST_TEST(stream.text() == container_written(tree));
}

BOOST_AUTO_TEST_CASE(the_buffer_is_flushed_before_a_bypassed_payload) {
    auto const tree = one_payload(128 * KiB);
    auto const expected = container_written(tree);
    counting_streambuf stream;
    BOOST_TEST_REQUIRE(bq::bqd.write(tree, stream).has_value());
    BOOST_TEST_REQUIRE(stream.calls().size() == 2u);
    BOOST_TEST(stream.calls().front() == expected.size() - 128 * KiB);
}

// The 64 KiB buffer is not on the stack of a stream write.
BOOST_AUTO_TEST_CASE(the_stream_sink_keeps_its_buffer_off_the_stack) {
    BOOST_TEST(sizeof(bq::format::bqd::backend::output::streambuf_sink) < KiB);
}

// Spec "Sinks": a short `sputn` stops the write with `sink_full` at what the stream took.
BOOST_AUTO_TEST_CASE(a_short_sputn_gives_sink_full) {
    for (std::size_t const size : {100uz, 128 * KiB, 32 * MiB + 5}) {
        BOOST_TEST_CONTEXT("payload " << size) {
            auto const tree = one_payload(size);
            auto const capacity = container_written(tree).size() - 1;
            bq::test::limited_streambuf stream(capacity);
            auto const result = bq::bqd.write(tree, stream);
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST(result.error().code == bq::format::bqd::write_errc::sink_full);
            BOOST_TEST(bq::test::matches_only(result.error().code, bq::format::errc::sink_full));
            BOOST_TEST(result.error().offset == capacity);

            bq::test::limited_streambuf buffer(capacity);
            std::ostream out(&buffer);
            BOOST_TEST(!bq::bqd.write(tree, out).has_value());
            BOOST_TEST(out.rdstate() == std::ios_base::badbit);
        }
    }
}

// Spec "Sinks": stream and path writes give the bytes of a container write.
BOOST_AUTO_TEST_CASE(every_bench_shape_writes_the_same_bytes_to_a_stream_and_a_path) {
    bq::test::scratch_directory directory;
    auto const path = directory.file("shape.bqd");
    for (auto const& [name, build] : bq::test::bqd_shapes::all<bq::doc>()) {
        BOOST_TEST_CONTEXT(name) {
            auto const tree = build();
            auto const expected = container_written(tree);

            counting_streambuf stream;
            BOOST_TEST_REQUIRE(bq::bqd.write(tree, stream).has_value());
            BOOST_TEST((stream.text() == expected));

            {
                std::ofstream file(path, std::ios_base::binary | std::ios_base::trunc);
                BOOST_TEST_REQUIRE(bq::bqd.write(tree, file).has_value());
            }
            std::ifstream file(path, std::ios_base::binary);
            std::string const content{std::istreambuf_iterator<char>(file), {}};
            BOOST_TEST((content == expected));
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
