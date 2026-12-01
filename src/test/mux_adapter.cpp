#include <bq/format.hpp>
#include <bq/format/mux/adapter.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

namespace mux = bq::format::mux;

using namespace std::string_view_literals;

// A user Format that derives from `base` directly and keeps what it receives.
class direct_format final : public mux::base {
public:
    class profile final : public mux::profile_base {
    public:
        explicit profile(mux::base const& format) noexcept : format_(format) {}

        std::string_view name() const noexcept override { return "plain"; }
        mux::base const& format() const noexcept override { return format_; }

    private:
        mux::base const& format_;
    };

    std::string_view name() const noexcept override { return "direct"; }
    std::span<std::string_view const> extensions() const noexcept override { return extensions_; }
    std::span<mux::profile_base const* const> profiles() const noexcept override {
        return profiles_;
    }
    mux::data_kind kind() const noexcept override { return mux::data_kind::bytes; }

    std::expected<void, mux::error> read(mux::read_request const& request) const override {
        auto const bytes = std::get<std::span<std::byte const>>(request.input);
        request.root =
            bq::make_doc({{bq::self, std::string_view(reinterpret_cast<char const*>(bytes.data()),
                                                      bytes.size())}});
        return {};
    }

    std::expected<void, mux::error> write(mux::write_request const&,
                                          mux::text_sink&) const override {
        return {};
    }

    std::expected<void, mux::error> write(mux::write_request const& request,
                                          mux::bytes_sink& sink) const override {
        std::array const bytes{std::byte{'o'}, std::byte{'k'}};
        sink.put(bytes);
        sink.streambuf().sputn(request.settings.children().begin()->first.data(), 1);
        return {};
    }

private:
    std::array<std::string_view, 1> extensions_{"dir"};
    profile plain_{*this};
    std::array<mux::profile_base const*, 1> profiles_{&plain_};
};

mux::adapter<bq::test::fake::text_format> const text_adapter;
mux::adapter<bq::test::fake::bytes_format> const bytes_adapter;

std::vector<std::string_view> profile_names(mux::base const& format) {
    std::vector<std::string_view> names;
    for (auto const* profile : format.profiles()) {
        names.push_back(profile->name());
    }
    return names;
}

mux::profile_base const& profile_named(mux::base const& format, std::string_view name) {
    for (auto const* profile : format.profiles()) {
        if (profile->name() == name) {
            return *profile;
        }
    }
    throw std::invalid_argument("no such profile");
}

bool fails_with_setting(std::expected<void, mux::error> const& checked, mux::errc code,
                        bq::doc const& entry) {
    BOOST_TEST_REQUIRE(!checked.has_value());
    auto const& failure = checked.error();
    BOOST_TEST((failure.code == code));
    BOOST_TEST((failure.format == &text_adapter));
    BOOST_TEST_REQUIRE(failure.setting != nullptr);
    BOOST_TEST((*failure.setting == bq::make_doc({{"fake", entry}})));
    auto const& copied = failure.setting->children().begin()->second.children().begin()->second;
    BOOST_TEST(failure.tree == &copied);
    return true;
}

} // namespace

static_assert(std::is_final_v<mux::adapter<bq::test::fake::text_format>>);

BOOST_AUTO_TEST_SUITE(mux_adapter)

BOOST_AUTO_TEST_CASE(an_adapter_forwards_the_name_and_the_extensions) {
    BOOST_TEST(text_adapter.name() == "fake"sv);
    BOOST_TEST((std::vector(text_adapter.extensions().begin(), text_adapter.extensions().end()) ==
                std::vector{"fake"sv, "fk"sv}));
}

BOOST_AUTO_TEST_CASE(an_adapter_has_one_profile_per_tag_in_tag_order) {
    BOOST_TEST((profile_names(text_adapter) == std::vector{"native"sv, "interop"sv}));
    for (auto const* profile : text_adapter.profiles()) {
        BOOST_TEST((&profile->format() == &text_adapter));
    }
}

BOOST_AUTO_TEST_CASE(an_adapter_kind_follows_the_input_of_the_format) {
    BOOST_TEST((text_adapter.kind() == mux::data_kind::text));
    BOOST_TEST((bytes_adapter.kind() == mux::data_kind::bytes));
}

BOOST_AUTO_TEST_CASE(a_format_derived_from_base_accepts_any_settings_by_default) {
    direct_format const format;
    auto const settings = bq::make_doc({{"anything", {{"x", "y"}}}});

    BOOST_TEST(format.check_settings(settings).has_value());
}

