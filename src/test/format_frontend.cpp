#include <bq/doc.hpp>
#include <bq/format/bytes_io.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <expected>
#include <memory_resource>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

using namespace std::string_view_literals;

enum class profile_seen { none, native, interop };

template <class Profile>
constexpr profile_seen seen() {
    return std::same_as<Profile, bq::profile::native_t> ? profile_seen::native
                                                        : profile_seen::interop;
}

struct read_options {
    int limit = 0;
    int other = 0;
};

struct write_options {
    int indent = 0;
};

enum class read_errc { failed = 1 };
enum class write_errc { failed = 1 };

struct read_error {
    read_errc code;
};

struct write_error {
    write_errc code;
};

struct read_call {
    profile_seen profile = profile_seen::none;
    read_options options;
    std::string input;
    bool input_is_string_view = false;
    std::pmr::memory_resource const* resource = nullptr;
};

struct write_call {
    profile_seen profile = profile_seen::none;
    write_options options;
    void const* tree = nullptr;
};

inline read_call last_read;
inline write_call last_write;

template <class Tree>
std::pmr::memory_resource const* resource_of(Tree const& tree) {
    if constexpr (std::same_as<Tree, bq::test::pmr_doc>) {
        return tree.get_allocator().resource();
    } else {
        return nullptr;
    }
}

template <class Input, class Profiles>
struct fake_backend {
    using read_options = ::read_options;
    using write_options = ::write_options;
    using read_error = ::read_error;
    using write_error = ::write_error;
    using read_errc = ::read_errc;
    using write_errc = ::write_errc;
    using profiles = Profiles;
    using input = Input;
    using output = bq::format::text_output;

    template <class Profile, class Tree, class I>
    static auto read(I&& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        last_read = {seen<Profile>(),
                     options,
                     {},
                     std::same_as<std::remove_cvref_t<I>, std::string_view>,
                     resource_of(root)};
        for (auto&& element : input) {
            last_read.input.push_back(static_cast<char>(element));
        }
        return root;
    }

    template <class Profile, class Tree, class R>
    static auto write(Tree const& tree, R&& out, write_options const& options)
        -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
        last_write = {seen<Profile>(), options, &tree};
        return std::ranges::begin(out);
    }
};

using both_profiles = bq::format::profiles<bq::profile::native_t, bq::profile::interop_t>;

struct char_range_input {
    template <class I>
    static constexpr bool accepts =
        std::ranges::input_range<I> && std::same_as<std::ranges::range_value_t<I>, char>;
    static constexpr bool is_text = true;
};

constexpr bq::format::frontend<fake_backend<bq::format::text_input, both_profiles>> text_format{};
constexpr bq::format::frontend<fake_backend<char_range_input, both_profiles>> streaming_format{};
constexpr bq::format::frontend<fake_backend<bq::format::bytes_input, both_profiles>> bytes_format{};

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

static_assert(
    reads_into_with<decltype(text_format), bq::test::pmr_doc, std::pmr::polymorphic_allocator<>>);
static_assert(!reads_into_with<decltype(text_format), bq::doc, std::pmr::polymorphic_allocator<>>);

static_assert(!std::is_constructible_v<bq::profile::native_t>);
static_assert(!std::is_constructible_v<bq::profile::interop_t>);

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

BOOST_AUTO_TEST_CASE(write_returns_the_backend_result) {
    std::string out(4, ' ');
    auto const end = text_format.write(bq::doc(), out);
    BOOST_TEST((end.value() == out.begin()));
}

BOOST_AUTO_TEST_SUITE_END()
