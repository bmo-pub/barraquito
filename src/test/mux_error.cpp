#include <bq/format.hpp>

#include "format_support.hpp"
#include "mux_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <expected>
#include <ios>
#include <memory>
#include <new>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace {

namespace mux = bq::format::mux;

using namespace std::string_view_literals;

class fake_format final : public mux::base {
public:
    explicit fake_format(std::string_view name) noexcept : name_(name) {}

    std::string_view name() const noexcept override { return name_; }
    std::span<std::string_view const> extensions() const noexcept override { return {}; }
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
};

class fake_profile final : public mux::profile_base {
public:
    explicit fake_profile(mux::base const& format) noexcept : format_(format) {}

    std::string_view name() const noexcept override { return "native"; }
    mux::base const& format() const noexcept override { return format_; }

private:
    mux::base const& format_;
};

fake_format const format("fake");
fake_profile const profile(format);

fake_format const other_format("other");
fake_profile const other_profile(other_format);

// A user Format whose calls throw `Exception`.
template <class Exception>
class throwing_format final : public mux::base {
public:
    std::string_view name() const noexcept override { return "throwing"; }
    std::span<std::string_view const> extensions() const noexcept override { return {}; }
    std::span<mux::profile_base const* const> profiles() const noexcept override {
        return profiles_;
    }
    mux::data_kind kind() const noexcept override { return mux::data_kind::bytes; }
    std::expected<void, mux::error> read(mux::read_request const&) const override {
        throw Exception();
    }
    std::expected<void, mux::error> write(mux::write_request const&,
                                          mux::text_sink&) const override {
        throw Exception();
    }
    std::expected<void, mux::error> write(mux::write_request const&,
                                          mux::bytes_sink&) const override {
        throw Exception();
    }

private:
    fake_profile profile_{*this};
    std::array<mux::profile_base const*, 1> profiles_{&profile_};
};

struct user_failure : std::runtime_error {
    user_failure() : std::runtime_error("user") {}
};

throwing_format<user_failure> const user_throwing;
throwing_format<std::bad_alloc> const allocation_throwing;

} // namespace

BOOST_AUTO_TEST_SUITE(mux_error)

BOOST_AUTO_TEST_CASE(a_multiplexer_failure_without_a_name_reads_input) {
    bq::format::exception const failure(mux::error{{mux::errc::unknown_format, 0}});

    BOOST_TEST(failure.what() == std::string("<input>: unknown format"));
}

BOOST_AUTO_TEST_CASE(a_format_failure_with_a_line_reads_name_line_column_and_both_names) {
    mux::error failure{{bq::test::fake::read_errc::failed, 40}};
    failure.line = 3;
    failure.column = 7;
    failure.format = &format;
    failure.profile = &profile;
    failure.name = "config.fake";

    BOOST_TEST(bq::format::exception(failure).what() ==
               std::string(R"(config.fake:3:7: input is "!" (fake, native))"));
}

BOOST_AUTO_TEST_CASE(a_format_failure_without_a_line_reads_the_offset_and_the_format_name) {
    mux::error failure{{bq::test::fake::read_errc::failed, 40}};
    failure.format = &format;

    BOOST_TEST(bq::format::exception(failure).what() ==
               std::string(R"(<input>: offset 40: input is "!" (fake))"));
}

BOOST_AUTO_TEST_CASE(a_settings_failure_reads_the_format_and_the_key) {
    mux::error failure{{mux::errc::invalid_setting, 0}};
    failure.format = &format;
    failure.profile = &profile;
    failure.name = "out.fake";
    failure.setting = std::make_shared<bq::doc const>(bq::make_doc({{"fake", {{"indent", "x"}}}}));

    BOOST_TEST(bq::format::exception(failure).what() ==
               std::string("out.fake: setting fake.indent: invalid setting (fake, native)"));
}

BOOST_AUTO_TEST_CASE(another_multiplexer_failure_reads_the_names_that_are_known) {
    mux::error failure{{mux::errc::unknown_profile, 0}};
    failure.format = &format;
    failure.name = "in.fake";

    BOOST_TEST(bq::format::exception(failure).what() ==
               std::string("in.fake: unknown profile (fake)"));
}

BOOST_AUTO_TEST_CASE(a_profile_of_another_format_reads_its_owner_and_its_name) {
    mux::error failure{{mux::errc::profile_mismatch, 0}};
    failure.format = &format;
    failure.profile = &other_profile;
    failure.name = "in.fake";

    BOOST_TEST(bq::format::exception(failure).what() ==
               std::string("in.fake: profile belongs to another format (fake, other::native)"));
}

BOOST_AUTO_TEST_CASE(a_profile_without_a_format_reads_its_owner_and_its_name) {
    mux::error failure{{mux::errc::profile_mismatch, 0}};
    failure.profile = &other_profile;

    BOOST_TEST(bq::format::exception(failure).what() ==
               std::string("<input>: profile belongs to another format (other::native)"));
}

BOOST_AUTO_TEST_CASE(an_io_failure_reads_the_name_and_the_system_message) {
    auto const code = std::make_error_code(std::errc::io_error);
    mux::error failure{{code, 12}};
    failure.name = "in.fake";

    BOOST_TEST(bq::format::exception(failure).what() == "in.fake: " + code.message());
}