BOOST_AUTO_TEST_CASE(a_format_derived_from_base_receives_the_raw_request) {
    direct_format const format;
    auto const settings = bq::make_doc({{"z", "1"}});
    std::array const input{std::byte{'h'}, std::byte{'i'}};
    bq::doc root;

    auto const read =
        format.read({std::span<std::byte const>(input), *format.profiles()[0], settings, root});
    std::stringbuf buffer;
    mux::bytes_sink sink(buffer);
    auto const written = format.write({root, *format.profiles()[0], settings}, sink);

    BOOST_TEST(read.has_value());
    BOOST_TEST((root == bq::make_doc({{bq::self, "hi"}})));
    BOOST_TEST(written.has_value());
    BOOST_TEST(buffer.str() == "okz");
    BOOST_TEST((&sink.streambuf() == &buffer));
    BOOST_TEST((&format.profiles()[0]->format() == &format));
}

BOOST_AUTO_TEST_CASE(a_text_sink_puts_text_until_the_streambuf_is_full) {
    bq::test::limited_streambuf buffer(3);
    mux::text_sink sink(buffer);

    BOOST_TEST(sink.put("ab"));
    BOOST_TEST(!sink.put("cd"));
    BOOST_TEST(buffer.text() == "abc");
    BOOST_TEST((&sink.streambuf() == &buffer));
}

BOOST_AUTO_TEST_CASE(an_adapter_reads_with_the_tag_of_the_profile) {
    namespace fake = bq::test::fake;
    bq::doc const settings;
    for (auto const& [name, seen] : {std::pair{"native"sv, fake::profile_seen::native},
                                     std::pair{"interop"sv, fake::profile_seen::interop}}) {
        bq::doc root;
        auto const read =
            text_adapter.read({"text"sv, profile_named(text_adapter, name), settings, root});

        BOOST_TEST(read.has_value());
        BOOST_TEST((fake::last_read.profile == seen));
        BOOST_TEST(fake::last_read.input == "text");
        BOOST_TEST(fake::last_read.input_is_string_view);
    }
}

BOOST_AUTO_TEST_CASE(an_adapter_reads_with_the_read_settings_over_the_defaults) {
    namespace fake = bq::test::fake;
    auto const settings = bq::make_doc({{"other", "7"}, {"indent", "3"}});
    bq::doc root;

    auto const read = text_adapter.read({"text"sv, *text_adapter.profiles()[0], settings, root});

    BOOST_TEST(read.has_value());
    BOOST_TEST(fake::last_read.options.limit == 0);
    BOOST_TEST(fake::last_read.options.other == 7);
}

BOOST_AUTO_TEST_CASE(a_bytes_adapter_gives_the_format_the_byte_view) {
    namespace fake = bq::test::fake;
    std::array const input{std::byte{'a'}, std::byte{'b'}};
    bq::doc const settings;
    bq::doc root;

    auto const read = bytes_adapter.read(
        {std::span<std::byte const>(input), *bytes_adapter.profiles()[1], settings, root});

    BOOST_TEST(read.has_value());
    BOOST_TEST(fake::last_read.input == "ab");
    BOOST_TEST(fake::last_read.input_is_byte_span);
    BOOST_TEST((fake::last_read.profile == fake::profile_seen::interop));
}

BOOST_AUTO_TEST_CASE(an_adapter_copies_the_read_error_code_and_offset) {
    namespace fake = bq::test::fake;
    bq::doc const settings;
    bq::doc root;
    auto const& profile = *text_adapter.profiles()[1];

    auto const read = text_adapter.read({fake::failing_input, profile, settings, root});

    BOOST_TEST_REQUIRE(!read.has_value());
    BOOST_TEST((read.error().code == fake::read_errc::failed));
    BOOST_TEST(read.error().offset == 0u);
    BOOST_TEST(read.error().line == 0u);
    BOOST_TEST(read.error().tree == nullptr);
    BOOST_TEST((read.error().format == &text_adapter));
    BOOST_TEST((read.error().profile == &profile));
}

BOOST_AUTO_TEST_CASE(an_adapter_writes_to_the_streambuf_with_the_tag_and_the_write_settings) {
    namespace fake = bq::test::fake;
    auto const settings = bq::make_doc({{"limit", "4"}, {"indent", "3"}});
    auto const tree = bq::make_doc({{"a", "1"}});
    std::stringbuf buffer;
    mux::text_sink sink(buffer);

    auto const written = text_adapter.write({tree, *text_adapter.profiles()[1], settings}, sink);

    BOOST_TEST(written.has_value());
    BOOST_TEST(buffer.str() == fake::output_text);
    BOOST_TEST((fake::last_write.profile == fake::profile_seen::interop));
    BOOST_TEST(fake::last_write.options.indent == 3);
    BOOST_TEST(fake::last_write.tree == &tree);
}

