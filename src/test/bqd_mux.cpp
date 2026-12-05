#include <bq/format.hpp>
#include <bq/format/bqd/error.hpp>
#include <bq/format/bqd/mux.hpp>
#include <bq/make_tree.hpp>

#include "arena_support.hpp"
#include "bqd_support.hpp"
#include "file_support.hpp"
#include "format_support.hpp"
#include "mux_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory_resource>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace mux = bq::format::mux;

namespace fid = bq::format::id;

using bq::test::bqd;

mux::base const& bqd_base = bq::format::bqd::mux_base();

template <class Tree = bq::doc>
Tree small_document() {
    return bq::make_tree<Tree>({{"name", "bq"}, {"list", {{"", "1"}, {"", "2"}}}});
}

std::string content_of(std::filesystem::path const& file) {
    std::ifstream in(file, std::ios_base::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string const small_bytes = bqd("^<02>name~bq<00>list^<02>~1~2");

} // namespace

BOOST_AUTO_TEST_SUITE(bqd_mux)

BOOST_AUTO_TEST_CASE(bqd_is_first_in_the_start_list) {
    auto const registry = bq::format::registry::get();

    BOOST_TEST_REQUIRE(registry.size() > 0u);
    BOOST_TEST((*registry.begin() == &bqd_base));
}

BOOST_AUTO_TEST_CASE(bqd_and_bqdoc_detect_bqd_ignoring_case) {
    auto const registry = bq::format::registry::get();

    BOOST_TEST((registry.detect("a.bqd") == &bqd_base));
    BOOST_TEST((registry.detect("a.BQDOC") == &bqd_base));
}

BOOST_AUTO_TEST_CASE(the_multiplexer_reads_and_writes_bqd_by_name) {
    auto const written = bq::mux.write<std::vector<std::byte>>(small_document(), fid::bqd);

    BOOST_TEST((std::string(reinterpret_cast<char const*>(written.data()), written.size()) ==
                small_bytes));
    BOOST_TEST((bq::mux.read(written, fid::bqd) == small_document()));
    BOOST_TEST((bq::mux.read(small_bytes, fid::bqd) == small_document()));
}

BOOST_AUTO_TEST_CASE(the_multiplexer_reads_and_writes_bqd_by_extension) {
    bq::test::scratch_directory const directory;
    for (auto const* name : {"a.bqd", "a.BQDOC"}) {
        BOOST_TEST_CONTEXT(name) {
            auto const file = directory.file(name);
            bq::mux.write(small_document(), file);
            BOOST_TEST(content_of(file) == small_bytes);
            BOOST_TEST((bq::mux.read(file) == small_document()));
        }
    }
}

BOOST_AUTO_TEST_CASE(the_pmr_multiplexer_reads_and_writes_bqd_by_name_and_by_extension) {
    std::pmr::monotonic_buffer_resource arena;
    auto const source = small_document<bq::pmr::doc>();
    bq::test::scratch_directory const directory;
    auto const file = directory.file("a.bqd");

    auto const written = bq::pmr::mux.write<std::string>(source, fid::bqd);
    bq::pmr::mux.write(source, file);

    BOOST_TEST(written == small_bytes);
    BOOST_TEST(content_of(file) == small_bytes);
    auto const by_name = bq::pmr::mux.read(written, fid::bqd, &arena);
    auto const by_extension = bq::pmr::mux.read(file, &arena);
    BOOST_TEST((by_name == source));
    BOOST_TEST((by_extension == source));
    BOOST_TEST(by_name.get_allocator().resource() == &arena);
    BOOST_TEST(by_extension.get_allocator().resource() == &arena);
}

BOOST_AUTO_TEST_CASE(a_pmr_multiplexer_read_by_name_keeps_the_document_in_the_arena) {
    auto const input = bq::mux.write<std::vector<std::byte>>(bq::test::sample(), fid::bqd);
    bq::test::arena arena;
    (void)bq::pmr::mux.read(input, fid::bqd, arena.allocator());
    auto const tree =
        arena.reach([&] { return bq::pmr::mux.read(input, fid::bqd, arena.allocator()); },
                    bq::test::transient_heap::allowed);
    bq::test::check_sample(tree, &arena.resource);
}

BOOST_AUTO_TEST_CASE(a_pmr_multiplexer_read_by_extension_keeps_the_document_in_the_arena) {
    bq::test::scratch_directory const directory;
    auto const file = directory.file("in.bqd");
    bq::mux.write(bq::test::sample(), file);
    bq::test::arena arena;
    (void)bq::pmr::mux.read(file, arena.allocator());
    auto const tree = arena.reach([&] { return bq::pmr::mux.read(file, arena.allocator()); },
                                  bq::test::transient_heap::allowed);
    bq::test::check_sample(tree, &arena.resource);
}

BOOST_AUTO_TEST_CASE(each_settings_key_reaches_its_option) {
    auto const settings_of = [](char const* key, char const* value) {
        return bq::make_doc({{"bqd", {{key, value}}}});
    };
    auto const read_failure = [&](std::string const& input, char const* key) {
        return bq::test::mux_failure(
            [&] { bq::mux.read(input, fid::bqd, {}, settings_of(key, "1")); });
    };
    auto const written_with = [&](bq::doc const& tree, char const* key, char const* value) {
        return bq::mux.write(tree, fid::bqd, {}, settings_of(key, value));
    };

    auto const deep = read_failure(bqd("^<01>a^<01>b~c"), "max_depth");
    BOOST_TEST_REQUIRE(deep.has_value());
    BOOST_TEST((deep->code == bq::format::bqd::read_errc::depth_limit));
    auto const wide = read_failure(bqd("^<02>a~1<00>b~2"), "max_entries");
    BOOST_TEST_REQUIRE(wide.has_value());
    BOOST_TEST((wide->code == bq::format::bqd::read_errc::entry_limit));

    auto const binary = bq::make_doc({{"k", "\x01\x02\x03\x04"}});
    BOOST_TEST(bq::mux.write(binary, fid::bqd) == bqd("^<01>k<00 00 00>`<04 01 02 03 04>"));
    BOOST_TEST(written_with(binary, "max_alignment", "1") == bqd("^<01>k`<04 01 02 03 04>"));
    BOOST_TEST(written_with(bq::make_doc({{"k", "v"}}), "max_run", "0") ==
               bqd("^<01><01 01>k`<01>v"));
}

BOOST_AUTO_TEST_CASE(an_unknown_key_and_a_payload_on_the_settings_fail_as_for_other_formats) {
    auto const unknown = bq::test::mux_failure([&] {
        bq::mux.read(small_bytes, fid::bqd, {}, bq::make_doc({{"bqd", {{"indent", "2"}}}}));
    });
    auto const payload = bq::test::mux_failure(
        [&] { bq::mux.write(small_document(), fid::bqd, {}, bq::make_doc({{"bqd", "1"}})); });

    BOOST_TEST_REQUIRE(unknown.has_value());
    BOOST_TEST((unknown->code == mux::errc::unknown_setting));
    BOOST_TEST((unknown->format == &bqd_base));
    BOOST_TEST_REQUIRE(unknown->setting != nullptr);
    BOOST_TEST((*unknown->setting == bq::make_doc({{"bqd", {{"indent", "2"}}}})));
    BOOST_TEST_REQUIRE(payload.has_value());
    BOOST_TEST((payload->code == mux::errc::invalid_setting));
    BOOST_TEST_REQUIRE(payload->setting != nullptr);
    BOOST_TEST((*payload->setting == bq::make_doc({{"bqd", "1"}})));
}

BOOST_AUTO_TEST_CASE(an_invalid_max_alignment_fails_at_write_time_with_an_empty_sink) {
    for (auto const* value : {"0", "3", "8192"}) {
        BOOST_TEST_CONTEXT(value) {
            auto const settings = bq::make_doc({{"bqd", {{"max_alignment", value}}}});
            std::string out;
            std::ostringstream stream;

            auto const to_string = bq::test::mux_failure(
                [&] { bq::mux.write(small_document(), out, fid::bqd, {}, settings); });
            auto const to_stream = bq::test::mux_failure(
                [&] { bq::mux.write(small_document(), stream, fid::bqd, {}, settings); });

            for (auto const& failure : {to_string, to_stream}) {
                BOOST_TEST_REQUIRE(failure.has_value());
                BOOST_TEST((failure->code == bq::format::bqd::write_errc::invalid_value));
                BOOST_TEST((failure->format == &bqd_base));
            }
            BOOST_TEST(out.empty());
            BOOST_TEST(stream.str().empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(each_error_reaches_the_caller_through_the_multiplexer) {
    using bq::format::bqd::read_errc;
    struct malformed {
        std::string input;
        read_errc code;
        std::size_t offset;
        bq::doc settings{};
    };
    for (auto const& [input, code, offset, settings] : {
             malformed{bqd("<08>"), read_errc::syntax, 0},
             malformed{bqd("`"), read_errc::unexpected_end, 1},
             malformed{bqd("~a~b"), read_errc::trailing_data, 2},
             malformed{std::string(65, '{') + std::string(65, '}'), read_errc::depth_limit, 64},
             malformed{bqd("{a~1<00>b~2}"), read_errc::entry_limit, 5,
                       bq::make_doc({{"bqd", {{"max_entries", "2"}}}})},
         }) {
        BOOST_TEST_CONTEXT(input) {
            auto const failure =
                bq::test::mux_failure([&] { bq::mux.read(input, fid::bqd, {}, settings); });
            BOOST_TEST_REQUIRE(failure.has_value());
            BOOST_TEST((failure->code == code));
            BOOST_TEST(failure->offset == offset);
            BOOST_TEST((failure->format == &bqd_base));
        }
    }

    bq::test::limited_streambuf full(3);
    auto const sink_full =
        bq::test::mux_failure([&] { bq::mux.write(small_document(), full, fid::bqd); });
    BOOST_TEST_REQUIRE(sink_full.has_value());
    BOOST_TEST((sink_full->code == bq::format::bqd::write_errc::sink_full));
    BOOST_TEST(sink_full->offset == 3u);
    BOOST_TEST(full.text() == small_bytes.substr(0, 3));
}

BOOST_AUTO_TEST_SUITE_END()
