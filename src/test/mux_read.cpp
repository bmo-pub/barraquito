#include <bq/format.hpp>
#include <bq/format/json.hpp>
#include <bq/format/mux/adapter.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "mux_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <ios>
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

using bq::test::mux_failure;

mux::adapter<fake::text_format> const text_adapter;
mux::adapter<fake::bytes_format> const bytes_adapter;

// A Source whose reads throw.
class throwing_streambuf : public std::streambuf {
protected:
    int_type underflow() override { throw std::runtime_error("source failed"); }
};

std::string fake_input_seen() {
    return fake::last_read.input;
}

} // namespace

static_assert(mux::byte_source<std::string>);
static_assert(mux::byte_source<std::string_view>);
static_assert(mux::byte_source<std::vector<std::byte>>);
static_assert(mux::byte_source<std::vector<unsigned char>>);
static_assert(mux::byte_source<std::vector<signed char>>);
static_assert(mux::byte_source<std::span<char const>>);
static_assert(!mux::byte_source<char[4]>);
static_assert(!mux::byte_source<std::vector<int>>);

// A misuse must not compile; a `requires` outside a template would be a hard error.
template <class... Args>
concept mux_reads = requires(decltype(bq::mux) const& multiplexer, Args&&... args) {
    multiplexer.read(std::forward<Args>(args)...);
};

using json_object = decltype(bq::json);
using profile_tag = bq::profile::interop_t;

static_assert(!mux_reads<decltype("config.json")>);
static_assert(!mux_reads<decltype(R"({"a": 1})")>);
static_assert(!mux_reads<decltype(R"({"a": 1})"), fmt::format_id>);
static_assert(!mux_reads<std::string_view, decltype("json")>);
static_assert(!mux_reads<std::string_view, std::string_view>);
static_assert(!mux_reads<std::string_view, json_object const&>);
static_assert(mux_reads<std::string_view, fmt::format_id>);
static_assert(mux_reads<std::string_view, mux::base const&>);
static_assert(mux_reads<std::string_view, fmt::format_id, profile_tag const&>);
static_assert(mux_reads<std::string_view, fmt::format_id, fmt::profile_id>);
static_assert(mux_reads<std::string_view, fmt::format_id, mux::profile_base const&>);
static_assert(!mux_reads<std::string_view, fmt::format_id, std::string_view>);
static_assert(mux_reads<std::istream&, fmt::format_id, fmt::profile_id, bq::doc const&>);
static_assert(!mux_reads<std::istream&>);
static_assert(!mux_reads<std::vector<int>, fmt::format_id>);

BOOST_AUTO_TEST_SUITE(mux_read)

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_string_view_reads_by_identifier) {
    BOOST_TEST((bq::mux.read(R"({"a": "1"})"sv, fid::json) == bq::make_doc({{"a", "1"}})));
}
#endif

