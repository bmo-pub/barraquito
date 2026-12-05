#include <bq/format.hpp>
#include <bq/make_tree.hpp>

#include "mux_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

namespace fid = bq::format::id;

static_assert(!std::is_convertible_v<std::string_view, bq::format::format_id>);
static_assert(!std::is_convertible_v<char const*, bq::format::format_id>);
static_assert(std::is_constructible_v<bq::format::format_id, std::string_view>);
static_assert(!std::is_convertible_v<std::string_view, bq::format::profile_id>);
static_assert(std::is_constructible_v<bq::format::profile_id, std::string_view>);

namespace {

namespace mux = bq::format::mux;

using namespace std::string_view_literals;

using bq::test::built_formats;

std::expected<std::string, mux::error> write_to_string(mux::base const& format, bq::doc const& tree,
                                                       mux::profile_base const& profile) {
    std::stringbuf buffer;
    bq::doc const settings;
    mux::write_request const request{tree, profile, settings};
    std::expected<void, mux::error> written;
    if (format.kind() == mux::data_kind::text) {
        mux::text_sink sink(buffer);
        written = format.write(request, sink);
    } else {
        mux::bytes_sink sink(buffer);
        written = format.write(request, sink);
    }
    if (!written) {
        return std::unexpected(written.error());
    }
    return buffer.str();
}

std::expected<bq::doc, mux::error> read_from_string(mux::base const& format,
                                                    std::string const& data,
                                                    mux::profile_base const& profile) {
    bq::doc root;
    bq::doc const settings;
    auto input = format.kind() == mux::data_kind::text
                     ? decltype(mux::read_request::input)(std::string_view(data))
                     : decltype(mux::read_request::input)(std::as_bytes(std::span(data)));
    if (auto read = format.read({input, profile, settings, root}); !read) {
        return std::unexpected(read.error());
    }
    return root;
}

class named_format final : public mux::base {
public:
    explicit named_format(std::string_view format_name,
                          std::string_view extension = "fake"sv) noexcept
        : name_(format_name), extensions_{extension} {}

    std::string_view name() const noexcept override { return name_; }
    std::span<std::string_view const> extensions() const noexcept override { return extensions_; }
    std::span<mux::profile_base const* const> profiles() const noexcept override { return {}; }
    mux::data_kind kind() const noexcept override { return mux::data_kind::text; }
    std::expected<void, mux::error> read(mux::read_request const&) const override { return {}; }
    std::expected<void, mux::error> write(mux::write_request const&,
                                          mux::text_sink&) const override {
        return {};
    }
    std::expected<void, mux::error> write(mux::write_request const&,
                                          mux::bytes_sink&) const override {
        return {};
    }

private:
    std::string_view name_;
    std::array<std::string_view, 1> extensions_;
};

std::vector<std::string_view> names(bq::format::registry::registry_t const& registry) {
    std::vector<std::string_view> result;
    for (auto const* format : registry) {
        result.push_back(format->name());
    }
    return result;
}

std::size_t count_of(bq::format::registry::registry_t const& registry, std::string_view name) {
    return static_cast<std::size_t>(std::ranges::count(names(registry), name));
}

} // namespace

BOOST_AUTO_TEST_SUITE(mux_registry)

