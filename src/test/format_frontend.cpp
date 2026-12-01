#include <bq/doc.hpp>
#include <bq/format/bytes_io.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <expected>
#include <ios>
#include <istream>
#include <iterator>
#include <memory_resource>
#include <ostream>
#include <ranges>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

namespace {

using namespace std::string_view_literals;

using namespace bq::test::fake;

template <class Input, class Profiles>
using fake_backend = bq::test::fake::backend<Input, Profiles>;

struct char_range_input {
    template <class I>
    static constexpr bool accepts =
        std::ranges::input_range<I> && std::same_as<std::ranges::range_value_t<I>, char>;
    static constexpr bool is_text = true;
};

constexpr bq::format::frontend<fake_backend<char_range_input, both_profiles>> streaming_format{};

struct native_stream_input : bq::format::text_input {
    static constexpr bool reads_streambuf = true;
};

constexpr bq::format::frontend<fake_backend<native_stream_input, both_profiles>>
    native_stream_format{};

using interop_only = bq::format::profiles<bq::profile::interop_t>;

constexpr bq::format::frontend<fake_backend<bq::format::text_input, interop_only>> one_profile{};

template <class Format, class Profile>
concept reads_with =
    requires(Format const& format, Profile profile) { format.read(std::string_view(), profile); };

template <class Format, class Profile>
concept writes_with = requires(Format const& format, Profile profile, std::string& out) {
    format.write(bq::doc(), out, profile);
};

template <class Format, class Input>
concept reads_from = requires(Format const& format, Input const& input) { format.read(input); };

template <class Format, class Tree, class Allocator>
concept reads_into_with = requires(Format const& format, Allocator const& allocator) {
    format.template read<Tree>(std::string_view(), allocator);
    format.template read<Tree>(std::string_view(), {}, allocator);
    format.template read<Tree>(std::string_view(), bq::profile::interop, allocator);
};

static_assert(reads_with<decltype(one_profile), bq::profile::interop_t>);
static_assert(!reads_with<decltype(one_profile), bq::profile::native_t>);
static_assert(writes_with<decltype(one_profile), bq::profile::interop_t>);
static_assert(!writes_with<decltype(one_profile), bq::profile::native_t>);
static_assert(!reads_with<decltype(text_format), int>);

static_assert(reads_from<decltype(text_format), std::string>);
static_assert(!reads_from<decltype(text_format), std::u8string>);
static_assert(!reads_from<decltype(text_format), std::vector<std::byte>>);
static_assert(!reads_from<decltype(text_format), char8_t[3]>);
static_assert(reads_from<decltype(bytes_format), std::vector<std::byte>>);
static_assert(!reads_from<decltype(bytes_format), std::u16string>);

template <class Format, class Stream>
concept reads_stream_in_every_overload =
    requires(Format const& format, Stream& stream, std::pmr::polymorphic_allocator<> allocator) {
        format.read(stream);
        format.read(stream, {});
        format.read(stream, bq::profile::interop);
        format.read(stream, bq::profile::interop, {});
        format.template read<bq::test::pmr_doc>(stream, allocator);
        format.template read<bq::test::pmr_doc>(stream, {}, allocator);
        format.template read<bq::test::pmr_doc>(stream, bq::profile::interop, allocator);
        format.template read<bq::test::pmr_doc>(stream, bq::profile::interop, {}, allocator);
    };

static_assert(reads_stream_in_every_overload<decltype(text_format), std::istream>);
static_assert(reads_stream_in_every_overload<decltype(text_format), std::istringstream>);
static_assert(reads_stream_in_every_overload<decltype(text_format), std::streambuf>);
static_assert(reads_stream_in_every_overload<decltype(text_format), std::stringbuf>);
static_assert(reads_stream_in_every_overload<decltype(bytes_format), std::istream>);
static_assert(reads_stream_in_every_overload<decltype(bytes_format), std::streambuf>);
static_assert(!reads_from<decltype(text_format), std::istream>);
static_assert(!reads_from<decltype(text_format), std::ostringstream>);

// Serves `text`, then throws from `underflow`.
class throwing_streambuf : public std::streambuf {
public:
    explicit throwing_streambuf(std::string text) : text_(std::move(text)) {
        setg(text_.data(), text_.data(), text_.data() + text_.size());
    }

protected:
    int_type underflow() override { throw std::runtime_error("underflow"); }

private:
    std::string text_;
};

// Serves `first`; its next `underflow` reads `inner` through `text_format`, then serves "b".
class reentrant_streambuf : public std::streambuf {
public:
    reentrant_streambuf(std::string first, std::istream& inner)
        : text_(std::move(first)), inner_(inner) {
        setg(text_.data(), text_.data(), text_.data() + text_.size());
    }

