#include <bq/format/error.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <string_view>
#include <system_error>
#include <utility>

namespace fake {

enum class fake_errc { first = 1, second, unshared };
enum class undescribed_errc { only = 1 };

constexpr bq::format::error_info describe(fake_errc code) noexcept {
    switch (code) {
    case fake_errc::first:
        return {"first failure", bq::format::errc::syntax};
    case fake_errc::second:
        return {"second failure", bq::format::errc::sink_full};
    case fake_errc::unshared:
        return {"unshared failure"};
    }
    return {};
}

std::error_category const& category(fake_errc) noexcept {
    static bq::format::detail::described_category<fake_errc> const instance("bq.fake");
    return instance;
}

using bq::format::make_error_code;

} // namespace fake

static_assert(bq::format::format_errc<fake::fake_errc>);
static_assert(!bq::format::format_errc<fake::undescribed_errc>);
static_assert(!bq::format::format_errc<bq::format::errc>);
static_assert(!bq::format::format_errc<std::errc>);
static_assert(!bq::format::format_errc<int>);
static_assert(std::is_error_code_enum_v<fake::fake_errc>);
static_assert(!std::is_error_code_enum_v<fake::undescribed_errc>);
static_assert(!std::is_error_code_enum_v<bq::format::errc>);
static_assert(std::is_error_condition_enum_v<bq::format::errc>);

BOOST_AUTO_TEST_SUITE(format_error)

BOOST_AUTO_TEST_CASE(the_shared_conditions_have_their_own_category) {
    auto const& category = bq::format::category<bq::format::errc>();
    BOOST_TEST(std::string_view(category.name()) == "bq.format");
    BOOST_TEST((&category == &bq::format::category(bq::format::errc{})));
    std::error_condition const condition = bq::format::errc::sink_full;
    BOOST_TEST((condition.category() == category));
    BOOST_TEST(!condition.message().empty());
    BOOST_TEST(static_cast<bool>(condition));
}

BOOST_AUTO_TEST_CASE(size_limit_follows_sink_full_and_has_its_message) {
    BOOST_TEST(static_cast<int>(bq::format::errc::sink_full) == 7);
    BOOST_TEST(static_cast<int>(bq::format::errc::size_limit) == 8);
    std::error_condition const condition = bq::format::errc::size_limit;
    BOOST_TEST(condition.message() == "size limit exceeded");
}

BOOST_AUTO_TEST_CASE(errors_compare_by_code_and_offset) {
    std::error_code const code(1, bq::format::category<bq::format::errc>());
    BOOST_TEST((bq::format::error{code, 3} == bq::format::error{code, 3}));
    BOOST_TEST((bq::format::error{code, 3} != bq::format::error{code, 4}));
    BOOST_TEST((bq::format::error{code, 3} != bq::format::error{{}, 3}));
}

BOOST_AUTO_TEST_CASE(a_described_category_has_its_name) {
    BOOST_TEST(std::string_view(bq::format::category<fake::fake_errc>().name()) == "bq.fake");
}

BOOST_AUTO_TEST_CASE(category_of_an_enum_is_one_object) {
    std::error_code const code = fake::fake_errc::first;
    BOOST_TEST((&code.category() == &bq::format::category<fake::fake_errc>()));
    BOOST_TEST((&code.category() == &fake::category(fake::fake_errc::second)));
}

BOOST_AUTO_TEST_CASE(a_described_code_has_its_message_and_condition) {
    std::error_code const first = fake::fake_errc::first;
    std::error_code const second = make_error_code(fake::fake_errc::second);
    BOOST_TEST(first.message() == "first failure");
    BOOST_TEST(second.message() == "second failure");
    BOOST_TEST((first == bq::format::errc::syntax));
    BOOST_TEST((first != bq::format::errc::sink_full));
    BOOST_TEST((second == bq::format::errc::sink_full));
    BOOST_TEST((first == fake::fake_errc::first));
    BOOST_TEST((first != second));
}

BOOST_AUTO_TEST_CASE(an_unknown_value_has_a_generic_message_and_no_condition) {
    std::error_code const unknown(99, bq::format::category<fake::fake_errc>());
    BOOST_TEST(unknown.message() == "unknown error");
    for (auto const condition :
         {bq::format::errc::syntax, bq::format::errc::depth_limit, bq::format::errc::entry_limit,
          bq::format::errc::invalid_text, bq::format::errc::unsupported,
          bq::format::errc::invalid_value, bq::format::errc::sink_full,
          bq::format::errc::size_limit}) {
        BOOST_TEST((unknown != condition));
    }
    BOOST_TEST((unknown.default_error_condition().category() == unknown.category()));
    BOOST_TEST(unknown.default_error_condition().value() == 99);
}

BOOST_AUTO_TEST_CASE(a_described_code_without_a_condition_matches_no_shared_condition) {
    std::error_code const unshared = fake::fake_errc::unshared;
    BOOST_TEST(unshared.message() == "unshared failure");
    for (auto const condition :
         {bq::format::errc::syntax, bq::format::errc::depth_limit, bq::format::errc::entry_limit,
          bq::format::errc::invalid_text, bq::format::errc::unsupported,
          bq::format::errc::invalid_value, bq::format::errc::sink_full,
          bq::format::errc::size_limit}) {
        BOOST_TEST((unshared != condition));
    }
    BOOST_TEST((unshared.default_error_condition().category() == unshared.category()));
    BOOST_TEST(unshared.default_error_condition().value() ==
               static_cast<int>(fake::fake_errc::unshared));
}

BOOST_AUTO_TEST_CASE(text_read_and_write_errors_extend_the_shared_error) {
    std::error_code const code = fake::fake_errc::first;
    bq::format::text_read_error const read{{code, 3}, 1, 4};
    bq::format::error const& base = read;
    BOOST_TEST(base.offset == 3u);
    BOOST_TEST((read == bq::format::text_read_error{{code, 3}, 1, 4}));
    BOOST_TEST((read != bq::format::text_read_error{{code, 3}, 1, 5}));
    int tree = 0;
    bq::format::write_error const write{{code, 2}, &tree};
    BOOST_TEST((write == bq::format::write_error{{code, 2}, &tree}));
    BOOST_TEST((write != bq::format::write_error{{code, 2}}));
}

BOOST_AUTO_TEST_CASE(each_shared_condition_has_its_enumerator_spelling_as_name) {
    using bq::format::errc;
    constexpr std::array<std::pair<errc, std::string_view>, 8> expected{{
        {errc::syntax, "syntax"},
        {errc::depth_limit, "depth_limit"},
        {errc::entry_limit, "entry_limit"},
        {errc::invalid_text, "invalid_text"},
        {errc::unsupported, "unsupported"},
        {errc::invalid_value, "invalid_value"},
        {errc::sink_full, "sink_full"},
        {errc::size_limit, "size_limit"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(a_code_of_another_category_has_no_name) {
    BOOST_TEST(bq::format::error_name(std::make_error_code(std::errc::io_error)).empty());
    BOOST_TEST(bq::format::error_name(std::error_code{}).empty());
}

BOOST_AUTO_TEST_CASE(the_shared_condition_category_is_a_barraquito_category) {
    bq::test::check_barraquito_categories<bq::format::errc>();
}

BOOST_AUTO_TEST_SUITE_END()