BOOST_AUTO_TEST_CASE(a_bytes_adapter_writes_to_the_bytes_sink) {
    namespace fake = bq::test::fake;
    bq::doc const settings;
    bq::doc const tree;
    std::stringbuf buffer;
    mux::bytes_sink sink(buffer);

    auto const written = bytes_adapter.write({tree, *bytes_adapter.profiles()[0], settings}, sink);

    BOOST_TEST(written.has_value());
    BOOST_TEST(buffer.str() == fake::output_text);
    BOOST_TEST((fake::last_write.profile == fake::profile_seen::native));
}

BOOST_AUTO_TEST_CASE(an_adapter_copies_the_write_error_code_and_offset) {
    namespace fake = bq::test::fake;
    bq::doc const settings;
    bq::doc const tree;
    bq::test::limited_streambuf buffer(2);
    mux::text_sink sink(buffer);
    auto const& profile = *text_adapter.profiles()[0];

    auto const written = text_adapter.write({tree, profile, settings}, sink);

    BOOST_TEST_REQUIRE(!written.has_value());
    BOOST_TEST((written.error().code == fake::write_errc::sink_full));
    BOOST_TEST(written.error().offset == 2u);
    BOOST_TEST((written.error().format == &text_adapter));
    BOOST_TEST((written.error().profile == &profile));
}

BOOST_AUTO_TEST_CASE(an_adapter_accepts_keys_of_either_table_that_decode) {
    BOOST_TEST(text_adapter.check_settings(bq::doc()).has_value());
    BOOST_TEST(
        text_adapter.check_settings(bq::make_doc({{"limit", "4"}, {"indent", "2"}})).has_value());
}

BOOST_AUTO_TEST_CASE(a_key_in_neither_table_is_an_unknown_setting_with_a_copy_of_the_entry) {
    auto settings = bq::make_doc({{"limit", "4"}, {"colour", {{"red", "1"}}}});

    auto const checked = text_adapter.check_settings(settings);
    settings = bq::doc();

    fails_with_setting(checked, mux::errc::unknown_setting,
                       bq::make_doc({{"colour", {{"red", "1"}}}}));
}

BOOST_AUTO_TEST_CASE(a_repeated_key_is_an_invalid_setting) {
    auto const checked =
        text_adapter.check_settings(bq::make_doc({{"indent", "1"}, {"indent", "2"}}));

    fails_with_setting(checked, mux::errc::invalid_setting, bq::make_doc({{"indent", "2"}}));
}

BOOST_AUTO_TEST_CASE(a_value_that_does_not_decode_is_an_invalid_setting) {
    fails_with_setting(text_adapter.check_settings(bq::make_doc({{"other", "x"}})),
                       mux::errc::invalid_setting, bq::make_doc({{"other", "x"}}));
    fails_with_setting(text_adapter.check_settings(bq::make_doc({{"indent", "1.5"}})),
                       mux::errc::invalid_setting, bq::make_doc({{"indent", "1.5"}}));
}

BOOST_AUTO_TEST_CASE(a_sub_document_with_a_payload_is_an_invalid_setting) {
    auto const checked =
        text_adapter.check_settings(bq::make_doc({{bq::self, "2"}, {"indent", "1"}}));

    BOOST_TEST_REQUIRE(!checked.has_value());
    BOOST_TEST((checked.error().code == mux::errc::invalid_setting));
    BOOST_TEST_REQUIRE(checked.error().setting != nullptr);
    BOOST_TEST((*checked.error().setting == bq::make_doc({{"fake", "2"}})));
    BOOST_TEST(checked.error().tree == &checked.error().setting->children().begin()->second);
}

BOOST_AUTO_TEST_CASE(a_read_with_a_value_that_does_not_decode_fails_as_an_invalid_setting) {
    bq::doc root;
    auto const read = text_adapter.read(
        {"text"sv, *text_adapter.profiles()[0], bq::make_doc({{"limit", "x"}}), root});

    fails_with_setting(read, mux::errc::invalid_setting, bq::make_doc({{"limit", "x"}}));
}

BOOST_AUTO_TEST_SUITE_END()