    std::string const& inner_input() const noexcept { return inner_input_; }

protected:
    int_type underflow() override {
        if (served_inner_) {
            return traits_type::eof();
        }
        served_inner_ = true;
        (void)text_format.read(inner_);
        inner_input_ = last_read.input;
        text_ = "b";
        setg(text_.data(), text_.data(), text_.data() + 1);
        return traits_type::to_int_type('b');
    }

private:
    std::string text_;
    std::istream& inner_;
    std::string inner_input_;
    bool served_inner_ = false;
};

static_assert(
    reads_into_with<decltype(text_format), bq::test::pmr_doc, std::pmr::polymorphic_allocator<>>);
static_assert(!reads_into_with<decltype(text_format), bq::doc, std::pmr::polymorphic_allocator<>>);

static_assert(!std::is_constructible_v<bq::profile::native_t>);
static_assert(!std::is_constructible_v<bq::profile::interop_t>);

struct user_profile {
    static constexpr std::string_view name = "user";
};

using text_frontend = std::remove_const_t<decltype(text_format)>;
static_assert(std::is_empty_v<text_frontend>);
static_assert(std::same_as<text_frontend::read_options, read_options>);
static_assert(std::same_as<text_frontend::write_options, write_options>);
static_assert(std::same_as<text_frontend::read_error, read_error>);
static_assert(std::same_as<text_frontend::write_error, write_error>);
static_assert(std::same_as<text_frontend::read_errc, read_errc>);
static_assert(std::same_as<text_frontend::write_errc, write_errc>);
static_assert(std::same_as<text_frontend::profiles, both_profiles>);

} // namespace

BOOST_AUTO_TEST_SUITE(format_frontend)

BOOST_AUTO_TEST_CASE(read_with_options_uses_the_first_profile) {
    BOOST_TEST(text_format.read("[]"sv, {.limit = 3}).has_value());
    BOOST_TEST((last_read.profile == profile_seen::native));
    BOOST_TEST(last_read.options.limit == 3);
    BOOST_TEST(last_read.input == "[]");
}

BOOST_AUTO_TEST_CASE(read_without_options_gives_the_backend_default_options) {
    BOOST_TEST(text_format.read("[]"sv).has_value());
    BOOST_TEST((last_read.profile == profile_seen::native));
    BOOST_TEST(last_read.options.limit == 0);
}

BOOST_AUTO_TEST_CASE(read_with_empty_options_uses_the_first_profile) {
    last_read = {};
    last_read.profile = profile_seen::interop;
    last_read.options = {.limit = 7, .other = 7};
    BOOST_TEST(text_format.read("[]"sv, {}).has_value());
    BOOST_TEST((last_read.profile == profile_seen::native));
    BOOST_TEST(last_read.options.limit == 0);
    BOOST_TEST(last_read.options.other == 0);
}

BOOST_AUTO_TEST_CASE(read_with_a_profile_uses_that_profile) {
    BOOST_TEST(text_format.read("[]"sv, bq::profile::interop).has_value());
    BOOST_TEST((last_read.profile == profile_seen::interop));
    BOOST_TEST(text_format.read("[]"sv, bq::profile::native).has_value());
    BOOST_TEST((last_read.profile == profile_seen::native));
}

