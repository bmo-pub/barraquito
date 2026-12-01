#include <bq/format.hpp>
#include <bq/make_tree.hpp>

#include "mux_support.hpp"

#include "file_support.hpp"

#include <boost/test/unit_test.hpp>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

namespace fmt = bq::format;
namespace fid = bq::format::id;
namespace mux = bq::format::mux;
namespace fs = std::filesystem;

using namespace std::string_view_literals;

using bq::test::mux_failure;
using bq::test::scratch_directory;

std::string content_of(fs::path const& file) {
    std::ifstream in(file, std::ios_base::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

constexpr std::size_t mebibyte = std::size_t(1) << 20;

// A JSON object of `size` bytes: long values, padded with trailing spaces.
std::string large_json(std::size_t size) {
    std::string text = "{";
    for (int entry = 0; text.size() + 20'000 < size; ++entry) {
        text += std::format(R"({}"k{}": "{}")", entry == 0 ? "" : ", ", entry,
                            std::string(16'000, static_cast<char>('a' + entry % 26)));
    }
    text += '}';
    text.resize(size, ' ');
    return text;
}

// The Document, or the error code, that `call` gives.
template <class Call>
std::variant<bq::doc, std::error_code> outcome(Call&& call) {
    try {
        return call();
    } catch (fmt::exception const& failure) {
        return failure.code();
    }
}

} // namespace

template <class... Args>
concept mux_reads = requires(decltype(bq::mux) const& multiplexer, Args&&... args) {
    multiplexer.read(std::forward<Args>(args)...);
};

template <class... Args>
concept mux_writes =
    requires(decltype(bq::mux) const& multiplexer, bq::doc const& tree, Args&&... args) {
        multiplexer.write(tree, std::forward<Args>(args)...);
    };

static_assert(mux_reads<fs::path const&>);
static_assert(mux_reads<fs::path&, fmt::format_id, fmt::profile_id, bq::doc const&>);
static_assert(mux_writes<fs::path const&>);
static_assert(mux_writes<fs::path&, mux::base const&, fmt::profile_id, bq::doc const&>);
static_assert(!mux_reads<decltype("config.json")>);
static_assert(!mux_reads<std::string const&>);
static_assert(!mux_reads<std::u8string const&, fmt::format_id>);
static_assert(!mux_writes<decltype("out.json")>);
static_assert(!mux_writes<decltype("out.json"), fmt::format_id>);
static_assert(!mux_writes<std::string const&, fmt::format_id>);
static_assert(!mux_writes<std::u8string const&>);

BOOST_AUTO_TEST_SUITE(mux_path)

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_small_file_reads_by_identifier) {
    scratch_directory const directory;
    auto const file = directory.write("data.txt", R"({"a": "1"})");

    BOOST_TEST((bq::mux.read(file, fid::json) == bq::make_doc({{"a", "1"}})));
}
#endif

BOOST_AUTO_TEST_CASE(a_missing_file_is_an_io_error_with_the_name) {
    scratch_directory const directory;
    auto const file = directory.file("missing.json");
    std::string const name(reinterpret_cast<char const*>(file.u8string().c_str()));

    std::string message;
    std::error_code code;
    try {
        bq::mux.read(file, fid::json);
    } catch (fmt::exception const& failure) {
        message = failure.what();
        code = failure.code();
        BOOST_TEST(failure.error().name == name);
    }

    BOOST_TEST((code == std::errc::no_such_file_or_directory));
    BOOST_TEST((code.category() == std::system_category()));
    BOOST_TEST(message.starts_with(name + ": "));
}

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_path_read_detects_the_format_from_the_last_extension) {
    scratch_directory const directory;
    auto const file = directory.write("a.tar.JSON", R"({"a": "1"})");

    BOOST_TEST((bq::mux.read(file) == bq::make_doc({{"a", "1"}})));
}

BOOST_AUTO_TEST_CASE(a_profile_after_detection_is_looked_up_in_the_detected_format_before_io) {
    scratch_directory const directory;

    auto const failure = mux_failure([&] {
        bq::mux.read(directory.file("missing.json"), fid::detect, fmt::profile_id("nope"sv));
    });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == mux::errc::unknown_profile));
    BOOST_TEST((failure->format == &bq::format::json::mux_base()));
    BOOST_TEST(failure->name.empty());
}
#endif