BOOST_AUTO_TEST_CASE(every_built_format_round_trips_through_its_base_with_each_profile) {
    for (auto const& [format, document] : built_formats()) {
        for (auto const* profile : format.profiles()) {
            BOOST_TEST_CONTEXT(format.name() << ", " << profile->name()) {
                BOOST_TEST((&profile->format() == &format));
                auto const data = write_to_string(format, document, *profile);
                BOOST_TEST_REQUIRE(data.has_value());
                auto const read = read_from_string(format, *data, *profile);
                BOOST_TEST_REQUIRE(read.has_value());
                BOOST_TEST((*read == document));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(every_format_identifier_names_its_format) {
    BOOST_TEST(fid::bqd.name == "bqd"sv);
    BOOST_TEST(fid::json.name == "json"sv);
    BOOST_TEST(fid::yaml.name == "yaml"sv);
    BOOST_TEST(fid::toml.name == "toml"sv);
    BOOST_TEST(fid::ue_ini.name == "ue_ini"sv);
    BOOST_TEST(fid::xml.name == "xml"sv);
    BOOST_TEST(fid::cbor.name == "cbor"sv);
    BOOST_TEST(fid::msgpack.name == "msgpack"sv);
    BOOST_TEST(fid::bson.name == "bson"sv);
    BOOST_TEST(fid::ubjson.name == "ubjson"sv);
    BOOST_TEST(fid::csv.name == "csv"sv);
    BOOST_TEST(fid::detect.name.empty());
    BOOST_TEST(bq::format::profile_id("native"sv).name == "native"sv);
}

BOOST_AUTO_TEST_CASE(the_registry_starts_with_the_built_formats_in_table_order) {
    std::vector<mux::base const*> expected;
    for (auto const& built : built_formats()) {
        expected.push_back(&built.format);
    }

    auto const registry = bq::format::registry::get();
    std::vector<mux::base const*> const start(registry.begin(),
                                              registry.begin() + std::ssize(expected));

    BOOST_TEST(registry.size() >= expected.size());
    BOOST_TEST((start == expected));
    for (auto const* format : expected) {
        BOOST_TEST((registry.find(bq::format::format_id(format->name())) == format));
    }
}

BOOST_AUTO_TEST_CASE(find_gives_null_for_detect_and_an_unknown_name) {
    auto const registry = bq::format::registry::get();

    BOOST_TEST((registry.find(fid::detect) == nullptr));
    BOOST_TEST((registry.find(bq::format::format_id("no_such_format"sv)) == nullptr));
}

BOOST_AUTO_TEST_CASE(add_of_a_new_name_appends_the_format) {
    static named_format const format("registry_new");
    auto const before = bq::format::registry::get();

    bq::format::registry::add(format);

    auto const after = bq::format::registry::get();
    BOOST_TEST(after.size() == before.size() + 1);
    BOOST_TEST((*(after.end() - 1) == &format));
    BOOST_TEST((after.find(bq::format::format_id("registry_new"sv)) == &format));
}

BOOST_AUTO_TEST_CASE(add_of_a_taken_name_replaces_the_format_and_moves_it_to_the_end) {
    static named_format const first("registry_taken");
    static named_format const other("registry_other");
    static named_format const replacement("registry_taken");
    bq::format::registry::add(first);
    bq::format::registry::add(other);
    auto const before = bq::format::registry::get();

    bq::format::registry::add(replacement);

    auto const after = bq::format::registry::get();
    BOOST_TEST(after.size() == before.size());
    BOOST_TEST(count_of(after, "registry_taken") == 1u);
    BOOST_TEST((*(after.end() - 1) == &replacement));
    BOOST_TEST((*(after.end() - 2) == &other));
    BOOST_TEST((after.find(bq::format::format_id("registry_taken"sv)) == &replacement));
}

BOOST_AUTO_TEST_CASE(a_registry_value_does_not_see_a_later_add) {
    static named_format const format("registry_later");
    auto const before = bq::format::registry::get();
    auto const names_before = names(before);

    bq::format::registry::add(format);

    BOOST_TEST((names(before) == names_before));
    BOOST_TEST((before.find(bq::format::format_id("registry_later"sv)) == nullptr));
    BOOST_TEST(
        (bq::format::registry::get().find(bq::format::format_id("registry_later"sv)) == &format));
}

BOOST_AUTO_TEST_CASE(concurrent_get_and_add_see_whole_lists) {
    constexpr int rounds = 200;
    static std::array<named_format const, 2> const formats{named_format("registry_concurrent"),
                                                           named_format("registry_concurrent")};
    auto const built = built_formats().size();
    std::atomic<bool> torn{false};

    std::thread writer([] {
        for (int round = 0; round < rounds; ++round) {
            bq::format::registry::add(formats[static_cast<std::size_t>(round % 2)]);
        }
    });
    std::thread reader([&] {
        for (int round = 0; round < rounds; ++round) {
            auto const registry = bq::format::registry::get();
            if (registry.size() < built || count_of(registry, "registry_concurrent") > 1u) {
                torn = true;
            }
        }
    });
    writer.join();
    reader.join();

    BOOST_TEST(!torn.load());
    BOOST_TEST(count_of(bq::format::registry::get(), "registry_concurrent") == 1u);
}

BOOST_AUTO_TEST_CASE(detect_takes_the_last_extension_of_the_file_name_ignoring_ascii_case) {
    using std::filesystem::path;
    static named_format const format("registry_detect", "rdetect");
    bq::format::registry::add(format);
    auto const registry = bq::format::registry::get();

    BOOST_TEST((registry.detect(path("a.rdetect")) == &format));
    BOOST_TEST((registry.detect(path("dir.json/a.tar.RDetect")) == &format));
    BOOST_TEST((registry.detect(path("a.rdetect.bak")) == nullptr));
    BOOST_TEST((registry.detect(path(".rdetect")) == nullptr));
    BOOST_TEST((registry.detect(path("rdetect")) == nullptr));
    BOOST_TEST((registry.detect(path("a.")) == nullptr));
    BOOST_TEST((registry.detect(path("a.rdetect/")) == nullptr));
}

BOOST_AUTO_TEST_CASE(detect_gives_the_later_format_when_two_declare_the_extension) {
    static named_format const first("registry_shared_first", "rshared");
    static named_format const second("registry_shared_second", "rshared");
    bq::format::registry::add(first);
    bq::format::registry::add(second);

    BOOST_TEST((bq::format::registry::get().detect(std::filesystem::path("a.rshared")) == &second));
}

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(detect_finds_a_built_format_by_its_extension) {
    using std::filesystem::path;
    auto const registry = bq::format::registry::get();
    auto const* json = &bq::format::json::mux_base();

    BOOST_TEST((registry.detect(path("a.tar.json")) == json));
    BOOST_TEST((registry.detect(path("A.JSON")) == json));
    BOOST_TEST((registry.detect(path(".json")) == nullptr));
    BOOST_TEST((registry.detect(path("x.json.bak")) == nullptr));
    BOOST_TEST((registry.detect(path("x.yaml.bak")) == nullptr));
}
#endif

BOOST_AUTO_TEST_SUITE_END()