BOOST_AUTO_TEST_CASE(read_with_a_profile_takes_empty_and_designated_options) {
    BOOST_TEST(text_format.read("[]"sv, bq::profile::interop, {.other = 5}).has_value());
    BOOST_TEST((last_read.profile == profile_seen::interop));
    BOOST_TEST(last_read.options.limit == 0);
    BOOST_TEST(last_read.options.other == 5);
    BOOST_TEST(text_format.read("[]"sv, bq::profile::interop, {}).has_value());
    BOOST_TEST(last_read.options.other == 0);
}

BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_in_every_allocator_overload) {
    std::pmr::monotonic_buffer_resource arena;
    std::pmr::polymorphic_allocator<> const allocator(&arena);
    using bq::test::pmr_doc;

    BOOST_TEST(text_format.read<pmr_doc>("[]"sv, {.limit = 1}, allocator).has_value());
    BOOST_TEST((last_read.profile == profile_seen::native));
    BOOST_TEST(last_read.options.limit == 1);
    BOOST_TEST(last_read.resource == &arena);

    last_read = {};
    BOOST_TEST(text_format.read<pmr_doc>("[]"sv, {}, allocator).has_value());
    BOOST_TEST(last_read.options.limit == 0);
    BOOST_TEST(last_read.resource == &arena);

    last_read = {};
    BOOST_TEST(text_format.read<pmr_doc>("[]"sv, allocator).has_value());
    BOOST_TEST((last_read.profile == profile_seen::native));
    BOOST_TEST(last_read.resource == &arena);

    last_read = {};
    BOOST_TEST(text_format.read<pmr_doc>("[]"sv, bq::profile::interop, {.other = 2}, allocator)
                   .has_value());
    BOOST_TEST((last_read.profile == profile_seen::interop));
    BOOST_TEST(last_read.options.other == 2);
    BOOST_TEST(last_read.resource == &arena);

    last_read = {};
    BOOST_TEST(text_format.read<pmr_doc>("[]"sv, bq::profile::interop, {}, allocator).has_value());
    BOOST_TEST((last_read.profile == profile_seen::interop));
    BOOST_TEST(last_read.resource == &arena);

    last_read = {};
    BOOST_TEST(text_format.read<pmr_doc>("[]"sv, bq::profile::interop, allocator).has_value());
    BOOST_TEST((last_read.profile == profile_seen::interop));
    BOOST_TEST(last_read.options.other == 0);
    BOOST_TEST(last_read.resource == &arena);
}

BOOST_AUTO_TEST_CASE(a_character_array_loses_only_a_last_nul) {
    BOOST_TEST(text_format.read("[]").has_value());
    BOOST_TEST(last_read.input == "[]");
    BOOST_TEST(last_read.input_is_string_view);

    char const inner_nul[] = {'[', '\0', ']', '\0'};
    BOOST_TEST(text_format.read(inner_nul).has_value());
    BOOST_TEST(last_read.input == "[\0]"sv);

    char const no_nul[] = {'[', ']'};
    BOOST_TEST(text_format.read(no_nul, bq::profile::interop).has_value());
    BOOST_TEST(last_read.input == "[]");
}

BOOST_AUTO_TEST_CASE(a_string_and_a_string_view_reach_the_backend_as_a_string_view) {
    std::string const text = "{}";
    BOOST_TEST(text_format.read(text).has_value());
    BOOST_TEST(last_read.input == "{}");
    BOOST_TEST(last_read.input_is_string_view);

    BOOST_TEST(text_format.read(std::string("[]")).has_value());
    BOOST_TEST(last_read.input_is_string_view);

    BOOST_TEST(text_format.read("[1]"sv).has_value());
    BOOST_TEST(last_read.input == "[1]");
    BOOST_TEST(last_read.input_is_string_view);
}

BOOST_AUTO_TEST_CASE(a_backend_with_its_own_concept_gets_a_non_contiguous_range_unchanged) {
    BOOST_TEST(streaming_format.read(bq::test::input_only("[1]"sv)).has_value());
    BOOST_TEST(last_read.input == "[1]");
    BOOST_TEST(!last_read.input_is_string_view);

    BOOST_TEST(streaming_format.read("[]").has_value());
    BOOST_TEST(last_read.input == "[]");
    BOOST_TEST(last_read.input_is_string_view);
}

