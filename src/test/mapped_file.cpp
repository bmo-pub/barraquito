#include <bq/mapped_file.hpp>

#if BQ_FORMAT_JSON
#include <bq/format.hpp>
#include <bq/make_tree.hpp>
#endif

#include "file_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

#if !defined(_WIN32)
#include <sys/stat.h>
#endif

namespace {

namespace fs = std::filesystem;

using bq::test::scratch_directory;

static_assert(std::ranges::contiguous_range<bq::mapped_file const>);
static_assert(std::ranges::sized_range<bq::mapped_file const>);
static_assert(std::is_same_v<std::ranges::range_value_t<bq::mapped_file const>, std::byte>);
static_assert(std::is_nothrow_move_constructible_v<bq::mapped_file>);
static_assert(std::is_nothrow_move_assignable_v<bq::mapped_file>);
static_assert(!std::is_copy_constructible_v<bq::mapped_file>);
static_assert(!std::is_copy_assignable_v<bq::mapped_file>);

std::string_view text_of(bq::mapped_file const& file) {
    return {reinterpret_cast<char const*>(file.data()), file.size()};
}

// Bytes that differ from their neighbours, so a shifted view does not compare equal.
std::string numbered_text(std::size_t size) {
    std::string text;
    for (std::size_t index = 0; text.size() < size; ++index) {
        text += std::to_string(index) + ',';
    }
    text.resize(size);
    return text;
}

#if defined(__linux__)
// The number of mappings of `file` in this process.
int mappings_of(fs::path const& file) {
    std::ifstream maps("/proc/self/maps");
    int count = 0;
    for (std::string line; std::getline(maps, line);) {
        if (line.ends_with(" " + file.string())) {
            ++count;
        }
    }
    return count;
}
#endif

} // namespace

BOOST_AUTO_TEST_SUITE(mapped_file)

BOOST_AUTO_TEST_CASE(a_regular_file_maps_its_bytes) {
    scratch_directory const directory;
    auto const file = directory.write("a.txt", "hello, mapped world");

    bq::mapped_file const mapped(file);

    BOOST_TEST(text_of(mapped) == "hello, mapped world");
    BOOST_TEST(!mapped.empty());
    BOOST_TEST(mapped.begin() == mapped.data());
    BOOST_TEST(mapped.end() == mapped.data() + mapped.size());
    BOOST_TEST(mapped.bytes().data() == mapped.data());
    BOOST_TEST(mapped.bytes().size() == mapped.size());
}

BOOST_AUTO_TEST_CASE(an_empty_file_is_an_empty_mapping) {
    scratch_directory const directory;
    auto const file = directory.write("empty.txt", "");

    bq::mapped_file const mapped(file);

    BOOST_TEST(mapped.empty());
    BOOST_TEST(mapped.size() == 0u);
    BOOST_TEST(mapped.begin() == mapped.end());
}