BOOST_AUTO_TEST_CASE(a_path_without_a_known_extension_is_undetected_before_io) {
    scratch_directory const directory;

    for (auto const* name : {"x.yaml.bak", ".json", "noextension"}) {
        BOOST_TEST_CONTEXT(name) {
            auto const failure = mux_failure([&] { bq::mux.read(directory.file(name)); });
            BOOST_TEST_REQUIRE(failure.has_value());
            BOOST_TEST((failure->code == mux::errc::undetected_format));
            BOOST_TEST(failure->name.empty());
        }
    }
}

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(files_of_one_mebibyte_or_more_read_as_the_same_document) {
    scratch_directory const directory;

    for (auto const size : {mebibyte - 1, mebibyte, 3 * mebibyte + 1}) {
        BOOST_TEST_CONTEXT(size) {
            auto const text = large_json(size);
            auto const file = directory.write("large.json", text);
            BOOST_TEST_REQUIRE(fs::file_size(file) == size);

            BOOST_TEST((bq::mux.read(file) == bq::mux.read(std::string_view(text), fid::json)));
        }
    }
}
#endif

BOOST_AUTO_TEST_CASE(an_empty_file_is_empty_input_for_every_format) {
    scratch_directory const directory;
    auto const file = directory.write("empty", "");

    for (auto const& [format, document] : bq::test::built_formats()) {
        BOOST_TEST_CONTEXT(format.name()) {
            auto const from_file = outcome([&] { return bq::mux.read(file, format); });
            auto const from_view = outcome([&] { return bq::mux.read(""sv, format); });
            BOOST_TEST((from_file == from_view));
        }
    }
}

#if BQ_FORMAT_JSON && !defined(_WIN32)
BOOST_AUTO_TEST_CASE(a_fifo_reads_to_its_end) {
    scratch_directory const directory;
    auto const file = directory.file("pipe.json");
    BOOST_TEST_REQUIRE(::mkfifo(file.c_str(), 0600) == 0);

    std::thread writer([&] { std::ofstream(file, std::ios_base::binary) << R"({"a": "1"})"; });
    auto const document = outcome([&] { return bq::mux.read(file); });
    writer.join();

    BOOST_TEST((document == std::variant<bq::doc, std::error_code>(bq::make_doc({{"a", "1"}}))));
}

BOOST_AUTO_TEST_CASE(a_fifo_whose_writer_opens_after_the_read_starts_reads_to_its_end) {
    scratch_directory const directory;
    auto const file = directory.file("pipe.json");
    BOOST_TEST_REQUIRE(::mkfifo(file.c_str(), 0600) == 0);

    std::thread writer([&] {
        // `ENXIO` until the read opens the FIFO.
        auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        int descriptor = -1;
        while ((descriptor = ::open(file.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC)) < 0) {
            if (std::chrono::steady_clock::now() > deadline) {
                return;
            }
            std::this_thread::yield();
        }
        ::fcntl(descriptor, F_SETFL, ::fcntl(descriptor, F_GETFL) & ~O_NONBLOCK);
        constexpr auto text = R"({"a": "1"})"sv;
        [[maybe_unused]] auto const written = ::write(descriptor, text.data(), text.size());
        ::close(descriptor);
    });
    auto const document = outcome([&] { return bq::mux.read(file); });
    writer.join();

    BOOST_TEST((document == std::variant<bq::doc, std::error_code>(bq::make_doc({{"a", "1"}}))));
}
#endif

