#include <bq/format.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/bqz.hpp>
#include <bq/format/bqz/error.hpp>
#include <bq/format/bqz/mux.hpp>
#include <bq/make_tree.hpp>

#include "file_support.hpp"
#include "format_support.hpp"
#include "mux_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <memory_resource>
#include <ranges>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace mux = bq::format::mux;
namespace fid = bq::format::id;
namespace bqz = bq::format::bqz;

using bq::test::content_of;

mux::base const& bqz_base = bq::format::bqz::mux_base();

template <class Tree = bq::doc>
Tree small_document() {
    return bq::make_tree<Tree>({{"name", "bq"}, {"list", {{"", "1"}, {"", "2"}}}});
}

bq::doc deep_document() {
    return bq::make_doc({{"a", {{"b", "c"}}}});
}

bq::doc binary_document() {
    return bq::make_doc({{"k", "\x01\x02\x03\x04"}});
}

// About 300 KiB of text that compresses: more than one 64 KiB block, and acceleration
// changes the output.
bq::doc wordy_document() {
    static char const* const words[] = {"alpha ", "bravo ", "charlie ", "delta ",
                                        "echo ",  "foxtrot ", "golf ",  "hotel "};
    std::string text;
    std::uint32_t state = 12345;
    while (text.size() < 300000) {
        state = state * 1664525u + 1013904223u;
        text += words[state >> 29];
        text += static_cast<char>('a' + (state >> 8) % 26);
    }
    return bq::make_doc({{"text", text}});
}

std::string direct_write(bq::doc const& tree, bqz::write_options const& options = {}) {
    std::vector<std::byte> out;
    auto const result = bq::bqz.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel), options);
    BOOST_TEST_REQUIRE(result.has_value());
    return {reinterpret_cast<char const*>(out.data()), out.size()};
}

std::string bqd_write(bq::doc const& tree) {
    std::vector<std::byte> out;
    auto const result = bq::bqd.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel));
    BOOST_TEST_REQUIRE(result.has_value());
    return {reinterpret_cast<char const*>(out.data()), out.size()};
}

bq::doc settings_of(char const* format, char const* key, char const* value) {
    return bq::make_doc({{format, {{key, value}}}});
}

} // namespace

BOOST_AUTO_TEST_SUITE(bqz_mux)

BOOST_AUTO_TEST_CASE(bqz_is_second_in_the_start_list) {
    auto const registry = bq::format::registry::get();

    BOOST_TEST_REQUIRE(registry.size() > 1u);
    auto at = registry.begin();
    BOOST_TEST((*at == &bq::format::bqd::mux_base()));
    ++at;
    BOOST_TEST((*at == &bqz_base));
}

BOOST_AUTO_TEST_CASE(bqz_detects_bqz_ignoring_case) {
    auto const registry = bq::format::registry::get();

    BOOST_TEST((registry.detect("a.bqz") == &bqz_base));
    BOOST_TEST((registry.detect("a.BQZ") == &bqz_base));
}

BOOST_AUTO_TEST_CASE(the_multiplexer_reads_and_writes_bqz_by_name_as_bytes_and_streams) {
    auto const expected = direct_write(small_document());

    auto const as_bytes = bq::mux.write<std::vector<std::byte>>(small_document(), fid::bqz);
    auto const as_string = bq::mux.write(small_document(), fid::bqz);
    std::ostringstream out;
    bq::mux.write(small_document(), out, fid::bqz);

    BOOST_TEST((std::string(reinterpret_cast<char const*>(as_bytes.data()), as_bytes.size()) ==
                expected));
    BOOST_TEST(as_string == expected);
    BOOST_TEST(out.str() == expected);
    BOOST_TEST((bq::mux.read(as_bytes, fid::bqz) == small_document()));
    BOOST_TEST((bq::mux.read(expected, fid::bqz) == small_document()));
    std::istringstream in(expected);
    BOOST_TEST((bq::mux.read(in, fid::bqz) == small_document()));
}

