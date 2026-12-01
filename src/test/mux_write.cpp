#include <bq/format.hpp>
#include <bq/format/json.hpp>
#include <bq/format/mux/adapter.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "mux_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <expected>
#include <ios>
#include <iterator>
#include <ostream>
#include <ranges>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

namespace fmt = bq::format;
namespace fid = bq::format::id;
namespace mux = bq::format::mux;
namespace fake = bq::test::fake;

using namespace std::string_view_literals;

using bq::test::limited_streambuf;
using bq::test::mux_failure;

mux::adapter<fake::text_format> const text_adapter;
mux::adapter<fake::bytes_format> const bytes_adapter;

// A Format that records which sink it was given.
class sink_recorder final : public mux::base {
public:
    class profile final : public mux::profile_base {
    public:
        explicit profile(mux::base const& format) noexcept : format_(format) {}
        std::string_view name() const noexcept override { return "plain"; }
        mux::base const& format() const noexcept override { return format_; }

    private:
        mux::base const& format_;
    };

    explicit sink_recorder(mux::data_kind kind) noexcept : kind_(kind) {}

    std::string_view name() const noexcept override { return "recorder"; }
    std::span<std::string_view const> extensions() const noexcept override { return {}; }
    std::span<mux::profile_base const* const> profiles() const noexcept override {
        return profiles_;
    }
    mux::data_kind kind() const noexcept override { return kind_; }
    std::expected<void, mux::error> read(mux::read_request const&) const override { return {}; }

    std::expected<void, mux::error> write(mux::write_request const&,
                                          mux::text_sink& sink) const override {
        sink.put("text");
        return {};
    }

    std::expected<void, mux::error> write(mux::write_request const&,
                                          mux::bytes_sink& sink) const override {
        std::array const bytes{std::byte{'b'}, std::byte{'y'}};
        sink.put(bytes);
        return {};
    }

private:
    mux::data_kind kind_;
    profile plain_{*this};
    std::array<mux::profile_base const*, 1> profiles_{&plain_};
};

sink_recorder const text_recorder(mux::data_kind::text);
sink_recorder const bytes_recorder(mux::data_kind::bytes);

// A Sink whose writes throw.
class throwing_streambuf : public std::streambuf {
protected:
    std::streamsize xsputn(char const*, std::streamsize) override {
        throw std::runtime_error("sink failed");
    }
    int_type overflow(int_type) override { throw std::runtime_error("sink failed"); }
};

std::string as_text(std::span<std::byte const> bytes) {
    return {reinterpret_cast<char const*>(bytes.data()), bytes.size()};
}

} // namespace

template <class... Args>
concept mux_writes =
    requires(decltype(bq::mux) const& multiplexer, bq::doc const& tree, Args&&... args) {
        multiplexer.write(tree, std::forward<Args>(args)...);
    };

static_assert(mux::byte_sink<std::string>);
static_assert(mux::byte_sink<std::vector<std::byte>>);
static_assert(mux::byte_sink<std::vector<signed char>>);
static_assert(!mux::byte_sink<std::string_view>);
static_assert(!mux::byte_sink<std::span<char>>);

static_assert(!mux_writes<decltype("out.json")>);
static_assert(!mux_writes<decltype("json")>);
static_assert(!mux_writes<decltype("out.json"), fmt::format_id>);
static_assert(!mux_writes<std::string&, decltype("json")>);
static_assert(!mux_writes<std::string_view&, fmt::format_id>);
static_assert(!mux_writes<std::string&, decltype(bq::json) const&>);
static_assert(mux_writes<std::string&, fmt::format_id>);
static_assert(mux_writes<fmt::format_id>);
static_assert(mux_writes<fmt::format_id, bq::profile::interop_t const&, bq::doc const&>);
static_assert(mux_writes<std::ostream&, mux::base const&, fmt::profile_id, bq::doc const&>);
static_assert(mux_writes<std::streambuf&, fmt::format_id>);

BOOST_AUTO_TEST_SUITE(mux_write)

BOOST_AUTO_TEST_CASE(the_returned_sink_is_a_string_by_default) {
    std::string const text = bq::mux.write(bq::doc(), text_adapter);

    BOOST_TEST(text == fake::output_text);
}

BOOST_AUTO_TEST_CASE(a_sink_by_reference_is_appended_to) {
    std::string text = "kept:";
    std::vector<signed char> chars{'>'};
    std::vector<std::byte> bytes{std::byte{'<'}};

    bq::mux.write(bq::doc(), text, text_adapter);
    bq::mux.write(bq::doc(), chars, text_adapter);
    bq::mux.write(bq::doc(), bytes, bytes_adapter);

    BOOST_TEST(text == "kept:" + fake::output_text);
    BOOST_TEST(std::string(chars.begin(), chars.end()) == ">" + fake::output_text);
    BOOST_TEST(as_text(bytes) == "<" + fake::output_text);
}

BOOST_AUTO_TEST_CASE(the_format_gets_the_sink_that_matches_its_kind) {
    BOOST_TEST(bq::mux.write(bq::doc(), text_recorder) == "text");
    BOOST_TEST(bq::mux.write(bq::doc(), bytes_recorder) == "by");
}

BOOST_AUTO_TEST_CASE(a_tag_selects_the_profile) {
    bq::mux.write(bq::doc(), text_adapter, bq::profile::interop);
    BOOST_TEST((fake::last_write.profile == fake::profile_seen::interop));
    bq::mux.write(bq::doc(), text_adapter);
    BOOST_TEST((fake::last_write.profile == fake::profile_seen::native));
}

