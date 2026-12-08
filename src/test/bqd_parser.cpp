#include <bq/doc.hpp>
#include <bq/format/bqd/detail/parser.hpp>
#include <bq/format/bqd/detail/tree_builder.hpp>

#include "bqd_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace {

using bq::test::bqd;
using bq::format::bqd::read_error;
using bq::format::bqd::read_options;
namespace detail = bq::format::bqd::detail;

// An input policy that shows the parser at most `window` new bytes at a time. Each refill copies
// the kept bytes into new memory, so a pointer kept across a refill dangles (ASan reports it).
template <bool FillsPayloads>
class chunked_input {
public:
    chunked_input(std::string_view data, std::size_t window) : data_(data), window_(window) {
        load(0, 0, window);
    }

    std::uint8_t const* first() const noexcept { return buffer_.get(); }
    std::uint8_t const* last() const noexcept { return buffer_.get() + size_; }

    bool refill(std::uint8_t const*& at, std::uint8_t const*& end, std::size_t need) {
        auto const from = offset(at);
        if (next_ == data_.size()) {
            return false;
        }
        auto const kept = next_ - from;
        load(from, kept, std::max(window_, need > kept ? need - kept : 0));
        at = first();
        end = last();
        return size_ >= need;
    }

    std::size_t remaining(std::uint8_t const* at, std::uint8_t const*) const noexcept {
        return data_.size() - offset(at);
    }

    std::size_t offset(std::uint8_t const* at) const noexcept {
        return base_ + static_cast<std::size_t>(at - first());
    }

    bool payload_fill(std::byte* to, std::size_t length, std::uint8_t const*& at,
                      std::uint8_t const*& end)
        requires FillsPayloads
    {
        for (;;) {
            auto const part = std::min(length, static_cast<std::size_t>(end - at));
            std::memcpy(to, at, part);
            to += part;
            at += part;
            length -= part;
            if (length == 0) {
                return true;
            }
            if (!refill(at, end, 1)) {
                return false;
            }
        }
    }

private:
    void load(std::size_t from, std::size_t kept, std::size_t more) {
        auto const added = std::min(more, data_.size() - next_);
        size_ = kept + added;
        buffer_ = std::make_unique_for_overwrite<std::uint8_t[]>(std::max<std::size_t>(size_, 1));
        std::memcpy(buffer_.get(), data_.data() + from, size_);
        base_ = from;
        next_ += added;
    }

    std::string_view data_;
    std::size_t window_;
    std::unique_ptr<std::uint8_t[]> buffer_;
    std::size_t size_ = 0;
    std::size_t base_ = 0;
    std::size_t next_ = 0;
};

static_assert(detail::parser_input<detail::span_input>);
static_assert(!detail::payload_filling_input<detail::span_input>);
static_assert(detail::windowed_input<chunked_input<false>>);
static_assert(detail::payload_filling_input<chunked_input<true>>);

std::expected<bq::doc, read_error> parse_span(std::string_view data, read_options const& options) {
    bq::doc root;
    detail::tree_builder<bq::doc> builder(root);
    auto const result = detail::parse(std::as_bytes(std::span(data)), options, builder);
    if (!result) {
        return std::unexpected(result.error());
    }
    return root;
}

template <bool FillsPayloads>
std::expected<bq::doc, read_error> parse_chunked(std::string_view data, std::size_t window,
                                                 read_options const& options) {
    bq::doc root;
    detail::tree_builder<bq::doc> builder(root);
    chunked_input<FillsPayloads> input(data, window);
    auto const result = detail::parse(input, options, builder);
    if (!result) {
        return std::unexpected(result.error());
    }
    return root;
}

template <bool FillsPayloads>
void check_chunked_matches_span(std::string_view data, read_options const& options = {}) {
    auto const expected = parse_span(data, options);
    for (std::size_t window : {1, 2, 3, 5, 8, 9, 13, 64}) {
        BOOST_TEST_CONTEXT("window " << window << ", " << data.size() << " bytes") {
            auto const actual = parse_chunked<FillsPayloads>(data, window, options);
            BOOST_TEST_REQUIRE(actual.has_value() == expected.has_value());
            if (expected) {
                BOOST_TEST((*actual == *expected));
            } else {
                BOOST_TEST((actual.error().code == expected.error().code));
                BOOST_TEST(actual.error().offset == expected.error().offset);
            }
        }
    }
}

// Every lead form, fillers and zero runs longer than a word, numbers of every width, and a Key
// and a Payload longer than most windows.
std::string const sample = bqd(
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

} // namespace

BOOST_AUTO_TEST_SUITE(bqd_parser)

BOOST_AUTO_TEST_CASE(the_sample_reads) {
    auto const result = parse_span(sample, {});
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(result->children().size() == 8u);
}

// Spec "Parser input policy": a refilling input gives the same Document, or the same error at
// the same offset, as the whole input in one span.
BOOST_AUTO_TEST_CASE(a_refilling_input_reads_as_one_span) {
    check_chunked_matches_span<false>(sample);
    check_chunked_matches_span<true>(sample);
}

BOOST_AUTO_TEST_CASE(a_refilling_input_fails_as_one_span_on_every_truncation) {
    for (std::size_t size = 0; size < sample.size(); ++size) {
        check_chunked_matches_span<false>(std::string_view(sample).substr(0, size));
        check_chunked_matches_span<true>(std::string_view(sample).substr(0, size));
    }
}

BOOST_AUTO_TEST_CASE(a_refilling_input_fails_as_one_span_on_limits_and_syntax) {
    check_chunked_matches_span<true>(sample, {.max_depth = 1});
    check_chunked_matches_span<true>(sample, {.max_entries = 5});
    check_chunked_matches_span<true>(sample + "}");
    check_chunked_matches_span<true>(sample + "<00 00 00 00 00 00 00 00 00 0a>~");
    check_chunked_matches_span<true>(bqd("<07><ff ff ff ff ff ff ff 00>"));
}

BOOST_AUTO_TEST_SUITE_END()
