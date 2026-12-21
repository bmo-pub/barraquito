#include <bq/doc.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/bqd/error.hpp>
#include <bq/format/bqd/detail/tree_builder.hpp>
#include <bq/format/error.hpp>

#include "binary_support.hpp"
#include "bqd_support.hpp"
#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory_resource>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

namespace {

using namespace std::string_view_literals;

using condition = bq::format::errc;
using errc = bq::format::bqd::read_errc;

using bq::test::documents;
using bq::test::matches_none;
using bq::test::matches_only;
using bq::test::binary::bytes;

struct malformed {
    std::string_view hex;
    errc expected;
    std::size_t offset;
};

template <class Tree>
void check_failures(std::initializer_list<malformed> cases,
                    bq::format::bqd::read_options options = {}) {
    for (auto const& [hex, expected, offset] : cases) {
        BOOST_TEST_INFO("input " << hex);
        auto const data = bytes(hex);
        auto const result = bq::test::read_direct_and_streamed<Tree>(
            bq::bqd, std::as_bytes(std::span(data)), options);
        bq::test::check_view_matches_read(std::as_bytes(std::span(data)), result, options);
        BOOST_TEST_REQUIRE(!result.has_value());
        BOOST_TEST((result.error().code == expected));
        BOOST_TEST(result.error().offset == offset);
    }
}

class largest_request : public std::pmr::memory_resource {
public:
    std::size_t bytes = 0;

private:
    void* do_allocate(std::size_t size, std::size_t alignment) override {
        bytes = std::max(bytes, size);
        return std::pmr::new_delete_resource()->allocate(size, alignment);
    }

    void do_deallocate(void* p, std::size_t size, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(p, size, alignment);
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        return this == &other;
    }
};

// A counted container of `count` Entries "a", with the 8-byte count form, followed by the Entries.
std::string counted_keys(std::size_t count) {
    std::string data = bytes("07");
    for (int shift = 0; shift < 64; shift += 8) {
        data.push_back(static_cast<char>((std::uint64_t(count) >> shift) & 0xFF));
    }
    for (std::size_t n = 0; n < count; ++n) {
        data += "a\n";
    }
    return data;
}

std::string nested(std::size_t depth) {
    return std::string(depth, '{') + std::string(depth, '}');
}

} // namespace

static_assert(std::is_same_v<bq::format::bqd::read_error, bq::format::error>);
static_assert(std::is_same_v<bq::format::bqd::write_error, bq::format::write_error>);
static_assert(bq::format::bqd::read_options{}.max_depth == 64);
static_assert(bq::format::bqd::read_options{}.max_entries == 4194304);
static_assert(bq::format::bqd::write_options{}.max_alignment == 64);
static_assert(bq::format::bqd::write_options{}.max_run == 16);
static_assert(bq::bqd.name == "bqd");
static_assert(bq::bqd.extensions.size() == 2 && bq::bqd.extensions[0] == "bqd" &&
              bq::bqd.extensions[1] == "bqdoc");
static_assert(!bq::bqd.is_text);
static_assert(std::is_base_of_v<bq::format::frontend<bq::format::bqd::backend>,
                                std::remove_cvref_t<decltype(bq::bqd)>>);
static_assert(
    std::is_same_v<bq::format::bqd::backend::profiles::default_profile, bq::profile::native_t> &&
    bq::format::bqd::backend::profiles::size == 1);

BOOST_AUTO_TEST_SUITE(bqd_error)

BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::format::category<errc>().name()) == "bq.bqd.read");
    BOOST_TEST(std::string_view(bq::format::category<bq::format::bqd::write_errc>().name()) ==
               "bq.bqd.write");
}

BOOST_AUTO_TEST_CASE(invalid_value_has_a_general_message) {
    BOOST_TEST(make_error_code(bq::format::bqd::write_errc::invalid_value).message() ==
               "value cannot be written as bqd");
}