BOOST_AUTO_TEST_CASE(the_multiplexer_reads_and_writes_bqz_by_extension_and_path) {
    bq::test::scratch_directory const directory;
    for (auto const* name : {"a.bqz", "a.BQZ"}) {
        BOOST_TEST_CONTEXT(name) {
            auto const file = directory.file(name);
            bq::mux.write(small_document(), file);
            BOOST_TEST(content_of(file) == direct_write(small_document()));
            BOOST_TEST((bq::mux.read(file) == small_document()));
            BOOST_TEST((bq::mux.read(file, fid::bqz) == small_document()));
        }
    }
}

BOOST_AUTO_TEST_CASE(the_pmr_multiplexer_reads_and_writes_bqz_by_name_and_by_extension) {
    std::pmr::monotonic_buffer_resource arena;
    auto const source = small_document<bq::pmr::doc>();
    bq::test::scratch_directory const directory;
    auto const file = directory.file("a.bqz");
    auto const expected = direct_write(small_document());

    auto const written = bq::pmr::mux.write<std::string>(source, fid::bqz);
    std::ostringstream out;
    bq::pmr::mux.write(source, out, fid::bqz);
    bq::pmr::mux.write(source, file);

    BOOST_TEST(written == expected);
    BOOST_TEST(out.str() == expected);
    BOOST_TEST(content_of(file) == expected);
    std::istringstream in(expected);
    auto const by_name = bq::pmr::mux.read(written, fid::bqz, &arena);
    auto const by_stream = bq::pmr::mux.read(in, fid::bqz, &arena);
    auto const by_extension = bq::pmr::mux.read(file, &arena);
    BOOST_TEST((by_name == source));
    BOOST_TEST((by_stream == source));
    BOOST_TEST((by_extension == source));
    BOOST_TEST(by_name.get_allocator().resource() == &arena);
    BOOST_TEST(by_extension.get_allocator().resource() == &arena);
}

BOOST_AUTO_TEST_CASE(each_read_settings_key_reaches_its_option) {
    auto const read_failure = [](std::string const& input, char const* key, char const* value) {
        return bq::test::mux_failure(
            [&] { bq::mux.read(input, fid::bqz, {}, settings_of("bqz", key, value)); });
    };

    auto const deep = read_failure(direct_write(deep_document()), "max_depth", "1");
    BOOST_TEST_REQUIRE(deep.has_value());
    BOOST_TEST((deep->code == bqz::read_errc::depth_limit));
    BOOST_TEST((deep->format == &bqz_base));

    auto const wide = read_failure(direct_write(small_document()), "max_entries", "2");
    BOOST_TEST_REQUIRE(wide.has_value());
    BOOST_TEST((wide->code == bqz::read_errc::entry_limit));

    auto const large = read_failure(direct_write(small_document()), "max_size", "4");
    BOOST_TEST_REQUIRE(large.has_value());
    BOOST_TEST((large->code == bqz::read_errc::size_limit));

    for (auto const* key : {"max_depth", "max_entries", "max_size"}) {
        BOOST_TEST_CONTEXT(key) {
            BOOST_TEST(!read_failure(direct_write(small_document()), key, "0").has_value());
        }
    }
}

BOOST_AUTO_TEST_CASE(each_write_settings_key_reaches_its_option) {
    auto const written_with = [](bq::doc const& tree, char const* key, char const* value) {
        return bq::mux.write(tree, fid::bqz, {}, settings_of("bqz", key, value));
    };

    BOOST_TEST(written_with(binary_document(), "max_alignment", "1") ==
               direct_write(binary_document(), {.max_alignment = 1}));
    BOOST_TEST(written_with(binary_document(), "max_alignment", "1") !=
               direct_write(binary_document()));

    auto const short_keys = bq::make_doc({{"k", "v"}});
    BOOST_TEST(written_with(short_keys, "max_run", "0") ==
               direct_write(short_keys, {.max_run = 0}));
    BOOST_TEST(written_with(short_keys, "max_run", "0") != direct_write(short_keys));

    auto const wordy = wordy_document();
    BOOST_TEST(written_with(wordy, "acceleration", "65537") ==
               direct_write(wordy, {.acceleration = 65537}));
    BOOST_TEST(written_with(wordy, "acceleration", "65537") != direct_write(wordy));

    BOOST_TEST(written_with(wordy, "block_size", "65536") ==
               direct_write(wordy, {.block_size = 65536}));
    BOOST_TEST(written_with(wordy, "block_size", "65536") != direct_write(wordy));

    BOOST_TEST(written_with(wordy, "content_checksum", "true") ==
               direct_write(wordy, {.content_checksum = true}));
    BOOST_TEST(written_with(wordy, "content_checksum", "true") != direct_write(wordy));
    BOOST_TEST(written_with(wordy, "content_checksum", "false") == direct_write(wordy));
}