BOOST_AUTO_TEST_CASE(a_stream_write_does_not_flush) {
    limited_streambuf buffer;
    std::ostream out(&buffer);

    bq::mux.write(bq::doc(), buffer, text_adapter);
    bq::mux.write(bq::doc(), out, text_adapter);

    BOOST_TEST(buffer.text() == fake::output_text + fake::output_text);
    BOOST_TEST(buffer.syncs() == 0);
}

BOOST_AUTO_TEST_CASE(an_ostream_with_unitbuf_is_flushed_by_its_sentry) {
    limited_streambuf buffer;
    std::ostream out(&buffer);
    out.setf(std::ios_base::unitbuf);

    bq::mux.write(bq::doc(), out, text_adapter);

    BOOST_TEST(buffer.syncs() == 1);
}

BOOST_AUTO_TEST_CASE(a_failed_sentry_sets_badbit_and_throws_an_io_error) {
    limited_streambuf buffer;
    std::ostream out(&buffer);
    out.setstate(std::ios_base::failbit);

    auto const failure = mux_failure([&] { bq::mux.write(bq::doc(), out, text_adapter); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == std::errc::io_error));
    BOOST_TEST((failure->code.category() == std::system_category()));
    BOOST_TEST((failure->format == &text_adapter));
    BOOST_TEST(bool(out.rdstate() & std::ios_base::badbit));
    BOOST_TEST(buffer.text().empty());
}

BOOST_AUTO_TEST_CASE(a_full_ostream_sets_badbit_and_throws_the_format_sink_full) {
    limited_streambuf buffer(2);
    std::ostream out(&buffer);

    auto const failure = mux_failure([&] { bq::mux.write(bq::doc(), out, text_adapter); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == fake::write_errc::sink_full));
    BOOST_TEST(failure->offset == 2u);
    BOOST_TEST(bool(out.rdstate() & std::ios_base::badbit));
}

BOOST_AUTO_TEST_CASE(a_full_ostream_with_badbit_exceptions_throws_ios_base_failure) {
    limited_streambuf buffer(2);
    std::ostream out(&buffer);
    out.exceptions(std::ios_base::badbit);

    BOOST_CHECK_THROW(bq::mux.write(bq::doc(), out, text_adapter), std::ios_base::failure);
}

BOOST_AUTO_TEST_CASE(a_full_streambuf_throws_the_format_sink_full) {
    limited_streambuf buffer(2);

    auto const failure = mux_failure([&] { bq::mux.write(bq::doc(), buffer, text_adapter); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == fake::write_errc::sink_full));
    BOOST_TEST(buffer.text() == fake::output_text.substr(0, 2));
}

BOOST_AUTO_TEST_CASE(a_streambuf_exception_passes_to_the_caller) {
    throwing_streambuf buffer;
    std::ostream out(&buffer);

    BOOST_CHECK_THROW(bq::mux.write(bq::doc(), buffer, text_adapter), std::runtime_error);
    BOOST_CHECK_THROW(bq::mux.write(bq::doc(), out, text_adapter), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(resolution_errors_leave_the_sink_untouched) {
    std::string text = "kept";
    std::ostringstream out;
    std::stringbuf buffer;

    auto const unknown_format =
        mux_failure([&] { bq::mux.write(bq::doc(), text, fmt::format_id("nope"sv)); });
    auto const undetected = mux_failure([&] { bq::mux.write(bq::doc(), out, fid::detect); });
    auto const unknown_profile = mux_failure(
        [&] { bq::mux.write(bq::doc(), buffer, text_adapter, fmt::profile_id("nope"sv)); });
    auto const mismatch = mux_failure(
        [&] { bq::mux.write(bq::doc(), out, text_adapter, *bytes_adapter.profiles()[0]); });

    BOOST_TEST_REQUIRE(unknown_format.has_value());
    BOOST_TEST((unknown_format->code == mux::errc::unknown_format));
    BOOST_TEST_REQUIRE(undetected.has_value());
    BOOST_TEST((undetected->code == mux::errc::undetected_format));
    BOOST_TEST_REQUIRE(unknown_profile.has_value());
    BOOST_TEST((unknown_profile->code == mux::errc::unknown_profile));
    BOOST_TEST_REQUIRE(mismatch.has_value());
    BOOST_TEST((mismatch->code == mux::errc::profile_mismatch));
    BOOST_TEST((mismatch->format == &text_adapter));
    BOOST_TEST((mismatch->profile == bytes_adapter.profiles()[0]));
    BOOST_TEST(text == "kept");
    BOOST_TEST(out.str().empty());
    BOOST_TEST(out.rdstate() == std::ios_base::goodbit);
    BOOST_TEST(buffer.str().empty());
}

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_write_gives_the_bytes_of_the_static_format) {
    auto const document = bq::make_doc({{"a", "1"}});
    std::string expected;
    BOOST_TEST_REQUIRE(
        bq::json
            .write(document,
                   std::ranges::subrange(std::back_inserter(expected), std::unreachable_sentinel),
                   bq::profile::interop)
            .has_value());

    std::ostringstream out;
    bq::mux.write(document, out, fid::json, bq::profile::interop);

    BOOST_TEST(bq::mux.write(document, fid::json, bq::profile::interop) == expected);
    BOOST_TEST(out.str() == expected);
}
#endif

BOOST_AUTO_TEST_SUITE_END()