BOOST_AUTO_TEST_CASE(every_format_round_trips_through_a_path_with_each_profile_by_identifier) {
    scratch_directory const directory;
    auto const file = directory.file("data.bin");

    for (auto const& [format, document] : bq::test::built_formats()) {
        fmt::format_id const id(format.name());
        for (auto const* profile : format.profiles()) {
            BOOST_TEST_CONTEXT(format.name() << ", " << profile->name()) {
                bq::mux.write(document, file, id, *profile);
                BOOST_TEST((content_of(file) == bq::mux.write(document, id, *profile)));
                BOOST_TEST((bq::mux.read(file, id, *profile) == document));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(every_format_round_trips_through_a_path_by_detection) {
    scratch_directory const directory;

    for (auto const& [format, document] : bq::test::built_formats()) {
        for (auto const extension : format.extensions()) {
            BOOST_TEST_CONTEXT(format.name() << ", " << extension) {
                auto const file = directory.file(std::format("data.{}", extension));
                bq::mux.write(document, file);
                BOOST_TEST((bq::mux.read(file, format) == document));
                BOOST_TEST((bq::mux.read(file) == document));
            }
        }
    }
}

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_path_sink_truncates_an_existing_file) {
    scratch_directory const directory;
    auto const file = directory.write("data.json", std::string(100, 'x'));

    bq::mux.write(bq::make_doc({{"a", "1"}}), file);

    BOOST_TEST(content_of(file) == bq::mux.write(bq::make_doc({{"a", "1"}}), fid::json));
}
#endif

BOOST_AUTO_TEST_CASE(resolution_and_settings_errors_leave_an_existing_sink_file_unchanged) {
    scratch_directory const directory;
    auto const kept = directory.write("data.json", "kept");
    auto const undetectable = directory.write("data.unknown", "kept");
    auto const tree = bq::make_doc({{"a", "1"}});
    auto const bad_settings = bq::make_doc({{"json", {{"no_such_setting", "1"}}}});

    auto const failures = {
        mux_failure([&] { bq::mux.write(tree, undetectable); }),
        mux_failure([&] { bq::mux.write(tree, kept, fmt::format_id("nope"sv)); }),
        mux_failure([&] { bq::mux.write(tree, kept, fid::detect, fmt::profile_id("nope"sv)); }),
        mux_failure([&] { bq::mux.write(tree, kept, fid::json, {}, bad_settings); }),
    };
    auto const expected = {mux::errc::undetected_format, mux::errc::unknown_format,
                           mux::errc::unknown_profile, mux::errc::unknown_setting};

    auto code = expected.begin();
    for (auto const& failure : failures) {
        BOOST_TEST_REQUIRE(failure.has_value());
        BOOST_TEST((failure->code == *code++));
        BOOST_TEST(failure->name.empty());
    }
    BOOST_TEST(content_of(kept) == "kept");
    BOOST_TEST(content_of(undetectable) == "kept");
}

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_failed_close_is_an_io_error_with_the_system_code) {
    fs::path const full("/dev/full");
    if (!fs::exists(full)) {
        return;
    }

    auto const failure =
        mux_failure([&] { bq::mux.write(bq::make_doc({{"a", "1"}}), full, fid::json); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == std::errc::no_space_on_device));
    BOOST_TEST((failure->code.category() == std::system_category()));
    BOOST_TEST(failure->name == "/dev/full");
}

BOOST_AUTO_TEST_CASE(a_sink_that_cannot_be_opened_is_an_io_error_with_the_name) {
    scratch_directory const directory;
    auto const file = directory.file("missing_directory/data.json");

    auto const failure = mux_failure([&] { bq::mux.write(bq::make_doc({{"a", "1"}}), file); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == std::errc::no_such_file_or_directory));
    BOOST_TEST((failure->code.category() == std::system_category()));
    BOOST_TEST(failure->name.ends_with("data.json"));
}
#endif

#if BQ_FORMAT_JSON && !defined(_WIN32)
BOOST_AUTO_TEST_CASE(a_read_error_of_a_path_source_is_an_io_error_with_the_system_code) {
    scratch_directory const directory;
    auto const unreadable = directory.file("directory.json");
    fs::create_directory(unreadable);

    auto const failure = mux_failure([&] { bq::mux.read(unreadable, fid::json); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == std::errc::is_a_directory));
    BOOST_TEST((failure->code.category() == std::system_category()));
    BOOST_TEST(failure->name.ends_with("directory.json"));
}
#endif

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_settings_error_of_a_path_source_has_no_name) {
    scratch_directory const directory;
    auto const file = directory.write("data.json", R"({"a": "1"})");
    auto const bad_settings = bq::make_doc({{"json", {{"no_such_setting", "1"}}}});

    auto const failure = mux_failure([&] { bq::mux.read(file, fid::json, {}, bad_settings); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == mux::errc::unknown_setting));
    BOOST_TEST(failure->name.empty());
}

BOOST_AUTO_TEST_CASE(a_format_error_of_a_path_source_has_the_name) {
    scratch_directory const directory;
    auto const file = directory.write("data.json", "{");

    auto const failure = mux_failure([&] { bq::mux.read(file); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST(failure->code.category().name() == std::string("bq.json.read"));
    BOOST_TEST(failure->name.ends_with("data.json"));
}
#endif

BOOST_AUTO_TEST_SUITE_END()