BOOST_AUTO_TEST_CASE(threads_is_one_key_that_both_sides_decode) {
    auto const input = direct_write(small_document());

    for (auto const* value : {"0", "1", "4"}) {
        BOOST_TEST_CONTEXT(value) {
            auto const settings = settings_of("bqz", "threads", value);
            BOOST_TEST((bq::mux.read(input, fid::bqz, {}, settings) == small_document()));
            BOOST_TEST(bq::mux.write(small_document(), fid::bqz, {}, settings) == input);
        }
    }

    auto const invalid = settings_of("bqz", "threads", "many");
    auto const on_read =
        bq::test::mux_failure([&] { bq::mux.read(input, fid::bqz, {}, invalid); });
    auto const on_write =
        bq::test::mux_failure([&] { bq::mux.write(small_document(), fid::bqz, {}, invalid); });
    for (auto const& failure : {on_read, on_write}) {
        BOOST_TEST_REQUIRE(failure.has_value());
        BOOST_TEST((failure->code == mux::errc::invalid_setting));
        BOOST_TEST((failure->format == &bqz_base));
    }
}

BOOST_AUTO_TEST_CASE(bqd_settings_do_not_affect_bqz_and_the_reverse) {
    auto const bqz_input = direct_write(deep_document());
    auto const bqd_input = bqd_write(deep_document());

    auto const bqd_limit = settings_of("bqd", "max_depth", "1");
    auto const bqz_limit = settings_of("bqz", "max_depth", "1");
    BOOST_TEST((bq::mux.read(bqz_input, fid::bqz, {}, bqd_limit) == deep_document()));
    BOOST_TEST((bq::mux.read(bqd_input, fid::bqd, {}, bqz_limit) == deep_document()));

    BOOST_TEST(bq::mux.write(binary_document(), fid::bqz, {},
                             settings_of("bqd", "max_alignment", "1")) ==
               direct_write(binary_document()));
    BOOST_TEST(bq::mux.write(binary_document(), fid::bqd, {},
                             settings_of("bqz", "max_alignment", "1")) ==
               bqd_write(binary_document()));
}

BOOST_AUTO_TEST_CASE(an_unknown_bqz_key_fails_with_unknown_setting) {
    auto const unknown = bq::test::mux_failure([&] {
        bq::mux.read(direct_write(small_document()), fid::bqz, {},
                     settings_of("bqz", "indent", "2"));
    });
    BOOST_TEST_REQUIRE(unknown.has_value());
    BOOST_TEST((unknown->code == mux::errc::unknown_setting));
    BOOST_TEST((unknown->format == &bqz_base));
}

BOOST_AUTO_TEST_CASE(an_invalid_acceleration_or_block_size_fails_at_write_time_with_an_empty_sink) {
    struct invalid {
        char const* key;
        char const* value;
    };
    for (auto const& [key, value] : {invalid{"acceleration", "0"}, invalid{"acceleration", "65538"},
                                     invalid{"block_size", "0"}, invalid{"block_size", "131072"}}) {
        BOOST_TEST_CONTEXT(key << " = " << value) {
            auto const settings = settings_of("bqz", key, value);
            std::string out;
            std::ostringstream stream;

            auto const to_string = bq::test::mux_failure(
                [&] { bq::mux.write(small_document(), out, fid::bqz, {}, settings); });
            auto const to_stream = bq::test::mux_failure(
                [&] { bq::mux.write(small_document(), stream, fid::bqz, {}, settings); });

            for (auto const& failure : {to_string, to_stream}) {
                BOOST_TEST_REQUIRE(failure.has_value());
                BOOST_TEST((failure->code == bqz::write_errc::invalid_option));
                BOOST_TEST(failure->offset == 0u);
                BOOST_TEST((failure->format == &bqz_base));
            }
            BOOST_TEST(out.empty());
            BOOST_TEST(stream.str().empty());
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