BOOST_AUTO_TEST_CASE(each_code_maps_to_its_condition) {
    BOOST_TEST(matches_only(errc::syntax, condition::syntax));
    BOOST_TEST(matches_only(errc::unexpected_end, condition::syntax));
    BOOST_TEST(matches_only(errc::trailing_data, condition::syntax));
    BOOST_TEST(matches_only(errc::depth_limit, condition::depth_limit));
    BOOST_TEST(matches_only(errc::entry_limit, condition::entry_limit));
    BOOST_TEST(matches_none(std::error_code(99, bq::format::category<errc>())));
    using bq::format::bqd::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
}

// `syntax`: an unknown or unused reserved byte where a lead byte is expected, `}` outside `{`, a
// class byte where it cannot start a Key, a first byte that is not a root lead.
BOOST_AUTO_TEST_CASE_TEMPLATE(syntax_errors, Tree, documents) {
    check_failures<Tree>({
        {"08", errc::syntax, 0},
        {"00 0a 7f", errc::syntax, 2},
        {"5e 01 0b", errc::syntax, 2},
        {"7b 61 0e 7d", errc::syntax, 2},
        {"7b 14", errc::syntax, 1},
        {"5e 01 61 1f", errc::syntax, 3},
        {"7d", errc::syntax, 0},
        {"5e 01 7d", errc::syntax, 2},
        {"7b 5e 01 61 7d 7d", errc::syntax, 5},
        {"7e 61 7d", errc::syntax, 2},
        {"61", errc::syntax, 0},
        {"01 01 61", errc::syntax, 0},
        {"7e 0a", errc::syntax, 1},
        {"7b 7d 7d", errc::syntax, 2},
        {"7e 61 0a 08", errc::syntax, 3},
    });
}

// `unexpected_end`: a field, length or count past the input; `{` without `}`.
BOOST_AUTO_TEST_CASE_TEMPLATE(unexpected_end_errors, Tree, documents) {
    check_failures<Tree>({
        {"60", errc::unexpected_end, 1},
        {"60 03 61 62", errc::unexpected_end, 4},
        {"04 01 00 00", errc::unexpected_end, 4},
        {"05 ff ff ff ff ff ff ff ff 61", errc::unexpected_end, 10},
        {"5e 02 61", errc::unexpected_end, 3},
        {"5e 03 61 62", errc::unexpected_end, 4},
        {"07 00 00 00 00 00 00 00 40", errc::unexpected_end, 9},
        {"5e 01 03 05 00 00 00 00 00 00 00 61", errc::unexpected_end, 12},
        {"11", errc::unexpected_end, 1},
        {"13 00 00", errc::unexpected_end, 3},
        {"7b 61", errc::unexpected_end, 2},
        {"7b 61 7e 62 00 00", errc::unexpected_end, 6},
        {"7e", errc::unexpected_end, 1},
    });
}

// `trailing_data`: non-filler bytes after the root.
BOOST_AUTO_TEST_CASE_TEMPLATE(trailing_data_errors, Tree, documents) {
    check_failures<Tree>({
        {"7e 61 7e 62", errc::trailing_data, 2},
        {"5e 00 0a 7e 62", errc::trailing_data, 3},
        {"7b 7d 00 7b 7d", errc::trailing_data, 3},
        {"7b 7d 11 00", errc::trailing_data, 2},
        {"5e 01 61 7e 62 7e 63", errc::trailing_data, 5},
        {"7b 7d 01 00", errc::trailing_data, 2},
        {"5e 01 61 0a 62", errc::trailing_data, 4},
        {"7b 7d 62", errc::trailing_data, 2},
        {"7e 61 0a 62", errc::trailing_data, 3},
        {"7b 7d 0a 80", errc::trailing_data, 3},
    });
}