BOOST_AUTO_TEST_CASE(bytes_input_is_forwarded_and_an_array_is_read_whole) {
    std::byte const bytes[] = {std::byte{0x61}, std::byte{0x00}};
    BOOST_TEST(bytes_format.read(bytes).has_value());
    BOOST_TEST(last_read.input == "a\0"sv);

    BOOST_TEST(bytes_format.read(bq::test::input_only(std::span(bytes))).has_value());
    BOOST_TEST(last_read.input == "a\0"sv);
}

BOOST_AUTO_TEST_CASE(a_stream_reaches_a_text_backend_as_a_string_view) {
    std::istringstream stream("[1]");
    BOOST_TEST(text_format.read(stream).has_value());
    BOOST_TEST(last_read.input == "[1]");
    BOOST_TEST(last_read.input_is_string_view);

    std::stringbuf buffer("[2]");
    BOOST_TEST(streaming_format.read(buffer, bq::profile::interop).has_value());
    BOOST_TEST(last_read.input == "[2]");
    BOOST_TEST(last_read.input_is_string_view);
    BOOST_TEST((last_read.profile == profile_seen::interop));
}

BOOST_AUTO_TEST_CASE(a_stream_reaches_a_binary_backend_as_a_byte_span) {
    std::istringstream stream(std::string("a\0b", 3));
    BOOST_TEST(bytes_format.read(stream).has_value());
    BOOST_TEST(last_read.input == "a\0b"sv);
    BOOST_TEST(last_read.input_is_byte_span);

    std::stringbuf buffer("c");
    BOOST_TEST(bytes_format.read(buffer).has_value());
    BOOST_TEST(last_read.input == "c");
    BOOST_TEST(last_read.input_is_byte_span);
}

BOOST_AUTO_TEST_CASE(a_stream_of_many_pieces_reaches_the_backend_whole) {
    std::string text(300000, 'x');
    text[65535] = 'a';
    text[65536] = 'b';
    text.back() = 'z';
    std::istringstream stream(text);
    BOOST_TEST(text_format.read(stream).has_value());
    BOOST_TEST(last_read.input == text);
}

BOOST_AUTO_TEST_CASE(a_stream_read_starts_at_the_stream_position) {
    std::istringstream stream("abc[1]");
    stream.seekg(3);
    BOOST_TEST(text_format.read(stream).has_value());
    BOOST_TEST(last_read.input == "[1]");
}

BOOST_AUTO_TEST_CASE(an_istreambuf_iterator_range_is_not_buffered) {
    std::istringstream stream("[1]");
    std::ranges::subrange range{std::istreambuf_iterator<char>(stream),
                                std::istreambuf_iterator<char>()};
    BOOST_TEST(streaming_format.read(range).has_value());
    BOOST_TEST(last_read.input == "[1]");
    BOOST_TEST(!last_read.input_is_string_view);
}

BOOST_AUTO_TEST_CASE(a_backend_that_reads_a_streambuf_natively_gets_it_unbuffered) {
    std::istringstream stream("[1]");
    BOOST_TEST(native_stream_format.read(stream).has_value());
    BOOST_TEST(last_read.input == "[1]");
    BOOST_TEST(last_read.input_is_streambuf);
    BOOST_TEST(stream.rdstate() == std::ios_base::goodbit);

    std::stringbuf buffer("[2]");
    BOOST_TEST(native_stream_format.read(buffer).has_value());
    BOOST_TEST(last_read.input == "[2]");
    BOOST_TEST(last_read.input_is_streambuf);
}

BOOST_AUTO_TEST_CASE(an_istream_read_to_the_end_sets_eofbit_only) {
    std::istringstream stream("[1]");
    BOOST_TEST(text_format.read(stream).has_value());
    BOOST_TEST(stream.rdstate() == std::ios_base::eofbit);
}

BOOST_AUTO_TEST_CASE(a_parse_error_sets_no_stream_state) {
    std::istringstream stream{std::string(failing_input)};
    auto const result = text_format.read(stream);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST(bq::test::matches_only(result.error().code, bq::format::errc::syntax));
    BOOST_TEST(stream.rdstate() == std::ios_base::eofbit);
}