BOOST_AUTO_TEST_CASE(the_code_is_the_code_of_the_error) {
    auto const io = std::make_error_code(std::errc::no_such_file_or_directory);
    auto const parse = make_error_code(bq::test::fake::read_errc::failed);
    auto const unknown = make_error_code(mux::errc::unknown_format);

    for (auto const& code : {io, parse, unknown}) {
        bq::format::exception const failure(mux::error{{code, 0}});
        BOOST_TEST(failure.code() == code);
        BOOST_TEST(failure.error().code == code);
    }
}

BOOST_AUTO_TEST_CASE(the_multiplexer_category_is_bq_mux_and_maps_to_no_condition) {
    auto const code = make_error_code(mux::errc::undetected_format);

    BOOST_TEST(code.category().name() == std::string("bq.mux"));
    BOOST_TEST(code.message() == "format not detected");
    for (auto const condition : bq::test::all_conditions) {
        BOOST_TEST((code != condition));
    }
    auto const unsupported = make_error_code(mux::errc::unsupported_tree);
    BOOST_TEST(unsupported.message() == "unsupported tree type");
    for (auto const condition : bq::test::all_conditions) {
        BOOST_TEST((unsupported != condition));
    }
}

BOOST_AUTO_TEST_CASE(the_error_keeps_every_field) {
    mux::error failure{{mux::errc::invalid_setting, 5}};
    failure.line = 2;
    failure.column = 9;
    failure.tree = &failure;
    failure.format = &format;
    failure.profile = &profile;
    failure.name = "a.fake";
    failure.setting = std::make_shared<bq::doc const>(bq::make_doc({{"fake", {{"k", "v"}}}}));

    bq::format::exception const thrown(failure);
    mux::error const& kept = thrown.error();

    BOOST_TEST(kept.offset == 5u);
    BOOST_TEST(kept.line == 2u);
    BOOST_TEST(kept.column == 9u);
    BOOST_TEST(kept.tree == &failure);
    BOOST_TEST(kept.format == &format);
    BOOST_TEST(kept.profile == &profile);
    BOOST_TEST(kept.name == "a.fake");
    BOOST_TEST(kept.setting == failure.setting);
}

BOOST_AUTO_TEST_CASE(a_system_error_handler_catches_the_exception) {
    auto const code = make_error_code(mux::errc::unknown_format);
    BOOST_CHECK_EXCEPTION(throw bq::format::exception(mux::error{{code, 0}}), std::system_error,
                          [&](std::system_error const& caught) {
                              BOOST_TEST(caught.code() == code);
                              BOOST_TEST(caught.what() == std::string("<input>: unknown format"));
                              return true;
                          });
}

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_thrown_format_failure_names_the_position_the_format_and_the_profile) {
    try {
        bq::mux.read("{\n  ]"sv, bq::format::id::json);
    } catch (bq::format::exception const& failure) {
        BOOST_TEST(failure.code() == failure.error().code);
        BOOST_TEST(failure.code().category().name() == std::string("bq.json.read"));
        std::string const what = failure.what();
        BOOST_TEST(what.starts_with("<input>:2:3: "));
        BOOST_TEST(what.ends_with(" (json, native)"));
        return;
    }
    BOOST_FAIL("not thrown");
}
#endif

BOOST_AUTO_TEST_CASE(a_thrown_resolution_failure_reads_the_known_names) {
    try {
        bq::mux.read("x"sv, user_throwing, bq::format::profile_id("nope"sv));
    } catch (bq::format::exception const& failure) {
        BOOST_TEST(failure.what() == std::string("<input>: unknown profile (throwing)"));
        return;
    }
    BOOST_FAIL("not thrown");
}

BOOST_AUTO_TEST_CASE(user_format_and_allocator_exceptions_propagate_unchanged) {
    std::string out;
    BOOST_CHECK_THROW(bq::mux.read("x"sv, user_throwing), user_failure);
    BOOST_CHECK_THROW(bq::mux.write(bq::doc(), out, user_throwing), user_failure);
    BOOST_CHECK_THROW(bq::mux.read("x"sv, allocation_throwing), std::bad_alloc);
    BOOST_CHECK_THROW(bq::mux.write(bq::doc(), out, allocation_throwing), std::bad_alloc);
}

BOOST_AUTO_TEST_CASE(an_ios_base_failure_propagates_unchanged) {
    std::istringstream in("x");
    in.setstate(std::ios_base::eofbit);
    in.exceptions(std::ios_base::failbit);

    BOOST_CHECK_THROW(bq::mux.read(in, user_throwing), std::ios_base::failure);
}

BOOST_AUTO_TEST_CASE(each_multiplexer_code_has_its_enumerator_spelling_as_name) {
    using bq::format::mux::errc;
    constexpr std::array<std::pair<errc, std::string_view>, 7> expected{{
        {errc::unknown_format, "unknown_format"},
        {errc::unknown_profile, "unknown_profile"},
        {errc::profile_mismatch, "profile_mismatch"},
        {errc::undetected_format, "undetected_format"},
        {errc::unknown_setting, "unknown_setting"},
        {errc::invalid_setting, "invalid_setting"},
        {errc::unsupported_tree, "unsupported_tree"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(categories_are_barraquito_categories) {
    bq::test::check_barraquito_categories<bq::format::mux::errc>();
}

BOOST_AUTO_TEST_SUITE_END()