// `depth_limit` and `entry_limit`; a limit of `0` means no limit.
BOOST_AUTO_TEST_CASE_TEMPLATE(limits, Tree, documents) {
    auto const read = [](std::string const& data, bq::format::bqd::read_options options = {}) {
        auto result = bq::test::read_direct_and_streamed<Tree>(
            bq::bqd, std::as_bytes(std::span(data)), options);
        bq::test::check_view_matches_read(std::as_bytes(std::span(data)), result, options);
        return result;
    };
    BOOST_TEST(read(nested(64)).has_value());
    auto const deep = read(nested(65));
    BOOST_TEST_REQUIRE(!deep.has_value());
    BOOST_TEST((deep.error().code == errc::depth_limit));
    BOOST_TEST(deep.error().offset == 64u);
    BOOST_TEST(read(nested(200), {.max_depth = 0}).has_value());
    check_failures<Tree>({{"7b 5e 00 7d", errc::depth_limit, 1}}, {.max_depth = 1});
    check_failures<Tree>({{"5e 01 5e 00", errc::depth_limit, 2}}, {.max_depth = 1});

    BOOST_TEST(read(bytes("5e 02 61 0a 62"), {.max_entries = 3}).has_value());
    BOOST_TEST(read(bytes("7b 61 0a 62 7d"), {.max_entries = 3}).has_value());
    BOOST_TEST(read(bytes("7b 61 0a 62 0a 63 7d"), {.max_entries = 0}).has_value());
    check_failures<Tree>(
        {
            {"5e 03 61 0a 62 0a 63", errc::entry_limit, 6},
            {"7b 61 0a 62 0a 63 7d", errc::entry_limit, 5},
            {"5e 01 61 5e 02 62 0a 63", errc::entry_limit, 7},
        },
        {.max_entries = 3});
}

// A counted container reserves at most the Entries left.
BOOST_AUTO_TEST_CASE(a_huge_count_fails_without_a_large_reservation) {
    auto const data = counted_keys(1'000'000);
    auto const input = std::as_bytes(std::span(data));
    bq::format::bqd::read_options const options{.max_entries = 4};

    largest_request tree_resource;
    auto const tree = bq::bqd.read<bq::pmr::doc>(input, options,
                                                 std::pmr::polymorphic_allocator<>(&tree_resource));
    BOOST_TEST_REQUIRE(!tree.has_value());
    BOOST_TEST((tree.error().code == errc::entry_limit));
    BOOST_TEST(tree_resource.bytes < 4096u);

    largest_request view_resource;
    auto const view = bq::bqd.view(input, options, &view_resource);
    BOOST_TEST_REQUIRE(!view.has_value());
    BOOST_TEST((view.error().code == errc::entry_limit));
    BOOST_TEST(view_resource.bytes < 4096u);
}

BOOST_AUTO_TEST_CASE(a_count_up_to_the_entries_left_reads) {
    auto const data = counted_keys(3);
    auto const tree = bq::bqd.read(std::as_bytes(std::span(data)), {.max_entries = 4});
    BOOST_TEST_REQUIRE(tree.has_value());
    BOOST_TEST(tree->children().size() == 3u);
    auto const view = bq::bqd.view(std::as_bytes(std::span(data)), {.max_entries = 4});
    BOOST_TEST_REQUIRE(view.has_value());
    BOOST_TEST(bq::bqd.read(std::as_bytes(std::span(data)), {.max_entries = 0}).has_value());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(payload_alloc_sizes_the_payload_and_returns_its_bytes, Tree,
                              documents) {
    Tree root;
    bq::format::bqd::detail::tree_builder<Tree> builder(root);
    auto* const data = builder.payload_alloc(5);
    std::memcpy(data, "hello", 5);
    BOOST_TEST(root.payload().size() == 5u);
    BOOST_TEST(std::memcmp(root.payload().data(), "hello", 5) == 0);
}

BOOST_AUTO_TEST_CASE(each_read_code_has_its_enumerator_spelling_as_name) {
    using bq::format::bqd::read_errc;
    constexpr std::array<std::pair<read_errc, std::string_view>, 5> expected{{
        {read_errc::syntax, "syntax"},
        {read_errc::unexpected_end, "unexpected_end"},
        {read_errc::trailing_data, "trailing_data"},
        {read_errc::depth_limit, "depth_limit"},
        {read_errc::entry_limit, "entry_limit"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(each_write_code_has_its_enumerator_spelling_as_name) {
    using bq::format::bqd::write_errc;
    constexpr std::array<std::pair<write_errc, std::string_view>, 2> expected{{
        {write_errc::sink_full, "sink_full"},
        {write_errc::invalid_value, "invalid_value"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(categories_are_barraquito_categories) {
    bq::test::check_barraquito_categories<bq::format::bqd::read_errc,
                                          bq::format::bqd::write_errc>();
}

BOOST_AUTO_TEST_SUITE_END()