BOOST_AUTO_TEST_CASE(a_failed_sentry_sets_failbit_and_gives_io_error_at_zero_without_reading) {
    std::istringstream stream("[1]");
    stream.setstate(std::ios_base::eofbit);
    last_read = {};
    auto const result = text_format.read(stream);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == std::errc::io_error));
    BOOST_TEST(result.error().offset == 0u);
    BOOST_TEST(stream.rdstate() == (std::ios_base::eofbit | std::ios_base::failbit));
    BOOST_TEST(last_read.input.empty());
}

BOOST_AUTO_TEST_CASE(a_streambuf_exception_sets_badbit_and_gives_io_error_at_the_offset_reached) {
    throwing_streambuf buffer(std::string(65536, 'x'));
    std::istream stream(&buffer);
    last_read = {};
    auto const result = text_format.read(stream);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == std::errc::io_error));
    BOOST_TEST(result.error().offset == 65536u);
    BOOST_TEST(stream.rdstate() == std::ios_base::badbit);
    BOOST_TEST(last_read.input.empty());
}

BOOST_AUTO_TEST_CASE(a_streambuf_exception_is_rethrown_when_the_istream_asks_for_badbit) {
    throwing_streambuf buffer("[1]");
    std::istream stream(&buffer);
    stream.exceptions(std::ios_base::badbit);
    BOOST_CHECK_THROW((void)text_format.read(stream), std::runtime_error);
    BOOST_TEST(stream.bad());
}