BOOST_AUTO_TEST_CASE(every_format_round_trips_through_a_string_with_each_profile_by_identifier) {
    for (auto const& [format, document] : bq::test::built_formats()) {
        fmt::format_id const id(format.name());
        for (auto const* profile : format.profiles()) {
            BOOST_TEST_CONTEXT(format.name() << ", " << profile->name()) {
                fmt::profile_id const profile_name(profile->name());
                std::string const data = bq::mux.write(document, id, profile_name);
                BOOST_TEST((bq::mux.read(data, id, profile_name) == document));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(every_format_round_trips_through_a_byte_vector_with_each_profile_by_base) {
    for (auto const& [format, document] : bq::test::built_formats()) {
        for (auto const* profile : format.profiles()) {
            BOOST_TEST_CONTEXT(format.name() << ", " << profile->name()) {
                auto const data = bq::mux.write<std::vector<std::byte>>(document, format, *profile);
                BOOST_TEST((bq::mux.read(data, format, *profile) == document));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(every_format_round_trips_through_a_stream_with_each_profile) {
    for (auto const& [format, document] : bq::test::built_formats()) {
        fmt::format_id const id(format.name());
        for (auto const* profile : format.profiles()) {
            BOOST_TEST_CONTEXT(format.name() << ", " << profile->name()) {
                std::ostringstream out;
                bq::mux.write(document, out, id, *profile);
                std::istringstream in(out.str());
                BOOST_TEST(
                    (bq::mux.read(in, format, fmt::profile_id(profile->name())) == document));

                std::stringbuf buffer;
                bq::mux.write(document, buffer, format, *profile);
                BOOST_TEST((bq::mux.read(buffer, id, *profile) == document));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(a_text_format_gets_a_string_view_and_a_binary_format_a_byte_span) {
    bq::mux.read(std::vector<unsigned char>{'a', 'b'}, text_adapter);
    BOOST_TEST(fake::last_read.input_is_string_view);
    BOOST_TEST(fake_input_seen() == "ab");

    bq::mux.read(std::string("cd"), bytes_adapter);
    BOOST_TEST(fake::last_read.input_is_byte_span);
    BOOST_TEST(fake_input_seen() == "cd");
}

BOOST_AUTO_TEST_CASE(every_byte_element_type_is_a_source) {
    std::vector<std::byte> const bytes{std::byte{'b'}};
    std::vector<signed char> const signed_chars{'s'};
    std::vector<char> const chars{'c'};

    bq::mux.read(bytes, text_adapter);
    BOOST_TEST(fake_input_seen() == "b");
    bq::mux.read(signed_chars, text_adapter);
    BOOST_TEST(fake_input_seen() == "s");
    bq::mux.read(std::span(chars), text_adapter);
    BOOST_TEST(fake_input_seen() == "c");
}

BOOST_AUTO_TEST_CASE(a_tag_selects_the_profile) {
    bq::mux.read("x"sv, text_adapter, bq::profile::interop);
    BOOST_TEST((fake::last_read.profile == fake::profile_seen::interop));
    bq::mux.read("x"sv, text_adapter);
    BOOST_TEST((fake::last_read.profile == fake::profile_seen::native));
}

BOOST_AUTO_TEST_CASE(an_istream_read_to_the_end_sets_eofbit_only) {
    std::istringstream in("abc");
    bq::mux.read(in, text_adapter);

    BOOST_TEST(fake_input_seen() == "abc");
    BOOST_TEST(in.rdstate() == std::ios_base::eofbit);
}

BOOST_AUTO_TEST_CASE(an_istream_reads_from_its_position) {
    std::istringstream in("skip!abc");
    in.seekg(5);
    bq::mux.read(in, text_adapter);

    BOOST_TEST(fake_input_seen() == "abc");
}

BOOST_AUTO_TEST_CASE(a_failed_sentry_sets_failbit_and_throws_an_io_error) {
    std::istringstream in("abc");
    in.setstate(std::ios_base::eofbit);

    auto const failure = mux_failure([&] { bq::mux.read(in, text_adapter); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == std::errc::io_error));
    BOOST_TEST((failure->code.category() == std::system_category()));
    BOOST_TEST(failure->offset == 0u);
    BOOST_TEST((failure->format == &text_adapter));
    BOOST_TEST(bool(in.rdstate() & std::ios_base::failbit));
}

BOOST_AUTO_TEST_CASE(a_throwing_streambuf_under_an_istream_sets_badbit_and_throws_an_io_error) {
    throwing_streambuf buffer;
    std::istream in(&buffer);

    auto const failure = mux_failure([&] { bq::mux.read(in, text_adapter); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == std::errc::io_error));
    BOOST_TEST((failure->code.category() == std::system_category()));
    BOOST_TEST(bool(in.rdstate() & std::ios_base::badbit));
}

BOOST_AUTO_TEST_CASE(an_istream_with_badbit_exceptions_rethrows_the_streambuf_exception) {
    throwing_streambuf buffer;
    std::istream in(&buffer);
    in.exceptions(std::ios_base::badbit);

    BOOST_CHECK_THROW(bq::mux.read(in, text_adapter), std::runtime_error);
    BOOST_TEST(bool(in.rdstate() & std::ios_base::badbit));
}

BOOST_AUTO_TEST_CASE(a_streambuf_exception_passes_to_the_caller) {
    throwing_streambuf buffer;

    BOOST_CHECK_THROW(bq::mux.read(buffer, text_adapter), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(a_format_failure_on_a_stream_sets_no_stream_state) {
    std::istringstream in{std::string(fake::failing_input)};

    auto const failure = mux_failure([&] { bq::mux.read(in, text_adapter); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == fake::read_errc::failed));
    BOOST_TEST(in.rdstate() == std::ios_base::eofbit);
}

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_format_failure_throws_with_the_format_the_profile_and_the_position) {
    auto const failure =
        mux_failure([] { bq::mux.read("{\n  \"a\": ]"sv, fid::json, bq::profile::interop); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST(
        (failure->code.category() == bq::format::json::category(bq::format::json::read_errc{})));
    BOOST_TEST(failure->line == 2u);
    BOOST_TEST((failure->format == &bq::format::json::mux_base()));
    BOOST_TEST_REQUIRE(failure->profile != nullptr);
    BOOST_TEST(failure->profile->name() == "interop");
}
#endif

BOOST_AUTO_TEST_CASE(a_stream_or_a_byte_view_without_a_format_is_undetected) {
    std::istringstream in("abc");
    std::stringbuf buffer("abc");

    for (auto const& failure : {mux_failure([&] { bq::mux.read(in, fid::detect); }),
                                mux_failure([&] { bq::mux.read(buffer, fid::detect); }),
                                mux_failure([] { bq::mux.read("abc"sv, fid::detect); })}) {
        BOOST_TEST_REQUIRE(failure.has_value());
        BOOST_TEST((failure->code == mux::errc::undetected_format));
        BOOST_TEST((failure->format == nullptr));
    }
    BOOST_TEST(in.tellg() == 0);
    BOOST_TEST(in.rdstate() == std::ios_base::goodbit);
}

BOOST_AUTO_TEST_CASE(an_unknown_format_name_fails_before_the_source_is_read) {
    std::istringstream in("abc");

    auto const failure = mux_failure([&] { bq::mux.read(in, fmt::format_id("nope"sv)); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == mux::errc::unknown_format));
    BOOST_TEST(in.tellg() == 0);
    BOOST_TEST(in.rdstate() == std::ios_base::goodbit);
}

#if BQ_FORMAT_CSV
BOOST_AUTO_TEST_CASE(a_tag_that_the_format_lacks_is_an_unknown_profile) {
    std::stringbuf buffer("a\n1\n");

    auto const failure = mux_failure([&] { bq::mux.read(buffer, fid::csv, bq::profile::native); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == mux::errc::unknown_profile));
    BOOST_TEST((failure->format == &bq::format::csv::mux_base()));
    BOOST_TEST(buffer.in_avail() == 4);
}
#endif

BOOST_AUTO_TEST_CASE(an_unknown_profile_name_is_an_unknown_profile) {
    auto const failure =
        mux_failure([] { bq::mux.read("x"sv, text_adapter, fmt::profile_id("nope"sv)); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == mux::errc::unknown_profile));
    BOOST_TEST((failure->format == &text_adapter));
}

BOOST_AUTO_TEST_CASE(a_profile_of_another_format_is_a_profile_mismatch) {
    fake::last_read = {};

    auto const failure =
        mux_failure([] { bq::mux.read("x"sv, text_adapter, *bytes_adapter.profiles()[0]); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == mux::errc::profile_mismatch));
    BOOST_TEST((failure->format == &text_adapter));
    BOOST_TEST((failure->profile == bytes_adapter.profiles()[0]));
    BOOST_TEST(fake_input_seen().empty());
}

BOOST_AUTO_TEST_SUITE_END()
