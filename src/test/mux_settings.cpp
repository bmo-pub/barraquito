#include <bq/format.hpp>
#include <bq/format/mux/adapter.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "mux_support.hpp"

#include <boost/test/unit_test.hpp>

#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>

namespace fmt = bq::format;
namespace mux = bq::format::mux;
namespace fake = bq::test::fake;

using namespace std::string_view_literals;

static_assert(!std::is_copy_constructible_v<fmt::scoped_settings>);
static_assert(!std::is_copy_assignable_v<fmt::scoped_settings>);
static_assert(!std::is_constructible_v<fmt::scoped_settings, bq::doc&&>);
static_assert(std::is_constructible_v<fmt::scoped_settings, bq::doc&>);

namespace {

// The default is process-wide: each case leaves it empty, as it starts.
struct empty_default_after {
    empty_default_after() = default;
    empty_default_after(empty_default_after const&) = delete;
    empty_default_after& operator=(empty_default_after const&) = delete;
    ~empty_default_after() { fmt::set_default_settings(bq::doc()); }
};

std::shared_ptr<bq::doc const> current_settings_on_another_thread() {
    std::shared_ptr<bq::doc const> seen;
    std::thread other([&] { seen = fmt::current_settings(); });
    other.join();
    return seen;
}

mux::adapter<fake::text_format> const fake_format;

int limit_read_with(auto&&... settings) {
    fake::last_read = {};
    bq::mux.read("x"sv, fake_format, {}, settings...);
    return fake::last_read.options.limit;
}

int indent_written_with(auto&&... settings) {
    fake::last_write = {};
    std::string out;
    bq::mux.write(bq::doc(), out, fake_format, {}, settings...);
    return fake::last_write.options.indent;
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(mux_settings, empty_default_after)

BOOST_AUTO_TEST_CASE(without_a_scope_or_a_default_the_settings_are_empty) {
    auto const current = fmt::current_settings();
    BOOST_TEST_REQUIRE(current != nullptr);
    BOOST_TEST(current->children().empty());
    BOOST_TEST(current->payload().empty());
}

BOOST_AUTO_TEST_CASE(without_a_scope_the_default_is_the_current_settings) {
    fmt::set_default_settings(bq::make_doc({{"json", {{"indent", "2"}}}}));
    auto const current = fmt::current_settings();
    BOOST_TEST_REQUIRE(current != nullptr);
    BOOST_TEST((*current == bq::make_doc({{"json", {{"indent", "2"}}}})));
}

BOOST_AUTO_TEST_CASE(the_default_is_a_copy_of_the_given_document) {
    bq::doc settings = bq::make_doc({{"json", {{"indent", "2"}}}});
    fmt::set_default_settings(settings);
    settings = bq::make_doc({{"csv", {{"header", "false"}}}});
    BOOST_TEST((*fmt::current_settings() == bq::make_doc({{"json", {{"indent", "2"}}}})));
}

BOOST_AUTO_TEST_CASE(a_new_default_replaces_the_old_one_without_merging) {
    fmt::set_default_settings(bq::make_doc({{"json", {{"indent", "2"}}}}));
    auto const old_default = fmt::current_settings();
    fmt::set_default_settings(bq::make_doc({{"json", {{"max_depth", "8"}}}}));
    BOOST_TEST((*fmt::current_settings() == bq::make_doc({{"json", {{"max_depth", "8"}}}})));
    BOOST_TEST((*old_default == bq::make_doc({{"json", {{"indent", "2"}}}})));
}

BOOST_AUTO_TEST_CASE(a_scope_replaces_the_default_without_merging) {
    fmt::set_default_settings(
        bq::make_doc({{"json", {{"indent", "2"}}}, {"csv", {{"header", "false"}}}}));
    bq::doc settings = bq::make_doc({{"json", {{"max_depth", "8"}}}});
    {
        fmt::scoped_settings const scope(settings);
        BOOST_TEST((*fmt::current_settings() == bq::make_doc({{"json", {{"max_depth", "8"}}}})));
    }
    BOOST_TEST((*fmt::current_settings() ==
                bq::make_doc({{"json", {{"indent", "2"}}}, {"csv", {{"header", "false"}}}})));
}

BOOST_AUTO_TEST_CASE(another_thread_sees_the_default_not_this_threads_scope) {
    fmt::set_default_settings(bq::make_doc({{"json", {{"indent", "2"}}}}));
    bq::doc settings = bq::make_doc({{"json", {{"max_depth", "8"}}}});
    fmt::scoped_settings const scope(settings);
    auto const seen = current_settings_on_another_thread();
    BOOST_TEST_REQUIRE(seen != nullptr);
    BOOST_TEST((*seen == bq::make_doc({{"json", {{"indent", "2"}}}})));
}

BOOST_AUTO_TEST_CASE(a_scope_is_the_current_settings) {
    bq::doc settings = bq::make_doc({{"json", {{"indent", "2"}}}});
    fmt::scoped_settings const scope(settings);
    BOOST_TEST(fmt::current_settings().get() == &settings);
}

BOOST_AUTO_TEST_CASE(an_inner_scope_replaces_the_outer_one_until_it_ends) {
    bq::doc outer = bq::make_doc({{"json", {{"indent", "2"}}}});
    bq::doc inner = bq::make_doc({{"json", {{"max_depth", "8"}}}});
    fmt::scoped_settings const outer_scope(outer);
    {
        fmt::scoped_settings const inner_scope(inner);
        auto const current = fmt::current_settings();
        BOOST_TEST(current.get() == &inner);
        BOOST_TEST(current->children().count("json") == 1U);
        BOOST_TEST(current->children().find("json")->second.children().count("indent") == 0U);
    }
    BOOST_TEST(fmt::current_settings().get() == &outer);
}

BOOST_AUTO_TEST_CASE(explicit_settings_are_used_on_read_and_write) {
    auto const settings = bq::make_doc({{"fake", {{"limit", "3"}, {"indent", "2"}}}});

    BOOST_TEST(limit_read_with(settings) == 3);
    BOOST_TEST(indent_written_with(settings) == 2);
}

BOOST_AUTO_TEST_CASE(without_explicit_settings_the_scope_then_the_default_is_used) {
    fmt::set_default_settings(bq::make_doc({{"fake", {{"limit", "4"}}}}));
    BOOST_TEST(limit_read_with() == 4);

    bq::doc const scope_settings = bq::make_doc({{"fake", {{"indent", "5"}}}});
    fmt::scoped_settings const scope(scope_settings);
    BOOST_TEST(limit_read_with() == 0);
    BOOST_TEST(indent_written_with() == 5);
}

BOOST_AUTO_TEST_CASE(explicit_settings_replace_the_scope_without_merging) {
    bq::doc const scope_settings = bq::make_doc({{"fake", {{"limit", "4"}}}});
    fmt::scoped_settings const scope(scope_settings);

    BOOST_TEST(limit_read_with(bq::make_doc({{"fake", {{"other", "1"}}}})) == 0);
    BOOST_TEST(limit_read_with(bq::doc()) == 0);
}

BOOST_AUTO_TEST_CASE(sub_documents_of_other_formats_are_not_checked) {
    auto const settings = bq::make_doc({{"json", {{"no_such_key", "1"}}},
                                        {"unregistered", {{"x", "y"}}},
                                        {"fake", {{"limit", "6"}}}});

    BOOST_TEST(limit_read_with(settings) == 6);
}

BOOST_AUTO_TEST_CASE(an_unknown_setting_fails_before_the_source_is_read) {
    auto const settings = bq::make_doc({{"fake", {{"limit", "1"}, {"nope", "2"}}}});
    std::istringstream in("x");

    auto const failure = bq::test::mux_failure(
        [&] { bq::mux.read(in, fake_format, bq::profile::interop, settings); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == mux::errc::unknown_setting));
    BOOST_TEST((failure->format == &fake_format));
    BOOST_TEST_REQUIRE(failure->profile != nullptr);
    BOOST_TEST(failure->profile->name() == "interop");
    BOOST_TEST_REQUIRE(failure->setting != nullptr);
    BOOST_TEST((*failure->setting == bq::make_doc({{"fake", {{"nope", "2"}}}})));
    BOOST_TEST((failure->tree ==
                &failure->setting->children().begin()->second.children().begin()->second));
    BOOST_TEST(in.tellg() == 0);
    BOOST_TEST(in.rdstate() == std::ios_base::goodbit);
}

BOOST_AUTO_TEST_CASE(an_invalid_setting_from_the_scope_fails_before_the_sink_is_written) {
    bq::doc const settings = bq::make_doc({{"fake", {{"indent", "wide"}}}});
    fmt::scoped_settings const scope(settings);
    std::ostringstream out;

    auto const failure = bq::test::mux_failure([&] { bq::mux.write(bq::doc(), out, fake_format); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == mux::errc::invalid_setting));
    BOOST_TEST_REQUIRE(failure->profile != nullptr);
    BOOST_TEST(failure->profile->name() == "native");
    BOOST_TEST_REQUIRE(failure->setting != nullptr);
    BOOST_TEST((*failure->setting == bq::make_doc({{"fake", {{"indent", "wide"}}}})));
    BOOST_TEST(out.str().empty());
    BOOST_TEST(out.rdstate() == std::ios_base::goodbit);
}

#if BQ_FORMAT_CSV
BOOST_AUTO_TEST_CASE(a_csv_key_sets_both_the_read_and_the_write_side) {
    auto const settings = bq::make_doc({{"csv", {{"separator", ";"}}}});
    auto const document = bq::test::row_document();

    std::string const text = bq::mux.write(document, fmt::id::csv, {}, settings);

    BOOST_TEST(text.find(';') != std::string::npos);
    BOOST_TEST(text.find(',') == std::string::npos);
    BOOST_TEST((bq::mux.read(text, fmt::id::csv, {}, settings) == document));
}
#endif

BOOST_AUTO_TEST_SUITE_END()