BOOST_AUTO_TEST_CASE(a_streambuf_exception_passes_a_streambuf_read) {
    throwing_streambuf buffer("[1]");
    BOOST_CHECK_THROW((void)text_format.read(buffer), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(a_reentrant_read_from_a_streambuf_uses_its_own_buffer) {
    std::istringstream inner("inner");
    std::string const first(70000, 'a');
    reentrant_streambuf outer(first, inner);
    BOOST_TEST(text_format.read(outer).has_value());
    BOOST_TEST(outer.inner_input() == "inner");
    BOOST_TEST(last_read.input == first + "b");
}

BOOST_AUTO_TEST_CASE(write_uses_the_first_profile_or_the_given_one) {
    bq::doc const tree;
    std::string out(4, ' ');

    BOOST_TEST(text_format.write(tree, out).has_value());
    BOOST_TEST((last_write.profile == profile_seen::native));
    BOOST_TEST(last_write.tree == &tree);
    BOOST_TEST(last_write.options.indent == 0);

    BOOST_TEST(text_format.write(tree, out, {.indent = 2}).has_value());
    BOOST_TEST((last_write.profile == profile_seen::native));
    BOOST_TEST(last_write.options.indent == 2);

    BOOST_TEST(text_format.write(tree, out, {}).has_value());
    BOOST_TEST((last_write.profile == profile_seen::native));
    BOOST_TEST(last_write.options.indent == 0);

    BOOST_TEST(text_format.write(tree, out, bq::profile::interop).has_value());
    BOOST_TEST((last_write.profile == profile_seen::interop));
    BOOST_TEST(last_write.options.indent == 0);

    BOOST_TEST(text_format.write(tree, out, bq::profile::native, {.indent = 4}).has_value());
    BOOST_TEST((last_write.profile == profile_seen::native));
    BOOST_TEST(last_write.options.indent == 4);

    BOOST_TEST(text_format.write(tree, out, bq::profile::interop, {}).has_value());
    BOOST_TEST((last_write.profile == profile_seen::interop));
    BOOST_TEST(last_write.options.indent == 0);
}

BOOST_AUTO_TEST_CASE(write_to_a_range_returns_the_end_of_the_written_output) {
    output_text = "fake";
    std::string out(6, ' ');
    auto const end = text_format.write(bq::doc(), out);
    BOOST_TEST((end.value() == out.begin() + 4));
    BOOST_TEST(out == "fake  ");
}

BOOST_AUTO_TEST_CASE(write_to_a_back_inserter_appends_the_output) {
    output_text = std::string(10000, 'x');
    std::string out = "<";
    BOOST_TEST(text_format
                   .write(bq::doc(),
                          std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel))
                   .has_value());
    BOOST_TEST(out == "<" + output_text);
}

BOOST_AUTO_TEST_CASE(write_to_a_full_range_fails_with_sink_full) {
    output_text = "fake";
    std::string out(3, ' ');
    auto const result = text_format.write(bq::doc(), out);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST(bq::test::matches_only(result.error().code, bq::format::errc::sink_full));
    BOOST_TEST(result.error().offset == 3u);
}

BOOST_AUTO_TEST_CASE(stream_writes_use_the_first_profile_or_the_given_one) {
    output_text = "fake";
    bq::doc const tree;
    bq::test::limited_streambuf buffer;
    std::ostream stream(&buffer);

    static_assert(std::same_as<decltype(text_format.write(tree, buffer)),
                               std::expected<void, bq::format::write_error>>);
    static_assert(std::same_as<decltype(text_format.write(tree, stream)),
                               std::expected<void, bq::format::write_error>>);

    BOOST_TEST(text_format.write(tree, buffer).has_value());
    BOOST_TEST((last_write.profile == profile_seen::native));
    BOOST_TEST(last_write.tree == &tree);

    BOOST_TEST(text_format.write(tree, buffer, {.indent = 2}).has_value());
    BOOST_TEST((last_write.profile == profile_seen::native));
    BOOST_TEST(last_write.options.indent == 2);

    BOOST_TEST(text_format.write(tree, buffer, bq::profile::interop).has_value());
    BOOST_TEST((last_write.profile == profile_seen::interop));
    BOOST_TEST(last_write.options.indent == 0);

    BOOST_TEST(text_format.write(tree, buffer, bq::profile::interop, {.indent = 3}).has_value());
    BOOST_TEST((last_write.profile == profile_seen::interop));
    BOOST_TEST(last_write.options.indent == 3);

    BOOST_TEST(text_format.write(tree, stream).has_value());
    BOOST_TEST((last_write.profile == profile_seen::native));

    BOOST_TEST(text_format.write(tree, stream, {.indent = 4}).has_value());
    BOOST_TEST((last_write.profile == profile_seen::native));
    BOOST_TEST(last_write.options.indent == 4);

    BOOST_TEST(text_format.write(tree, stream, bq::profile::interop).has_value());
    BOOST_TEST((last_write.profile == profile_seen::interop));

    BOOST_TEST(text_format.write(tree, stream, bq::profile::native, {.indent = 5}).has_value());
    BOOST_TEST((last_write.profile == profile_seen::native));
    BOOST_TEST(last_write.options.indent == 5);

    BOOST_TEST(buffer.text() == "fakefakefakefakefakefakefakefake");
    BOOST_TEST(stream.good());
}

BOOST_AUTO_TEST_CASE(a_derived_stream_or_streambuf_is_a_stream_sink) {
    output_text = "fake";
    std::ostringstream stream;
    BOOST_TEST(text_format.write(bq::doc(), stream).has_value());
    BOOST_TEST(stream.str() == "fake");

    std::stringbuf buffer;
    BOOST_TEST(text_format.write(bq::doc(), buffer, bq::profile::interop).has_value());
    BOOST_TEST(buffer.str() == "fake");
}

BOOST_AUTO_TEST_CASE(a_stream_write_larger_than_the_buffer_reaches_the_stream_whole) {
    output_text = std::string(10000, 'x');
    output_text[4095] = 'a';
    output_text[4096] = 'b';
    bq::test::limited_streambuf buffer;
    BOOST_TEST(text_format.write(bq::doc(), buffer).has_value());
    BOOST_TEST(buffer.text() == output_text);
}

BOOST_AUTO_TEST_CASE(a_short_sputn_stops_the_write_with_sink_full_at_what_the_stream_took) {
    output_text = std::string(10000, 'x');
    bq::test::limited_streambuf middle(5000);
    auto const in_the_middle = text_format.write(bq::doc(), middle);
    BOOST_TEST_REQUIRE(!in_the_middle.has_value());
    BOOST_TEST(bq::test::matches_only(in_the_middle.error().code, bq::format::errc::sink_full));
    BOOST_TEST(in_the_middle.error().offset == 5000u);

    output_text = "fake";
    bq::test::limited_streambuf at_the_end(3);
    auto const last = text_format.write(bq::doc(), at_the_end);
    BOOST_TEST_REQUIRE(!last.has_value());
    BOOST_TEST(bq::test::matches_only(last.error().code, bq::format::errc::sink_full));
    BOOST_TEST(last.error().offset == 3u);
    BOOST_TEST(at_the_end.text() == "fak");
}

BOOST_AUTO_TEST_CASE(a_short_write_to_an_ostream_sets_badbit) {
    output_text = "fake";
    bq::test::limited_streambuf buffer(3);
    std::ostream stream(&buffer);
    auto const result = text_format.write(bq::doc(), stream);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST(bq::test::matches_only(result.error().code, bq::format::errc::sink_full));
    BOOST_TEST(result.error().offset == 3u);
    BOOST_TEST(stream.rdstate() == std::ios_base::badbit);
}

BOOST_AUTO_TEST_CASE(a_short_write_throws_when_the_ostream_asks_for_badbit_exceptions) {
    output_text = "fake";
    bq::test::limited_streambuf buffer(3);
    std::ostream stream(&buffer);
    stream.exceptions(std::ios_base::badbit);
    BOOST_CHECK_THROW((void)text_format.write(bq::doc(), stream), std::ios_base::failure);
    BOOST_TEST(stream.bad());
}

BOOST_AUTO_TEST_CASE(a_failed_sentry_sets_badbit_and_gives_sink_full_without_writing) {
    output_text = "fake";
    bq::test::limited_streambuf buffer;
    std::ostream stream(&buffer);
    stream.setstate(std::ios_base::failbit);
    last_write = {};
    auto const result = text_format.write(bq::doc(), stream);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST(bq::test::matches_only(result.error().code, bq::format::errc::sink_full));
    BOOST_TEST(result.error().offset == 0u);
    BOOST_TEST(stream.bad());
    BOOST_TEST(buffer.text().empty());
    BOOST_TEST(last_write.tree == nullptr);
}

BOOST_AUTO_TEST_CASE(no_stream_write_flushes_but_the_sentry_honours_unitbuf) {
    output_text = "fake";
    bq::test::limited_streambuf buffer;
    BOOST_TEST(text_format.write(bq::doc(), buffer).has_value());
    BOOST_TEST(buffer.syncs() == 0);

    std::ostream stream(&buffer);
    BOOST_TEST(text_format.write(bq::doc(), stream).has_value());
    BOOST_TEST(buffer.syncs() == 0);

    stream.setf(std::ios_base::unitbuf);
    BOOST_TEST(text_format.write(bq::doc(), stream).has_value());
    BOOST_TEST(buffer.syncs() == 1);
    BOOST_TEST(buffer.text() == "fakefakefake");
}

BOOST_AUTO_TEST_CASE(profile_tags_have_names) {
    BOOST_TEST(bq::profile::native_t::name == "native"sv);
    BOOST_TEST(bq::profile::interop_t::name == "interop"sv);
}

BOOST_AUTO_TEST_CASE(profiles_visits_tags_in_order_with_the_default_first) {
    std::vector<std::string_view> names;
    bq::format::profiles<user_profile, bq::profile::native_t, bq::profile::interop_t>::for_each(
        [&]<class Tag>(std::type_identity<Tag>) { names.push_back(Tag::name); });
    BOOST_TEST(names == (std::vector{"user"sv, "native"sv, "interop"sv}),
               boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(profiles_of_a_format_name_its_tags) {
    std::vector<std::string_view> names;
    text_frontend::profiles::for_each(
        [&]<class Tag>(std::type_identity<Tag>) { names.push_back(Tag::name); });
    BOOST_TEST(names == (std::vector{"native"sv, "interop"sv}), boost::test_tools::per_element());
}

BOOST_AUTO_TEST_SUITE_END()