BOOST_AUTO_TEST_CASE(an_unaligned_offset_maps_from_that_byte) {
    scratch_directory const directory;
    auto const content = numbered_text(100'000);
    auto const file = directory.write("numbers.txt", content);

    bq::mapped_file const mapped(file, 70'001, 12'345);

    BOOST_TEST(text_of(mapped) == std::string_view(content).substr(70'001, 12'345));
}

BOOST_AUTO_TEST_CASE(a_length_past_the_end_is_cut_at_the_end) {
    scratch_directory const directory;
    auto const content = numbered_text(5'000);
    auto const file = directory.write("numbers.txt", content);

    bq::mapped_file const mapped(file, 4'999 - 9, 1'000);

    BOOST_TEST(text_of(mapped) == std::string_view(content).substr(4'990));
    BOOST_TEST(text_of(bq::mapped_file(file, 17)) == std::string_view(content).substr(17));
}

BOOST_AUTO_TEST_CASE(an_offset_at_the_end_or_a_zero_length_is_an_empty_mapping) {
    scratch_directory const directory;
    auto const file = directory.write("a.txt", "0123456789");

    BOOST_TEST(bq::mapped_file(file, 10).empty());
    BOOST_TEST(bq::mapped_file(file, 3, 0).empty());
}

BOOST_AUTO_TEST_CASE(an_offset_past_the_end_is_an_invalid_argument) {
    scratch_directory const directory;
    auto const file = directory.write("a.txt", "0123456789");
    std::error_code error;

    bq::mapped_file const mapped(file, 11, error);

    BOOST_TEST((error == std::errc::invalid_argument));
    BOOST_TEST(mapped.empty());
}

BOOST_AUTO_TEST_CASE(a_directory_is_an_error) {
    scratch_directory const directory;
    std::error_code error;

    bq::mapped_file const mapped(directory.path(), error);

    BOOST_TEST((error == std::errc::is_a_directory));
    BOOST_TEST(mapped.empty());
}

#if !defined(_WIN32)
BOOST_AUTO_TEST_CASE(a_fifo_is_not_supported_and_does_not_block) {
    scratch_directory const directory;
    auto const file = directory.file("pipe");
    BOOST_TEST_REQUIRE(::mkfifo(file.c_str(), 0600) == 0);
    std::error_code error;

    bq::mapped_file const mapped(file, error);

    BOOST_TEST((error == std::errc::not_supported));
    BOOST_TEST(mapped.empty());
}
#endif

BOOST_AUTO_TEST_CASE(a_missing_file_is_an_error) {
    scratch_directory const directory;
    std::error_code error;

    bq::mapped_file const mapped(directory.file("missing.txt"), error);

    BOOST_TEST((error == std::errc::no_such_file_or_directory));
    BOOST_TEST(mapped.empty());
}

BOOST_AUTO_TEST_CASE(the_throwing_form_throws_a_filesystem_error_with_the_path_and_code) {
    scratch_directory const directory;
    auto const file = directory.file("missing.txt");

    try {
        bq::mapped_file const mapped(file);
        BOOST_FAIL("no exception");
    } catch (fs::filesystem_error const& failure) {
        BOOST_TEST(failure.path1() == file);
        BOOST_TEST((failure.code() == std::errc::no_such_file_or_directory));
        BOOST_TEST(std::string_view(failure.what()).find("bq::mapped_file") !=
                   std::string_view::npos);
    }
}

BOOST_AUTO_TEST_CASE(the_error_code_forms_clear_the_code_on_success) {
    scratch_directory const directory;
    auto const file = directory.write("a.txt", "0123456789");
    auto error = std::make_error_code(std::errc::io_error);

    BOOST_TEST(text_of(bq::mapped_file(file, error)) == "0123456789");
    BOOST_TEST(!error);

    error = std::make_error_code(std::errc::io_error);
    BOOST_TEST(text_of(bq::mapped_file(file, 4, error)) == "456789");
    BOOST_TEST(!error);

    error = std::make_error_code(std::errc::io_error);
    BOOST_TEST(text_of(bq::mapped_file(file, 4, 2, error)) == "45");
    BOOST_TEST(!error);
}

BOOST_AUTO_TEST_CASE(a_default_constructed_mapping_is_empty) {
    bq::mapped_file const mapped;

    BOOST_TEST(mapped.empty());
    BOOST_TEST(mapped.bytes().empty());
}

BOOST_AUTO_TEST_CASE(move_construction_takes_the_mapping) {
    scratch_directory const directory;
    auto const file = directory.write("a.txt", "0123456789");
    bq::mapped_file source(file);

    bq::mapped_file const target(std::move(source));

    BOOST_TEST(text_of(target) == "0123456789");
    BOOST_TEST(source.empty());
#if defined(__linux__)
    BOOST_TEST(mappings_of(file) == 1);
#endif
}

BOOST_AUTO_TEST_CASE(move_assignment_releases_the_old_mapping) {
    scratch_directory const directory;
    auto const old_file = directory.write("old.txt", "old bytes");
    auto const new_file = directory.write("new.txt", "new bytes");
    bq::mapped_file target(old_file);
    bq::mapped_file source(new_file);

    target = std::move(source);

    BOOST_TEST(text_of(target) == "new bytes");
    BOOST_TEST(source.empty());
#if defined(__linux__)
    BOOST_TEST(mappings_of(old_file) == 0);
    BOOST_TEST(mappings_of(new_file) == 1);
#endif
}

#if defined(__linux__)
BOOST_AUTO_TEST_CASE(destruction_releases_the_mapping) {
    scratch_directory const directory;
    auto const file = directory.write("a.txt", "0123456789");
    {
        bq::mapped_file const mapped(file);
        BOOST_TEST(mappings_of(file) == 1);
    }
    BOOST_TEST(mappings_of(file) == 0);
}
#endif

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(the_multiplexer_reads_a_mapping_as_bytes) {
    scratch_directory const directory;
    auto const file = directory.write("a.json", R"({"a": "1"})");

    BOOST_TEST(
        (bq::mux.read(bq::mapped_file(file), bq::format::id::json) == bq::make_doc({{"a", "1"}})));
}
#endif

BOOST_AUTO_TEST_SUITE_END()
